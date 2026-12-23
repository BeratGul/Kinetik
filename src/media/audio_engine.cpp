#include "media/audio_engine.h"

#include <windows.h>
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace kinetik {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kSqrt2Inv = 0.7071067811865475244;

inline float DbToLinear(double db) noexcept {
    if (db <= -59.9) return 0.0f;
    return static_cast<float>(std::pow(10.0, db / 20.0));
}

inline float LinearToDb(float v) noexcept {
    if (v <= 1e-5f) return -96.0f;
    return std::clamp(20.0f * std::log10(v), -96.0f, 6.0f);
}

} // namespace

void StereoBiquadState::ConfigureLowpass(double sampleRate, double cutoffHz) noexcept {
    const double sr = std::max(8000.0, sampleRate);
    const double fc = std::clamp(cutoffHz, 20.0, sr * 0.45);
    if (std::fabs(fc - lastCutoff) < 0.5) return;
    lastCutoff = fc;
    const double w0 = 2.0 * kPi * fc / sr;
    const double cs = std::cos(w0);
    const double sn = std::sin(w0);
    const double alpha = sn * 0.5 / kSqrt2Inv; // Q = 0.7071 Butterworth
    const double a0 = 1.0 + alpha;
    const double invA0 = 1.0 / a0;
    b0 = ((1.0 - cs) * 0.5) * invA0;
    b1 = (1.0 - cs) * invA0;
    b2 = b0;
    a1 = (-2.0 * cs) * invA0;
    a2 = (1.0 - alpha) * invA0;
}

void StereoBiquadState::ConfigureHighpass(double sampleRate, double cutoffHz) noexcept {
    const double sr = std::max(8000.0, sampleRate);
    const double fc = std::clamp(cutoffHz, 15.0, sr * 0.45);
    if (std::fabs(fc - lastCutoff) < 0.5) return;
    lastCutoff = fc;
    const double w0 = 2.0 * kPi * fc / sr;
    const double cs = std::cos(w0);
    const double sn = std::sin(w0);
    const double alpha = sn * 0.5 / kSqrt2Inv;
    const double a0 = 1.0 + alpha;
    const double invA0 = 1.0 / a0;
    b0 = ((1.0 + cs) * 0.5) * invA0;
    b1 = -(1.0 + cs) * invA0;
    b2 = b0;
    a1 = (-2.0 * cs) * invA0;
    a2 = (1.0 - alpha) * invA0;
}

void StereoBiquadState::ProcessSample(float& l, float& r) noexcept {
    const double inL = static_cast<double>(l);
    const double outL = b0 * inL + z1L;
    z1L = b1 * inL - a1 * outL + z2L;
    z2L = b2 * inL - a2 * outL;

    const double inR = static_cast<double>(r);
    const double outR = b0 * inR + z1R;
    z1R = b1 * inR - a1 * outR + z2R;
    z2R = b2 * inR - a2 * outR;

    l = static_cast<float>(outL);
    r = static_cast<float>(outR);
}

void RenderMixedAudioBlock(
    const AudioMixSnapshot& snap,
    TickTime blockStartTick,
    double playbackSpeed,
    uint32_t numFrames,
    float masterGain,
    bool masterMuted,
    std::unordered_map<EntityId, ClipMixDspState>& dspStates,
    float* outLeft,
    float* outRight,
    int32_t outputSampleRateOverride,
    bool blockingIo)
{
    if (!outLeft || !outRight || numFrames == 0) return;
    std::memset(outLeft, 0, numFrames * sizeof(float));
    std::memset(outRight, 0, numFrames * sizeof(float));
    if (masterMuted || std::fabs(playbackSpeed) < 1e-4) return;

    const int32_t effSr = (outputSampleRateOverride > 0) ? outputSampleRateOverride : snap.sampleRate;
    const double sr = static_cast<double>(std::max(8000, effSr));
    const double ticksPerSample = static_cast<double>(kTicksPerSecond) / sr;
    const double samplesPerTick = sr / static_cast<double>(kTicksPerSecond);

    bool anySolo = false;
    for (const auto& tr : snap.audioTracks) {
        if (tr.solo) { anySolo = true; break; }
    }

    thread_local std::vector<double> srcSamples;
    thread_local std::vector<double> rates;
    thread_local std::vector<float> clipL;
    thread_local std::vector<float> clipR;
    thread_local std::vector<float> winL;
    thread_local std::vector<float> winR;
    if (srcSamples.size() < numFrames) {
        srcSamples.resize(numFrames);
        rates.resize(numFrames);
        clipL.resize(numFrames);
        clipR.resize(numFrames);
    }

    const TickTime blockEndTick = blockStartTick + static_cast<TickTime>(
        std::llround(static_cast<double>(numFrames) * ticksPerSample * playbackSpeed));
    const TickTime qLo = std::min(blockStartTick, blockEndTick);
    const TickTime qHi = std::max(blockStartTick, blockEndTick) + 1;

    for (const auto& tr : snap.audioTracks) {
        if (tr.muted || (anySolo && !tr.solo)) continue;
        const auto [iBeg, iEnd] = tr.FindVisibleRange(qLo, qHi);
        for (size_t idx = iBeg; idx < iEnd; ++idx) {
            const Clip& c = tr.clips[idx];
            if (c.disabled || c.audio.muted) continue;
            auto pcmIt = snap.pcmByAsset.find(MakeAudioStreamKey(c.assetId, c.audioStreamIndex));
            if (pcmIt == snap.pcmByAsset.end() || !pcmIt->second || pcmIt->second->FrameCount() == 0) continue;
            const DecodedAudioBuffer& pcm = *pcmIt->second;

            const double pcmScale = static_cast<double>(pcm.sampleRate) / sr;
            const bool needWarper = c.IsTimeRemapActive() || c.reverseSpeed ||
                                    std::fabs(playbackSpeed - 1.0) > 1e-4 ||
                                    std::fabs(pcmScale - 1.0) > 1e-4;

            auto& st = dspStates[c.id];
            const int64_t blockStartOutSample = static_cast<int64_t>(
                std::llround(static_cast<double>(blockStartTick) * samplesPerTick));
            if (st.lastOutSample == INT64_MIN ||
                std::llabs(blockStartOutSample - st.lastOutSample) > 4 ||
                st.lastMaintainPitch != c.audio.maintainPitch) {
                st.varispeed.Reset();
                st.wsola.Reset();
                st.lowpass.Reset();
                st.highpass.Reset();
                st.lastMaintainPitch = c.audio.maintainPitch;
            }

            if (!needWarper) {
                std::memset(clipL.data(), 0, numFrames * sizeof(float));
                std::memset(clipR.data(), 0, numFrames * sizeof(float));
                int64_t minSrc = INT64_MAX;
                int64_t maxSrc = INT64_MIN;
                const int64_t totalPcm = static_cast<int64_t>(pcm.FrameCount());
                for (uint32_t i = 0; i < numFrames; ++i) {
                    const TickTime seqT = blockStartTick + static_cast<TickTime>(std::llround(i * ticksPerSample));
                    if (seqT < c.timelineStart || seqT >= c.TimelineEnd()) continue;
                    const TickTime localT = c.SeqToLinearClipTime(seqT);
                    const int64_t srcIdx = static_cast<int64_t>(
                        std::llround(static_cast<double>(c.sourceIn + localT) * samplesPerTick));
                    if (srcIdx < 0 || srcIdx >= totalPcm) continue;
                    if (srcIdx < minSrc) minSrc = srcIdx;
                    if (srcIdx > maxSrc) maxSrc = srcIdx;
                }
                if (minSrc <= maxSrc) {
                    const int64_t span = std::min<int64_t>(maxSrc - minSrc + 1, 65536);
                    if (winL.size() < static_cast<size_t>(span)) {
                        winL.resize(static_cast<size_t>(span));
                        winR.resize(static_cast<size_t>(span));
                    }
                    pcm.ReadRange(minSrc, static_cast<uint32_t>(span), winL.data(), winR.data(), blockingIo);
                    for (uint32_t i = 0; i < numFrames; ++i) {
                        const TickTime seqT = blockStartTick + static_cast<TickTime>(std::llround(i * ticksPerSample));
                        if (seqT < c.timelineStart || seqT >= c.TimelineEnd()) continue;
                        const TickTime localT = c.SeqToLinearClipTime(seqT);
                        const int64_t srcIdx = static_cast<int64_t>(
                            std::llround(static_cast<double>(c.sourceIn + localT) * samplesPerTick));
                        if (srcIdx < minSrc || srcIdx >= minSrc + span) continue;
                        clipL[i] = winL[static_cast<size_t>(srcIdx - minSrc)];
                        clipR[i] = winR[static_cast<size_t>(srcIdx - minSrc)];
                    }
                }
            } else {
                const double pcmSamplesPerTick = static_cast<double>(pcm.sampleRate) / static_cast<double>(kTicksPerSecond);
                double minS = 1e30;
                double maxS = -1e30;
                for (uint32_t i = 0; i < numFrames; ++i) {
                    const TickTime seqT = blockStartTick + static_cast<TickTime>(
                        std::llround(static_cast<double>(i) * ticksPerSample * playbackSpeed));
                    if (seqT < c.timelineStart || seqT >= c.TimelineEnd()) {
                        srcSamples[i] = -100000.0;
                        rates[i] = 0.0;
                    } else {
                        const TickTime mediaT = c.SeqToSourceMediaTime(seqT);
                        const double sp = static_cast<double>(mediaT) * pcmSamplesPerTick;
                        srcSamples[i] = sp;
                        rates[i] = c.InstantSpeedRate(seqT) * playbackSpeed * pcmScale;
                        if (sp >= 0.0) {
                            if (sp < minS) minS = sp;
                            if (sp > maxS) maxS = sp;
                        }
                    }
                }

                const float* srcPtrs[2] = { nullptr, nullptr };
                int64_t winOrigin = 0;
                uint32_t winFrames = 0;
                if (!pcm.IsPaged()) {
                    srcPtrs[0] = pcm.left.data();
                    srcPtrs[1] = pcm.right.data();
                    winOrigin = 0;
                    winFrames = static_cast<uint32_t>(pcm.FrameCount());
                } else if (minS <= maxS) {
                    const int64_t totalPcm = static_cast<int64_t>(pcm.FrameCount());
                    const int64_t pad = 4096;
                    const int64_t lo = std::max<int64_t>(0, static_cast<int64_t>(std::floor(minS)) - pad);
                    const int64_t hi = std::min<int64_t>(totalPcm, static_cast<int64_t>(std::ceil(maxS)) + pad);
                    if (hi > lo) {
                        const int64_t span = std::min<int64_t>(hi - lo, 65536);
                        if (winL.size() < static_cast<size_t>(span)) {
                            winL.resize(static_cast<size_t>(span));
                            winR.resize(static_cast<size_t>(span));
                        }
                        pcm.ReadRange(lo, static_cast<uint32_t>(span), winL.data(), winR.data(), blockingIo);
                        srcPtrs[0] = winL.data();
                        srcPtrs[1] = winR.data();
                        winOrigin = lo;
                        winFrames = static_cast<uint32_t>(span);
                    }
                }
                float* dstPtrs[2] = { clipL.data(), clipR.data() };
                if (c.audio.maintainPitch) {
                    dsp::ProcessWsolaBlock(
                        srcPtrs, 2, winOrigin, winFrames,
                        srcSamples.data(), rates.data(), numFrames, sr, &st.wsola, dstPtrs);
                } else {
                    dsp::ResampleVarispeedBlock(
                        srcPtrs, 2, winOrigin, winFrames,
                        srcSamples.data(), rates.data(), numFrames, sr, &st.varispeed, dstPtrs);
                }
            }
            st.lastOutSample = blockStartOutSample + static_cast<int64_t>(numFrames);

            // Apply Lowpass, Highpass, Volume dB, Clip Gain, and Stereo Pan strictly in LINEAR clip time L(t_seq)!
            const bool doLp = c.audio.lowpassEnabled;
            const bool doHp = c.audio.highpassEnabled;
            const float gainOffsetLin = DbToLinear(c.audio.clipGainDb);
            for (uint32_t i = 0; i < numFrames; ++i) {
                const TickTime seqT = blockStartTick + static_cast<TickTime>(
                    std::llround(static_cast<double>(i) * ticksPerSample * playbackSpeed));
                if (seqT < c.timelineStart || seqT >= c.TimelineEnd()) continue;
                const TickTime localT = c.SeqToLinearClipTime(seqT);

                float sL = clipL[i];
                float sR = clipR[i];
                if (doLp) {
                    if ((i & 31u) == 0u) {
                        st.lowpass.ConfigureLowpass(sr, c.audio.lowpassCutoffHz.Evaluate(localT));
                    }
                    st.lowpass.ProcessSample(sL, sR);
                }
                if (doHp) {
                    if ((i & 31u) == 0u) {
                        st.highpass.ConfigureHighpass(sr, c.audio.highpassCutoffHz.Evaluate(localT));
                    }
                    st.highpass.ProcessSample(sL, sR);
                }

                float fadeEnv = 1.0f;
                if (c.audio.fadeInTicks > 0 && localT < c.audio.fadeInTicks) {
                    const float frac = std::clamp(static_cast<float>(localT) / static_cast<float>(c.audio.fadeInTicks), 0.0f, 1.0f);
                    fadeEnv *= c.audio.constantPowerFade ? std::sin(frac * static_cast<float>(kPi * 0.5)) : frac;
                }
                const TickTime remainT = c.duration - localT;
                if (c.audio.fadeOutTicks > 0 && remainT < c.audio.fadeOutTicks) {
                    const float frac = std::clamp(static_cast<float>(remainT) / static_cast<float>(c.audio.fadeOutTicks), 0.0f, 1.0f);
                    fadeEnv *= c.audio.constantPowerFade ? std::sin(frac * static_cast<float>(kPi * 0.5)) : frac;
                }

                const float g = DbToLinear(c.audio.volumeDb.Evaluate(localT)) * gainOffsetLin * fadeEnv * masterGain;
                const double pan = std::clamp(c.audio.pan.Evaluate(localT), -1.0, 1.0);
                // Constant-power pan law centered at 0.0 (gainL = gainR = 1.0 at center)
                const float panAngle = static_cast<float>((pan + 1.0) * 0.25 * kPi);
                const float panL = std::min(1.0f, std::cos(panAngle) * 1.41421356f);
                const float panR = std::min(1.0f, std::sin(panAngle) * 1.41421356f);
                outLeft[i] += sL * g * panL;
                outRight[i] += sR * g * panR;
            }
        }
    }

    for (uint32_t i = 0; i < numFrames; ++i) {
        outLeft[i] = std::clamp(outLeft[i], -1.0f, 1.0f);
        outRight[i] = std::clamp(outRight[i], -1.0f, 1.0f);
    }
}

AudioEngine::AudioEngine() = default;

AudioEngine::~AudioEngine() {
    StopDevice();
}

bool AudioEngine::StartDevice() {
    if (thread_.joinable()) return true;
    stop_.store(false, std::memory_order_release);
    thread_ = std::thread(&AudioEngine::AudioThreadLoop, this);
    return true;
}

void AudioEngine::StopDevice() {
    stop_.store(true, std::memory_order_release);
    if (thread_.joinable()) thread_.join();
}

void AudioEngine::UpdateSnapshot(std::shared_ptr<const AudioMixSnapshot> snap) {
    std::lock_guard<std::mutex> lock(snapMutex_);
    snapshot_ = std::move(snap);
}

void AudioEngine::Play(TickTime startTick, double speed) {
    playheadTicks_.store(std::max<TickTime>(0, startTick), std::memory_order_release);
    speed_.store(speed, std::memory_order_release);
    needsReset_.store(true, std::memory_order_release);
    playing_.store(true, std::memory_order_release);
}

void AudioEngine::Pause() {
    playing_.store(false, std::memory_order_release);
}

void AudioEngine::Seek(TickTime tick) {
    playheadTicks_.store(std::max<TickTime>(0, tick), std::memory_order_release);
    needsReset_.store(true, std::memory_order_release);
}

void AudioEngine::TriggerScrubBurst(TickTime tick, double durationSec) {
    const uint32_t frames = static_cast<uint32_t>(std::clamp(std::llround(48000.0 * durationSec), 256LL, 9600LL));
    scrubStartTick_.store(std::max<TickTime>(0, tick), std::memory_order_release);
    scrubTotalFrames_.store(frames, std::memory_order_release);
    scrubFramesLeft_.store(frames, std::memory_order_release);
    scrubNeedsReset_.store(true, std::memory_order_release);
}

void AudioEngine::SetMasterVolumeDb(float db) {
    masterGain_.store(DbToLinear(db), std::memory_order_relaxed);
}

MeterLevels AudioEngine::GetMeterLevels() const noexcept {
    return {
        meterPeakL_.load(std::memory_order_relaxed),
        meterPeakR_.load(std::memory_order_relaxed),
        meterRmsL_.load(std::memory_order_relaxed),
        meterRmsR_.load(std::memory_order_relaxed),
    };
}

void AudioEngine::AudioThreadLoop() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    IAudioClient* client = nullptr;
    IAudioRenderClient* render = nullptr;
    WAVEFORMATEX* mixFmt = nullptr;
    HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    auto cleanup = [&]() {
        if (client) client->Stop();
        if (mixFmt) CoTaskMemFree(mixFmt);
        if (render) render->Release();
        if (client) client->Release();
        if (device) device->Release();
        if (enumerator) enumerator->Release();
        if (ev) CloseHandle(ev);
        CoUninitialize();
    };

    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator))) ||
        FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) ||
        FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client))) ||
        FAILED(client->GetMixFormat(&mixFmt))) {
        cleanup();
        return;
    }

    const uint32_t deviceSr = mixFmt->nSamplesPerSec;
    const uint32_t deviceCh = mixFmt->nChannels;
    const bool isFloat = (mixFmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) ||
                         (mixFmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
                          mixFmt->wBitsPerSample == 32);

    const REFERENCE_TIME hnsBuffer = 200000;
    if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                  hnsBuffer, 0, mixFmt, nullptr)) ||
        FAILED(client->SetEventHandle(ev)) ||
        FAILED(client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&render))) ||
        FAILED(client->Start())) {
        cleanup();
        return;
    }

    DWORD taskIdx = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIdx);

    UINT32 bufferFrames = 0;
    client->GetBufferSize(&bufferFrames);
    std::vector<float> bufL, bufR;
    std::unordered_map<EntityId, ClipMixDspState> dspStates;

    while (!stop_.load(std::memory_order_acquire)) {
        WaitForSingleObject(ev, 25);
        if (stop_.load(std::memory_order_acquire)) break;

        UINT32 padding = 0;
        if (FAILED(client->GetCurrentPadding(&padding))) continue;
        const UINT32 avail = (bufferFrames > padding) ? (bufferFrames - padding) : 0;
        if (avail == 0) continue;

        BYTE* data = nullptr;
        if (FAILED(render->GetBuffer(avail, &data)) || !data) continue;

        if (!playing_.load(std::memory_order_acquire)) {
            const uint32_t sLeft = scrubFramesLeft_.load(std::memory_order_acquire);
            if (sLeft == 0) {
                render->ReleaseBuffer(avail, AUDCLNT_BUFFERFLAGS_SILENT);
                meterPeakL_.store(std::max(-96.0f, meterPeakL_.load(std::memory_order_relaxed) - 2.2f), std::memory_order_relaxed);
                meterPeakR_.store(std::max(-96.0f, meterPeakR_.load(std::memory_order_relaxed) - 2.2f), std::memory_order_relaxed);
                meterRmsL_.store(std::max(-96.0f, meterRmsL_.load(std::memory_order_relaxed) - 2.5f), std::memory_order_relaxed);
                meterRmsR_.store(std::max(-96.0f, meterRmsR_.load(std::memory_order_relaxed) - 2.5f), std::memory_order_relaxed);
                continue;
            }
            const UINT32 take = std::min(avail, sLeft);
            if (scrubNeedsReset_.exchange(false, std::memory_order_acq_rel)) dspStates.clear();
            std::shared_ptr<const AudioMixSnapshot> snap;
            {
                std::lock_guard<std::mutex> lock(snapMutex_);
                snap = snapshot_;
            }
            bufL.assign(avail, 0.0f);
            bufR.assign(avail, 0.0f);
            const TickTime sTick = scrubStartTick_.load(std::memory_order_relaxed);
            const uint32_t sTotal = std::max<uint32_t>(1, scrubTotalFrames_.load(std::memory_order_relaxed));
            const uint32_t sDone = sTotal - sLeft;
            if (snap) {
                RenderMixedAudioBlock(*snap, sTick, 1.0, take,
                                      masterGain_.load(std::memory_order_relaxed),
                                      masterMuted_.load(std::memory_order_relaxed),
                                      dspStates, bufL.data(), bufR.data(),
                                      static_cast<int32_t>(deviceSr));
                const float envLen = std::min<float>(192.0f, static_cast<float>(sTotal) * 0.25f);
                for (UINT32 i = 0; i < take; ++i) {
                    const float pos = static_cast<float>(sDone + i);
                    float env = 1.0f;
                    if (pos < envLen) env = pos / std::max(1.0f, envLen);
                    else if (static_cast<float>(sTotal) - pos < envLen) env = std::max(0.0f, (static_cast<float>(sTotal) - pos) / std::max(1.0f, envLen));
                    bufL[i] *= env;
                    bufR[i] *= env;
                }
            }
            if (isFloat) {
                float* out = reinterpret_cast<float*>(data);
                for (UINT32 i = 0; i < avail; ++i) {
                    for (UINT32 ch = 0; ch < deviceCh; ++ch) {
                        out[i * deviceCh + ch] = (ch == 0) ? bufL[i] : (ch == 1 ? bufR[i] : 0.0f);
                    }
                }
            } else {
                int16_t* out = reinterpret_cast<int16_t*>(data);
                for (UINT32 i = 0; i < avail; ++i) {
                    for (UINT32 ch = 0; ch < deviceCh; ++ch) {
                        const float v = (ch == 0) ? bufL[i] : (ch == 1 ? bufR[i] : 0.0f);
                        out[i * deviceCh + ch] = static_cast<int16_t>(std::clamp(v, -1.0f, 1.0f) * 32767.0f);
                    }
                }
            }
            render->ReleaseBuffer(avail, 0);
            const TickTime adv = static_cast<TickTime>(std::llround(
                (static_cast<double>(take) / static_cast<double>(deviceSr)) * static_cast<double>(kTicksPerSecond)));
            scrubStartTick_.store(sTick + adv, std::memory_order_relaxed);
            scrubFramesLeft_.store((sLeft > take) ? (sLeft - take) : 0u, std::memory_order_release);
            continue;
        }

        if (needsReset_.exchange(false, std::memory_order_acq_rel)) {
            dspStates.clear();
        }

        std::shared_ptr<const AudioMixSnapshot> snap;
        {
            std::lock_guard<std::mutex> lock(snapMutex_);
            snap = snapshot_;
        }

        bufL.resize(avail);
        bufR.resize(avail);
        const double spd = speed_.load(std::memory_order_relaxed);
        const TickTime curTick = playheadTicks_.load(std::memory_order_relaxed);
        if (snap) {
            RenderMixedAudioBlock(
                *snap, curTick, spd, avail,
                masterGain_.load(std::memory_order_relaxed),
                masterMuted_.load(std::memory_order_relaxed),
                dspStates, bufL.data(), bufR.data(),
                static_cast<int32_t>(deviceSr));
        } else {
            std::memset(bufL.data(), 0, avail * sizeof(float));
            std::memset(bufR.data(), 0, avail * sizeof(float));
        }

        float pL = 0.0f, pR = 0.0f, sqL = 0.0f, sqR = 0.0f;
        for (UINT32 i = 0; i < avail; ++i) {
            const float aL = std::fabs(bufL[i]);
            const float aR = std::fabs(bufR[i]);
            if (aL > pL) pL = aL;
            if (aR > pR) pR = aR;
            sqL += bufL[i] * bufL[i];
            sqR += bufR[i] * bufR[i];
        }
        const float rmsL = std::sqrt(sqL / static_cast<float>(avail));
        const float rmsR = std::sqrt(sqR / static_cast<float>(avail));
        meterPeakL_.store(LinearToDb(pL), std::memory_order_relaxed);
        meterPeakR_.store(LinearToDb(pR), std::memory_order_relaxed);
        meterRmsL_.store(LinearToDb(rmsL), std::memory_order_relaxed);
        meterRmsR_.store(LinearToDb(rmsR), std::memory_order_relaxed);

        if (isFloat) {
            float* out = reinterpret_cast<float*>(data);
            for (UINT32 i = 0; i < avail; ++i) {
                for (UINT32 ch = 0; ch < deviceCh; ++ch) {
                    out[i * deviceCh + ch] = (ch == 0) ? bufL[i] : (ch == 1 ? bufR[i] : 0.0f);
                }
            }
        } else {
            int16_t* out = reinterpret_cast<int16_t*>(data);
            for (UINT32 i = 0; i < avail; ++i) {
                for (UINT32 ch = 0; ch < deviceCh; ++ch) {
                    const float v = (ch == 0) ? bufL[i] : (ch == 1 ? bufR[i] : 0.0f);
                    out[i * deviceCh + ch] = static_cast<int16_t>(std::clamp(v, -1.0f, 1.0f) * 32767.0f);
                }
            }
        }

        render->ReleaseBuffer(avail, 0);
        const TickTime adv = static_cast<TickTime>(std::llround(
            (static_cast<double>(avail) / static_cast<double>(deviceSr)) *
            static_cast<double>(kTicksPerSecond) * spd));
        playheadTicks_.store(std::max<TickTime>(0, curTick + adv), std::memory_order_release);
    }

    if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
    cleanup();
}

} // namespace kinetik

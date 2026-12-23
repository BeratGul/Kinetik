#pragma once

#include "core/audio_dsp.h"
#include "core/model.h"
#include "media/media_decoder.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

namespace kinetik {

// Immutable snapshot published from the UI thread to the real-time WASAPI audio thread
// (and shared verbatim with the offline MP4 exporter so preview == export 100%).
struct AudioMixSnapshot {
    std::vector<Track> audioTracks;
    std::unordered_map<EntityId, std::shared_ptr<DecodedAudioBuffer>> pcmByAsset;
    int32_t sampleRate = 48000;
};

// Direct Form II Transposed stereo biquad filter state (Butterworth LPF/HPF).
struct StereoBiquadState {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1L = 0.0, z2L = 0.0;
    double z1R = 0.0, z2R = 0.0;
    double lastCutoff = -1.0;

    void Reset() noexcept {
        z1L = z2L = z1R = z2R = 0.0;
        lastCutoff = -1.0;
    }
    void ConfigureLowpass(double sampleRate, double cutoffHz) noexcept;
    void ConfigureHighpass(double sampleRate, double cutoffHz) noexcept;
    void ProcessSample(float& l, float& r) noexcept;
};

struct ClipMixDspState {
    dsp::VarispeedState varispeed;
    dsp::WsolaState wsola;
    StereoBiquadState lowpass;
    StereoBiquadState highpass;
    int64_t lastOutSample = INT64_MIN;
    bool lastMaintainPitch = false;
};

struct MeterLevels {
    float peakLDb = -96.0f;
    float peakRDb = -96.0f;
    float rmsLDb = -96.0f;
    float rmsRDb = -96.0f;
};

// Shared pure mixing routine used by BOTH real-time WASAPI playback and offline MP4 export.
// Evaluates clip Volume dB, Pan, Lowpass, and Highpass keyframes strictly in LINEAR clip time
// L(t_seq), while warping source audio samples along remapped media time M(t_seq).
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
    int32_t outputSampleRateOverride = 0,
    bool blockingIo = false);

class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool StartDevice();
    void StopDevice();

    void UpdateSnapshot(std::shared_ptr<const AudioMixSnapshot> snap);
    void Play(TickTime startTick, double speed = 1.0);
    void Pause();
    void Seek(TickTime tick);
    void TriggerScrubBurst(TickTime tick, double durationSec = 0.045);
    bool IsPlaying() const noexcept { return playing_.load(std::memory_order_acquire); }
    TickTime GetPlaybackTicks() const noexcept { return playheadTicks_.load(std::memory_order_acquire); }
    void SetMasterVolumeDb(float db);
    void SetMasterMuted(bool muted) noexcept { masterMuted_.store(muted, std::memory_order_relaxed); }
    MeterLevels GetMeterLevels() const noexcept;

private:
    void AudioThreadLoop();

    std::atomic<bool> stop_{ false };
    std::atomic<bool> playing_{ false };
    std::atomic<bool> masterMuted_{ false };
    std::atomic<float> masterGain_{ 1.0f };
    std::atomic<double> speed_{ 1.0 };
    std::atomic<TickTime> playheadTicks_{ 0 };
    std::atomic<bool> needsReset_{ false };
    std::atomic<TickTime> scrubStartTick_{ 0 };
    std::atomic<uint32_t> scrubFramesLeft_{ 0 };
    std::atomic<uint32_t> scrubTotalFrames_{ 0 };
    std::atomic<bool> scrubNeedsReset_{ false };

    std::atomic<float> meterPeakL_{ -96.0f };
    std::atomic<float> meterPeakR_{ -96.0f };
    std::atomic<float> meterRmsL_{ -96.0f };
    std::atomic<float> meterRmsR_{ -96.0f };

    std::mutex snapMutex_;
    std::shared_ptr<const AudioMixSnapshot> snapshot_;
    std::thread thread_;
};

} // namespace kinetik

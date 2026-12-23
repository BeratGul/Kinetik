#include "core/audio_dsp.h"
#include "core/commands.h"
#include "core/keybindings.h"
#include "core/keyframes.h"
#include "core/model.h"
#include "core/preferences.h"
#include "core/project_io.h"
#include "core/time.h"
#include "media/audio_engine.h"
#include "media/exporter.h"
#include "media/media_decoder.h"
#include "render/gpu_compositor.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <unordered_map>
#include <vector>

using namespace kinetik;

static std::filesystem::path RepoRootDir() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return std::filesystem::path(buf).parent_path().parent_path();
}

static std::string DemoSamplePath() {
    return (RepoRootDir() / "demo" / "demo_sample.mp4").string();
}

static std::string BundledFfmpegPath() {
    return (RepoRootDir() / "third_party" / "ffmpeg" / "bin" / "ffmpeg.exe").string();
}

static int g_failures = 0;

#define EXPECT_TRUE(cond) do { \
    if (!(cond)) { \
        std::printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        ++g_failures; \
    } \
} while (0)

#define EXPECT_NEAR(a, b, eps) do { \
    const double _a = static_cast<double>(a); \
    const double _b = static_cast<double>(b); \
    if (std::fabs(_a - _b) > (eps)) { \
        std::printf("[FAIL] %s:%d: %s (%.6f vs %.6f)\n", __FILE__, __LINE__, #a " ~= " #b, _a, _b); \
        ++g_failures; \
    } \
} while (0)

static void TestTimeMath() {
    const Rational fps24{ 24, 1 };
    const Rational fps2997{ 30000, 1001 };
    const Rational fps30{ 30, 1 };
    const Rational fps60{ 60, 1 };

    EXPECT_TRUE(FrameToTicks(30, fps30) == kTicksPerSecond);
    EXPECT_TRUE(FrameToTicks(60, fps60) == kTicksPerSecond);
    EXPECT_TRUE(FrameToTicks(24, fps24) == kTicksPerSecond);
    EXPECT_TRUE(TicksToFrame(FrameToTicks(123, fps2997), fps2997) == 123);
    EXPECT_TRUE(FormatTimecode(FrameToTicks(3725, fps30), fps30) == "00:02:04:05");

    // NTSC rates use drop-frame timecode: labels skip at each minute except every tenth.
    const Rational fps5994{ 60000, 1001 };
    EXPECT_TRUE(FormatTimecode(FrameToTicks(1799, fps2997), fps2997) == "00;00;59;29");
    EXPECT_TRUE(FormatTimecode(FrameToTicks(1800, fps2997), fps2997) == "00;01;00;02");
    EXPECT_TRUE(FormatTimecode(FrameToTicks(17982, fps2997), fps2997) == "00;10;00;00");
    EXPECT_TRUE(FormatTimecode(FrameToTicks(3600, fps5994), fps5994) == "00;01;00;04");
    EXPECT_TRUE(FormatTimecode(FrameToTicks(35964, fps5994), fps5994) == "00;10;00;00");
    EXPECT_NEAR(TicksToSeconds(SecondsToTicks(12.345)), 12.345, 1e-6);
    std::printf("[PASS] TestTimeMath\n");
}

static void TestKeyframesAndGraphFreeze() {
    KeyframedParam p(100.0);
    p.AddOrSetKey(0, 100.0, InterpType::Linear);
    p.AddOrSetKey(2 * kTicksPerSecond, 200.0, InterpType::Linear);
    EXPECT_NEAR(p.Evaluate(kTicksPerSecond), 150.0, 1e-4);
    EXPECT_NEAR(p.EvaluateVelocity(kTicksPerSecond), 50.0, 1e-2);

    // Hold interpolation
    KeyframedParam h(0.0);
    h.AddOrSetKey(0, 10.0, InterpType::Hold);
    h.AddOrSetKey(kTicksPerSecond, 90.0, InterpType::Hold);
    EXPECT_NEAR(h.Evaluate(kTicksPerSecond / 2), 10.0, 1e-6);
    EXPECT_NEAR(h.EvaluateVelocity(kTicksPerSecond / 2), 0.0, 1e-6);

    // Speed % curve integration: 100% -> 50% linearly over 2 seconds = avg 75% = 1.5s source elapsed.
    KeyframedParam spd(100.0);
    spd.AddOrSetKey(0, 100.0, InterpType::Linear);
    spd.AddOrSetKey(2 * kTicksPerSecond, 50.0, InterpType::Linear);
    const TickTime elapsed = spd.IntegrateSpeedPercent(0, 2 * kTicksPerSecond);
    EXPECT_NEAR(TicksToSeconds(elapsed), 1.5, 1e-3);

    // GraphDragRangeFreeze prevents mid-drag Y-axis rescale explosion.
    GraphDragRangeFreeze freeze;
    auto [r0, r1] = freeze.ResolveRange(-10.0, 10.0);
    EXPECT_NEAR(r0, -10.0, 1e-6);
    EXPECT_NEAR(r1, 10.0, 1e-6);
    freeze.BeginDrag(-10.0, 10.0);
    auto [f0, f1] = freeze.ResolveRange(-1e9, 1e9);
    EXPECT_NEAR(f0, -10.0, 1e-6);
    EXPECT_NEAR(f1, 10.0, 1e-6);
    freeze.EndDrag();
    auto [a0, a1] = freeze.ResolveRange(-50.0, 150.0);
    EXPECT_NEAR(a0, -50.0, 1e-6);
    EXPECT_NEAR(a1, 150.0, 1e-6);

    // Shift-pin horizontal lock
    auto [dt1, dv1] = ShiftPinHandleDelta(0.25, 42.0, true);
    EXPECT_NEAR(dt1, 0.25, 1e-6);
    EXPECT_NEAR(dv1, 0.0, 1e-6);
    auto [dt2, dv2] = ShiftPinHandleDelta(0.25, 42.0, false);
    EXPECT_NEAR(dv2, 42.0, 1e-6);

    // Temporal interpolation presets (EaseOut / EaseIn / AutoBezier / Hold / Linear)
    KeyframedParam ep(0.0);
    ep.AddOrSetKey(0, 0.0, InterpType::Linear);
    ep.AddOrSetKey(kTicksPerSecond, 100.0, InterpType::Linear);
    ep.ApplyTemporalPreset(0, TemporalPreset::EaseOut);
    ep.ApplyTemporalPreset(1, TemporalPreset::EaseIn);
    EXPECT_TRUE(ep.keys[0].interp == InterpType::Bezier && ep.keys[1].interp == InterpType::Bezier);
    EXPECT_NEAR(ep.EvaluateVelocity(0), 0.0, 1e-3);
    EXPECT_NEAR(ep.EvaluateVelocity(kTicksPerSecond), 0.0, 1e-3);
    EXPECT_TRUE(ep.EvaluateVelocity(kTicksPerSecond / 2) > 120.0);
    ep.ApplyTemporalPreset(0, TemporalPreset::AutoBezier);
    EXPECT_NEAR(ep.keys[0].outVelocity, 100.0, 1e-2);
    ep.ApplyTemporalPreset(0, TemporalPreset::Hold);
    EXPECT_NEAR(ep.Evaluate(kTicksPerSecond / 2), 0.0, 1e-6);
    ep.ApplyTemporalPreset(0, TemporalPreset::Linear);
    ep.ApplyTemporalPreset(1, TemporalPreset::Linear);
    EXPECT_NEAR(ep.Evaluate(kTicksPerSecond / 2), 50.0, 1e-4);

    std::printf("[PASS] TestKeyframesAndGraphFreeze\n");
}

static void TestTrackSearchAndBinsOnTop() {
    Track tr;
    for (int i = 0; i < 100; ++i) {
        Clip c;
        c.id = i + 1;
        c.timelineStart = i * kTicksPerSecond;
        c.duration = kTicksPerSecond / 2;
        tr.clips.push_back(c);
    }
    tr.SortClips();
    EXPECT_TRUE(tr.FindClipAt(50 * kTicksPerSecond + 1000) == 50);
    EXPECT_TRUE(tr.FindClipAt(50 * kTicksPerSecond + (3 * kTicksPerSecond) / 4) == -1);
    auto [lo, hi] = tr.FindVisibleRange(10 * kTicksPerSecond, 15 * kTicksPerSecond);
    EXPECT_TRUE(lo == 10 && hi == 15);

    std::vector<ProjectListEntry> items = {
        { false, 1, "zebra.mp4", 10 },
        { true,  2, "ZBin", 0 },
        { false, 3, "alpha.mp4", 5 },
        { true,  4, "ABin", 0 },
    };
    SortProjectItemsBinsOnTop(items, true);
    EXPECT_TRUE(items[0].isBin && items[0].name == "ABin");
    EXPECT_TRUE(items[1].isBin && items[1].name == "ZBin");
    EXPECT_TRUE(!items[2].isBin && items[2].name == "alpha.mp4");
    EXPECT_TRUE(!items[3].isBin && items[3].name == "zebra.mp4");

    SortProjectItemsBinsOnTop(items, false);
    EXPECT_TRUE(items[0].isBin && items[0].name == "ZBin");
    EXPECT_TRUE(items[1].isBin && items[1].name == "ABin");
    EXPECT_TRUE(!items[2].isBin && items[2].name == "zebra.mp4");
    EXPECT_TRUE(!items[3].isBin && items[3].name == "alpha.mp4");

    std::printf("[PASS] TestTrackSearchAndBinsOnTop\n");
}

static void TestCommandsAndUndoRedo() {
    Project proj;
    CommandHistory hist;

    MediaAsset a;
    a.id = proj.AllocId();
    a.name = "clip.mp4";
    a.hasVideo = true;
    a.hasAudio = true;
    a.duration = 10 * kTicksPerSecond;
    proj.assets.push_back(a);

    hist.PushSnapshot(proj);
    EntityId v1Id = AppendAssetToTimeline(proj, a.id, 0);
    EXPECT_TRUE(v1Id != 0);
    EXPECT_TRUE(proj.sequence.videoTracks[0].clips.size() == 1);
    EXPECT_TRUE(proj.sequence.audioTracks[0].clips.size() == 1);

    // Razor cut at 4s splits linked V+A and re-links right halves.
    hist.PushSnapshot(proj);
    EXPECT_TRUE(RazorCutAt(proj, 4 * kTicksPerSecond));
    EXPECT_TRUE(proj.sequence.videoTracks[0].clips.size() == 2);
    EXPECT_TRUE(proj.sequence.audioTracks[0].clips.size() == 2);
    const Clip& vr = proj.sequence.videoTracks[0].clips[1];
    const Clip& ar = proj.sequence.audioTracks[0].clips[1];
    EXPECT_TRUE(vr.linkedClipId == ar.id && ar.linkedClipId == vr.id);
    EXPECT_TRUE(vr.sourceIn == 4 * kTicksPerSecond);

    // Q: Ripple Trim Prev at 6s (inside [4..10]) trims [4..6], shifts clip to 4s, returns playhead=4s.
    hist.PushSnapshot(proj);
    TickTime newPh = 0;
    EXPECT_TRUE(RippleTrimPrev(proj, 6 * kTicksPerSecond, &newPh));
    EXPECT_TRUE(newPh == 4 * kTicksPerSecond);
    EXPECT_TRUE(proj.sequence.videoTracks[0].clips[1].timelineStart == 4 * kTicksPerSecond);
    EXPECT_TRUE(proj.sequence.videoTracks[0].clips[1].duration == 4 * kTicksPerSecond);

    // W: Ripple Trim Next at 2s (inside [0..4]) trims [2..4], shifts trailing clip left by 2s.
    hist.PushSnapshot(proj);
    EXPECT_TRUE(RippleTrimNext(proj, 2 * kTicksPerSecond));
    EXPECT_TRUE(proj.sequence.videoTracks[0].clips[0].duration == 2 * kTicksPerSecond);
    EXPECT_TRUE(proj.sequence.videoTracks[0].clips[1].timelineStart == 2 * kTicksPerSecond);

    // Ripple delete first clip closes 2s gap.
    hist.PushSnapshot(proj);
    EXPECT_TRUE(RippleDeleteClips(proj, { proj.sequence.videoTracks[0].clips[0].id }));
    EXPECT_TRUE(proj.sequence.videoTracks[0].clips.size() == 1);
    EXPECT_TRUE(proj.sequence.videoTracks[0].clips[0].timelineStart == 0);

    // Full Undo stack unwinds back to 0 clips.
    EXPECT_TRUE(hist.Undo(proj));
    EXPECT_TRUE(proj.sequence.videoTracks[0].clips.size() == 2);
    EXPECT_TRUE(hist.Undo(proj));
    EXPECT_TRUE(hist.Undo(proj));
    EXPECT_TRUE(hist.Undo(proj));
    EXPECT_TRUE(hist.Undo(proj));
    EXPECT_TRUE(proj.sequence.videoTracks[0].clips.empty());
    EXPECT_TRUE(hist.Redo(proj));
    EXPECT_TRUE(proj.sequence.videoTracks[0].clips.size() == 1);

    std::printf("[PASS] TestCommandsAndUndoRedo\n");
}

static void TestProjectSaveLoadRoundtrip() {
    const std::string tmpPath = (std::filesystem::temp_directory_path() / "kinetik_test_roundtrip.kproj").string();
    Project proj;
    proj.name = "Demo";
    Bin b; b.id = proj.AllocId(); b.name = "Footage";
    proj.bins.push_back(b);
    MediaAsset a;
    a.id = proj.AllocId(); a.binId = b.id; a.name = "test.mp4"; a.path = "C:/test.mp4";
    a.hasVideo = true; a.hasAudio = true; a.duration = 8 * kTicksPerSecond;
    proj.assets.push_back(a);
    EntityId cid = AppendAssetToTimeline(proj, a.id, kTicksPerSecond);
    if (Clip* c = proj.sequence.FindClipById(cid)) {
        c->transform.scaleX.AddOrSetKey(0, 100.0, InterpType::Bezier);
        c->transform.scaleX.AddOrSetKey(2 * kTicksPerSecond, 180.0, InterpType::Bezier);
        c->transform.scaleX.keys[0].outVelocity = 65.0;
        c->audio.timeRemapEnabled = true;
        c->audio.maintainPitch = true;
        c->audio.speedPercent.AddOrSetKey(0, 100.0);
        c->audio.speedPercent.AddOrSetKey(2 * kTicksPerSecond, 50.0);
    }

    std::string err;
    EXPECT_TRUE(SaveProject(proj, tmpPath, &err));
    Project loaded;
    EXPECT_TRUE(LoadProject(tmpPath, &loaded, &err));
    EXPECT_TRUE(loaded.name == "Demo");
    EXPECT_TRUE(loaded.bins.size() == 1 && loaded.bins[0].name == "Footage");
    EXPECT_TRUE(loaded.assets.size() == 1 && loaded.assets[0].name == "test.mp4");
    const Clip* lc = loaded.sequence.FindClipById(cid);
    EXPECT_TRUE(lc != nullptr);
    if (lc) {
        EXPECT_TRUE(lc->transform.scaleX.keys.size() == 2);
        EXPECT_NEAR(lc->transform.scaleX.keys[0].outVelocity, 65.0, 1e-6);
        EXPECT_TRUE(lc->audio.timeRemapEnabled && lc->audio.maintainPitch);
        EXPECT_TRUE(lc->audio.speedPercent.keys.size() == 2);
    }
    std::filesystem::remove(tmpPath);
    std::printf("[PASS] TestProjectSaveLoadRoundtrip\n");
}

static void TestAudioDspAndLinearFilterTiming() {
    const double sr = 48000.0;
    const uint32_t srcN = 48000;
    std::vector<float> srcL(srcN), srcR(srcN);
    for (uint32_t i = 0; i < srcN; ++i) {
        const float s = 0.5f * std::sinf(static_cast<float>(2.0 * dsp::kPi * 440.0 * i / sr));
        srcL[i] = s;
        srcR[i] = 0.5f * s;
    }

    // 1. Varispeed 2.0x shifts energy cleanly (non-silent, finite)
    {
        const uint32_t outN = 4096;
        std::vector<double> pos(outN), rates(outN, 2.0);
        for (uint32_t i = 0; i < outN; ++i) pos[i] = 1000.0 + 2.0 * i;
        std::vector<float> dL(outN), dR(outN);
        const float* sPtrs[2] = { srcL.data(), srcR.data() };
        float* dPtrs[2] = { dL.data(), dR.data() };
        dsp::VarispeedState vs;
        dsp::ResampleVarispeedBlock(sPtrs, 2, 0, srcN, pos.data(), rates.data(), outN, sr, &vs, dPtrs);
        double energy = 0.0;
        for (float v : dL) energy += v * v;
        EXPECT_TRUE(energy > 50.0);
    }

    // 2. WSOLA stereo coherence at 0.5x
    {
        const uint32_t outN = 12000;
        std::vector<double> pos(outN), rates(outN, 0.5);
        for (uint32_t i = 0; i < outN; ++i) pos[i] = 2000.0 + 0.5 * i;
        std::vector<float> dL(outN), dR(outN);
        const float* sPtrs[2] = { srcL.data(), srcR.data() };
        float* dPtrs[2] = { dL.data(), dR.data() };
        dsp::WsolaState ws;
        dsp::ProcessWsolaBlock(sPtrs, 2, 0, srcN, pos.data(), rates.data(), outN, sr, &ws, dPtrs);
        double dot = 0.0, eL = 0.0, eR = 0.0;
        for (uint32_t i = 2048; i < outN - 2048; ++i) {
            dot += dL[i] * dR[i];
            eL += dL[i] * dL[i];
            eR += dR[i] * dR[i];
        }
        const double corr = dot / std::sqrt(std::max(eL * eR, 1e-12));
        EXPECT_TRUE(corr > 0.98);
    }

    // 3. Volume dB keyframes on a 50% time-remapped clip evaluate in LINEAR clip time L(t), not M(t)!
    {
        AudioMixSnapshot snap;
        snap.sampleRate = 48000;
        auto buf = std::make_shared<DecodedAudioBuffer>();
        buf->sampleRate = 48000;
        buf->left = srcL;
        buf->right = srcR;
        snap.pcmByAsset[1] = buf;

        Track tr;
        tr.type = TrackType::Audio;
        Clip c;
        c.id = 10; c.assetId = 1; c.timelineStart = 0; c.duration = 2 * kTicksPerSecond;
        c.audio.timeRemapEnabled = true;
        c.audio.speedPercent.defaultValue = 50.0; // M(1.0s) = 0.5s!
        c.audio.volumeDb.AddOrSetKey(0, -60.0, InterpType::Hold);
        c.audio.volumeDb.AddOrSetKey(kTicksPerSecond, 0.0, InterpType::Hold); // turns ON at linear t=1.0s!
        tr.clips.push_back(c);
        snap.audioTracks.push_back(tr);

        std::unordered_map<EntityId, ClipMixDspState> dspStates;
        std::vector<float> oL(1024), oR(1024);

        // At linear t=0.6s (M=0.3s) must still be muted (-60 dB).
        RenderMixedAudioBlock(snap, SecondsToTicks(0.6), 1.0, 1024, 1.0f, false, dspStates, oL.data(), oR.data());
        double eBefore = 0.0; for (float v : oL) eBefore += v * v;
        EXPECT_TRUE(eBefore < 1e-6);

        // At linear t=1.1s (M=0.55s < 1.0s!) must ALREADY be audible (0 dB), proving L(t) not M(t)!
        RenderMixedAudioBlock(snap, SecondsToTicks(1.1), 1.0, 1024, 1.0f, false, dspStates, oL.data(), oR.data());
        double eAfter = 0.0; for (float v : oL) eAfter += v * v;
        EXPECT_TRUE(eAfter > 5.0);
    }

    std::printf("[PASS] TestAudioDspAndLinearFilterTiming\n");
}

static void TestMediaExportProbeDecodeAndD3D11() {
    // 1. Headless D3D11 compositor smoke test
    GpuCompositor comp;
    EXPECT_TRUE(comp.Initialize(nullptr, 320, 180));
    DecodedFrame src;
    src.width = 64; src.height = 64;
    src.bgra.assign(64 * 64 * 4, 255);
    for (size_t i = 0; i < 64 * 64; ++i) {
        src.bgra[i * 4 + 0] = 240; // B
        src.bgra[i * 4 + 1] = 130; // G
        src.bgra[i * 4 + 2] = 60;  // R
        src.bgra[i * 4 + 3] = 255; // A
    }
    TransformParams tr;
    tr.rotation.AddOrSetKey(0, 0.0);
    tr.rotation.AddOrSetKey(kTicksPerSecond / 15, 30.0);
    tr.shutterAngle = 180.0;
    std::vector<uint8_t> outBgra;
    EXPECT_TRUE(comp.CompositeSingleFrameForTest(src, tr, 320, 180, outBgra));
    const size_t center = (90 * 320 + 160) * 4;
    EXPECT_TRUE(outBgra[center + 0] > 180 && outBgra[center + 2] > 30);

    // 2. Roundtrip MP4 export (320x180 30fps, 1.5s, 440 Hz stereo audio) -> Probe -> Decode -> Waveforms
    const std::string mp4Path = (std::filesystem::temp_directory_path() / "kinetik_test_export.mp4").string();
    AudioMixSnapshot snap;
    snap.sampleRate = 48000;
    auto pcm = std::make_shared<DecodedAudioBuffer>();
    pcm->sampleRate = 48000;
    pcm->left.resize(48000 * 2);
    pcm->right.resize(48000 * 2);
    for (size_t i = 0; i < pcm->left.size(); ++i) {
        const float v = 0.4f * std::sinf(static_cast<float>(2.0 * dsp::kPi * 440.0 * i / 48000.0));
        pcm->left[i] = v;
        pcm->right[i] = v;
    }
    snap.pcmByAsset[1] = pcm;
    Track at; at.type = TrackType::Audio;
    Clip ac; ac.id = 1; ac.assetId = 1; ac.timelineStart = 0; ac.duration = SecondsToTicks(1.5);
    at.clips.push_back(ac);
    snap.audioTracks.push_back(at);

    ExportSettings es;
    es.outputPath = mp4Path;
    es.width = 320;
    es.height = 180;
    es.fps = { 30, 1 };
    es.videoBitrate = 2000000;
    es.preferNvenc = true;
    ExportProgress ep;

    auto renderCb = [](TickTime t, int32_t w, int32_t h, std::vector<uint8_t>& buf) {
        const uint8_t r = static_cast<uint8_t>(std::clamp(static_cast<int>(TicksToSeconds(t) * 160.0), 0, 255));
        for (int32_t i = 0; i < w * h; ++i) {
            buf[i * 4 + 0] = 200;
            buf[i * 4 + 1] = 80;
            buf[i * 4 + 2] = r;
            buf[i * 4 + 3] = 255;
        }
        return true;
    };

    const bool expOk = RunMp4ExportSync(es, SecondsToTicks(1.5), snap, renderCb, &ep);
    EXPECT_TRUE(expOk);
    if (!expOk) std::printf("  export err: %s\n", ep.GetError().c_str());

    MediaAsset probed;
    std::string probeErr;
    EXPECT_TRUE(ProbeMediaFile(mp4Path, &probed, &probeErr));
    EXPECT_TRUE(probed.hasVideo && probed.hasAudio);
    EXPECT_TRUE(probed.width == 320 && probed.height == 180);
    EXPECT_TRUE(TicksToSeconds(probed.duration) > 1.2);
    probed.id = 99;

    VideoDecoderPool pool(32);
    auto f0 = pool.GetFrame(probed, 0);
    auto f1 = pool.GetFrame(probed, SecondsToTicks(1.0));
    EXPECT_TRUE(f0 != nullptr && f0->width == 320 && f0->height == 180);
    EXPECT_TRUE(f1 != nullptr && f1->width == 320 && f1->height == 180);

    auto decodedPcm = DecodeAudioToStereoPcm(mp4Path, 48000);
    EXPECT_TRUE(decodedPcm != nullptr && decodedPcm->FrameCount() > 48000);
    auto peaks = ComputeWaveformPeaks(*decodedPcm, 400.0);
    EXPECT_TRUE(!peaks.empty());
    float maxPeak = 0.0f;
    for (const auto& pk : peaks) maxPeak = std::max(maxPeak, pk.maxVal);
    EXPECT_TRUE(maxPeak > 0.1f);

    // Dynamic stereo waveform sampler: zoomed-in PCM, zoomed-out envelope, gain scaling & clip detection
    DecodedAudioBuffer syn;
    syn.sampleRate = 1000;
    syn.channels = 2;
    syn.left.assign(1000, 0.0f);
    syn.right.assign(1000, 0.0f);
    syn.left[500] = 0.6f;
    syn.right[500] = -0.4f;
    auto synPeaks = ComputeWaveformPeaks(syn, 50.0);
    // Zoomed-in exact sample check
    auto colIn = SampleStereoWaveformColumn(&syn, &synPeaks, 50.0, 0.499, 0.502, 1.0f);
    EXPECT_NEAR(colIn.maxL, 0.6f, 1e-4);
    EXPECT_NEAR(colIn.minR, -0.4f, 1e-4);
    EXPECT_TRUE(!colIn.clipped);
    // Gain 2.0x (+6 dB) doubles and flags clipping past 1.0
    auto colClip = SampleStereoWaveformColumn(&syn, &synPeaks, 50.0, 0.499, 0.502, 2.0f);
    EXPECT_NEAR(colClip.maxL, 1.0f, 1e-4);
    EXPECT_TRUE(colClip.clipped);
    // Zoomed-out multi-bucket envelope preserves transient
    auto colOut = SampleStereoWaveformColumn(&syn, &synPeaks, 50.0, 0.0, 0.99, 1.0f);
    EXPECT_NEAR(colOut.maxL, 0.6f, 1e-4);
    EXPECT_NEAR(colOut.minR, -0.4f, 1e-4);
    // Zero gain returns flat zero
    auto colZero = SampleStereoWaveformColumn(&syn, &synPeaks, 50.0, 0.0, 0.99, 0.0f);
    EXPECT_NEAR(colZero.maxL, 0.0f, 1e-6);

    std::printf("[PASS] TestMediaExportProbeDecodeAndD3D11 (encoder=%s, peaks=%zu, maxPeak=%.2f)\n",
                ep.GetUsedEncoder().c_str(), peaks.size(), maxPeak);
    pool.Clear();
    std::filesystem::remove(mp4Path);
}

static void TestAdvancedEditingCommands() {
    Project proj;
    EXPECT_TRUE(proj.sequence.videoTracks.size() == 3);
    EXPECT_TRUE(proj.sequence.audioTracks.size() == 4);
    EXPECT_TRUE(proj.sequence.videoTracks[0].sourcePatch && proj.sequence.audioTracks[0].sourcePatch);

    MediaAsset a;
    a.id = proj.AllocId(); a.name = "vid.mp4"; a.hasVideo = true; a.hasAudio = true;
    a.duration = 10 * kTicksPerSecond;
    proj.assets.push_back(a);

    EntityId vcId = AppendAssetToTimeline(proj, a.id, 0);
    EXPECT_TRUE(vcId != 0);

    // Move clip vertically from V1 -> V2 (linked audio moves A1 -> A2)
    EXPECT_TRUE(MoveClipToTrack(proj, vcId, kTicksPerSecond, 1, true));
    EXPECT_TRUE(proj.sequence.videoTracks[0].clips.empty());
    EXPECT_TRUE(proj.sequence.videoTracks[1].clips.size() == 1);
    EXPECT_TRUE(proj.sequence.audioTracks[1].clips.size() == 1);

    // Toggle Link/Unlink
    EXPECT_TRUE(ToggleLinkClips(proj, { vcId }));
    EXPECT_TRUE(proj.sequence.FindClipById(vcId)->linkedClipId == 0);
    EntityId acId = proj.sequence.audioTracks[1].clips[0].id;
    EXPECT_TRUE(ToggleLinkClips(proj, { vcId, acId }));
    EXPECT_TRUE(proj.sequence.FindClipById(vcId)->linkedClipId == acId);

    // Toggle Disable
    EXPECT_TRUE(ToggleDisableClips(proj, { vcId }));
    EXPECT_TRUE(proj.sequence.FindClipById(vcId)->disabled && proj.sequence.FindClipById(acId)->disabled);
    EXPECT_TRUE(ToggleDisableClips(proj, { vcId }));
    EXPECT_TRUE(!proj.sequence.FindClipById(vcId)->disabled);

    // Copy & Paste preserves linked pairs with fresh IDs
    ClipClipboard cb = CopyClips(proj, { vcId });
    auto pasted = PasteClips(proj, cb, 12 * kTicksPerSecond);
    EXPECT_TRUE(pasted.size() == 2);
    const Clip* pv = proj.sequence.FindClipById(pasted[0]);
    const Clip* pa = proj.sequence.FindClipById(pasted[1]);
    EXPECT_TRUE(pv && pa && pv->id != vcId && pv->linkedClipId == pa->id && pa->linkedClipId == pv->id);

    // Track Select Forward
    auto fwd = TrackSelectForward(proj, 11 * kTicksPerSecond);
    EXPECT_TRUE(fwd.size() == 2);

    // Speed / Duration (200% halves duration 10s -> 5s, reverse=true, WSOLA=true)
    EXPECT_TRUE(SetClipSpeedDuration(proj, vcId, 200.0, true, true, false));
    EXPECT_NEAR(TicksToSeconds(proj.sequence.FindClipById(vcId)->duration), 5.0, 1e-3);
    EXPECT_TRUE(proj.sequence.FindClipById(vcId)->reverseSpeed);
    EXPECT_TRUE(proj.sequence.FindClipById(acId)->audio.maintainPitch);

    // Rate Stretch stretches 5s -> 10s (speed drops 200% -> 100%)
    EXPECT_TRUE(RateStretchClip(proj, vcId, false, 11 * kTicksPerSecond));
    EXPECT_NEAR(proj.sequence.FindClipById(vcId)->ActiveSpeedParam().defaultValue, 100.0, 1.0);

    // Slip clip (trim right first so source media has headroom)
    EXPECT_TRUE(TrimClipRight(proj, vcId, 5 * kTicksPerSecond, true));
    EXPECT_TRUE(SlipClip(proj, vcId, 2 * kTicksPerSecond));
    EXPECT_NEAR(TicksToSeconds(proj.sequence.FindClipById(vcId)->sourceIn), 2.0, 1e-3);

    // Add / Delete Track
    AddTrack(proj, TrackType::Video);
    EXPECT_TRUE(proj.sequence.videoTracks.size() == 4);
    EXPECT_TRUE(DeleteTrack(proj, TrackType::Video, 3));
    EXPECT_TRUE(proj.sequence.videoTracks.size() == 3);

    // Add Edit at Playhead (Ctrl+K) targets V2/A2 only when targeted
    proj.sequence.videoTracks[1].targeted = true;
    proj.sequence.audioTracks[1].targeted = true;
    EXPECT_TRUE(AddEditAtPlayhead(proj, 3 * kTicksPerSecond));
    EXPECT_TRUE(proj.sequence.videoTracks[1].clips.size() == 3);

    // Rolling & Ripple Edit
    EXPECT_TRUE(RollingEditEdge(proj, proj.sequence.videoTracks[1].clips[0].id, false, SecondsToTicks(3.5)));
    EXPECT_NEAR(TicksToSeconds(proj.sequence.videoTracks[1].clips[0].TimelineEnd()), 3.5, 1e-3);
    EXPECT_NEAR(TicksToSeconds(proj.sequence.videoTracks[1].clips[1].timelineStart), 3.5, 1e-3);

    // Timeline Markers toggle
    EXPECT_TRUE(AddOrToggleMarker(proj, 2 * kTicksPerSecond, "Beat Drop"));
    EXPECT_TRUE(proj.sequence.markers.size() == 1);
    EXPECT_TRUE(!AddOrToggleMarker(proj, 2 * kTicksPerSecond));
    EXPECT_TRUE(proj.sequence.markers.empty());

    std::printf("[PASS] TestAdvancedEditingCommands\n");
}

static void TestAudioLowpassHighpassAndPanInLinearTime() {
    const double sr = 48000.0;
    const uint32_t srcN = 96000; // 2s
    auto buf = std::make_shared<DecodedAudioBuffer>();
    buf->sampleRate = 48000;
    buf->left.resize(srcN);
    buf->right.resize(srcN);
    // 6 kHz high-frequency sine tone
    for (uint32_t i = 0; i < srcN; ++i) {
        const float s = 0.5f * std::sinf(static_cast<float>(2.0 * dsp::kPi * 6000.0 * i / sr));
        buf->left[i] = s;
        buf->right[i] = s;
    }

    AudioMixSnapshot snap;
    snap.sampleRate = 48000;
    snap.pcmByAsset[1] = buf;
    Track tr; tr.type = TrackType::Audio;
    Clip c; c.id = 42; c.assetId = 1; c.timelineStart = 0; c.duration = 2 * kTicksPerSecond;
    c.audio.timeRemapEnabled = true;
    c.audio.speedPercent.defaultValue = 50.0; // M(1.0s) = 0.5s
    c.audio.lowpassEnabled = true;
    c.audio.lowpassCutoffHz.AddOrSetKey(0, 18000.0, InterpType::Hold);
    c.audio.lowpassCutoffHz.AddOrSetKey(kTicksPerSecond, 350.0, InterpType::Hold); // drops at LINEAR t=1.0s!
    tr.clips.push_back(c);
    snap.audioTracks.push_back(tr);

    std::unordered_map<EntityId, ClipMixDspState> dspStates;
    std::vector<float> oL(2048), oR(2048);

    // At linear t=0.6s (open LPF 18 kHz): high energy
    RenderMixedAudioBlock(snap, SecondsToTicks(0.6), 1.0, 2048, 1.0f, false, dspStates, oL.data(), oR.data());
    double eOpen = 0.0; for (uint32_t i = 256; i < 2048; ++i) eOpen += oL[i] * oL[i];

    // At linear t=1.2s (M=0.6s < 1.0s, LPF 350 Hz!): heavily attenuated, proving L(t) not M(t)!
    RenderMixedAudioBlock(snap, SecondsToTicks(1.2), 1.0, 2048, 1.0f, false, dspStates, oL.data(), oR.data());
    double eFilt = 0.0; for (uint32_t i = 256; i < 2048; ++i) eFilt += oL[i] * oL[i];
    EXPECT_TRUE(eOpen > 50.0);
    EXPECT_TRUE(eFilt < eOpen * 0.05);

    // Hard left pan check
    snap.audioTracks[0].clips[0].audio.lowpassEnabled = false;
    snap.audioTracks[0].clips[0].audio.pan.defaultValue = -1.0;
    dspStates.clear();
    RenderMixedAudioBlock(snap, SecondsToTicks(0.2), 1.0, 1024, 1.0f, false, dspStates, oL.data(), oR.data());
    double eL = 0.0, eR = 0.0;
    for (uint32_t i = 0; i < 1024; ++i) { eL += oL[i] * oL[i]; eR += oR[i] * oR[i]; }
    EXPECT_TRUE(eL > 20.0 && eR < 1e-4);

    std::printf("[PASS] TestAudioLowpassHighpassAndPanInLinearTime (eOpen=%.1f, eFilt=%.2f)\n", eOpen, eFilt);
}

static void TestGpuColorBlurCropAndBlend() {
    GpuCompositor comp;
    EXPECT_TRUE(comp.Initialize(nullptr, 128, 128));

    DecodedFrame base;
    base.width = 128; base.height = 128;
    base.bgra.resize(128 * 128 * 4);
    for (int y = 0; y < 128; ++y) {
        for (int x = 0; x < 128; ++x) {
            const size_t i = (y * 128 + x) * 4;
            base.bgra[i + 0] = 40;
            base.bgra[i + 1] = 80;
            base.bgra[i + 2] = 180; // red-ish
            base.bgra[i + 3] = 255;
        }
    }

    // 1. Saturation = 0 produces grayscale (B ~= G ~= R)
    std::vector<uint8_t> out;
    Clip grayClip;
    grayClip.colorGrade.enabled = true;
    grayClip.colorGrade.saturation.defaultValue = 0.0;
    EXPECT_TRUE(comp.CompositeClipPairForTest(base, base, grayClip, 128, 128, out));
    const size_t mid = (64 * 128 + 64) * 4;
    EXPECT_TRUE(std::abs(int(out[mid + 0]) - int(out[mid + 2])) <= 2);

    // 2. Exposure +1 EV brightens mid-tone pixel significantly
    Clip expClip;
    expClip.colorGrade.enabled = true;
    expClip.colorGrade.exposure.defaultValue = 1.0;
    EXPECT_TRUE(comp.CompositeClipPairForTest(base, base, expClip, 128, 128, out));
    EXPECT_TRUE(out[mid + 0] > 65 && out[mid + 1] > 140);

    // 3. Crop left 50% reveals black base on left side
    DecodedFrame black;
    black.width = 128; black.height = 128;
    black.bgra.assign(128 * 128 * 4, 0);
    for (int i = 0; i < 128 * 128; ++i) black.bgra[i * 4 + 3] = 255;
    Clip cropClip;
    cropClip.crop.enabled = true;
    cropClip.crop.left.defaultValue = 50.0;
    EXPECT_TRUE(comp.CompositeClipPairForTest(black, base, cropClip, 128, 128, out));
    EXPECT_TRUE(out[(64 * 128 + 20) * 4 + 2] < 5);
    EXPECT_TRUE(out[(64 * 128 + 100) * 4 + 2] > 150);

    // 4. Gaussian Blur softens a sharp vertical edge
    DecodedFrame step;
    step.width = 128; step.height = 128;
    step.bgra.assign(128 * 128 * 4, 0);
    for (int y = 0; y < 128; ++y) {
        for (int x = 0; x < 128; ++x) {
            const size_t i = (y * 128 + x) * 4;
            const uint8_t v = (x >= 64) ? 255 : 0;
            step.bgra[i + 0] = v; step.bgra[i + 1] = v; step.bgra[i + 2] = v; step.bgra[i + 3] = 255;
        }
    }
    Clip blurClip;
    blurClip.blur.enabled = true;
    blurClip.blur.radius.defaultValue = 16.0;
    EXPECT_TRUE(comp.CompositeClipPairForTest(black, step, blurClip, 128, 128, out));
    const uint8_t leftOfEdge = out[(64 * 128 + 60) * 4 + 2];
    const uint8_t rightOfEdge = out[(64 * 128 + 68) * 4 + 2];
    EXPECT_TRUE(leftOfEdge > 15 && rightOfEdge < 240);

    // 5. Additive blend mode brightens
    Clip addClip;
    addClip.blendMode = BlendMode::Add;
    EXPECT_TRUE(comp.CompositeClipPairForTest(base, base, addClip, 128, 128, out));
    EXPECT_TRUE(out[mid + 0] > 70 && out[mid + 1] > 145);

    std::printf("[PASS] TestGpuColorBlurCropAndBlend (blurEdge=%u/%u)\n", leftOfEdge, rightOfEdge);
}

static void TestGpuZeroCopyD3D11DecodeAndNv12Composite() {
    GpuCompositor comp;
    EXPECT_TRUE(comp.Initialize(nullptr, 320, 180));
    const std::string demoMp4 = DemoSamplePath();
    if (!std::filesystem::exists(demoMp4)) {
        std::printf("[SKIP] TestGpuZeroCopyD3D11DecodeAndNv12Composite (missing demo_sample.mp4)\n");
        return;
    }

    MediaAsset asset;
    std::string err;
    EXPECT_TRUE(ProbeMediaFile(demoMp4, &asset, &err));
    asset.id = 777;

    VideoDecoderPool pool(32);
    pool.AttachD3D11Device(comp.Device(), comp.Context());
    auto f = pool.GetFrame(asset, 0, 0, /*forceCpuBgra=*/false);
    EXPECT_TRUE(f != nullptr && f->width > 0 && f->height > 0);
    if (f) {
        Project p;
        p.sequence.width = 320;
        p.sequence.height = 180;
        p.assets.push_back(asset);
        AppendAssetToTimeline(p, asset.id, 0);
        auto* srv = comp.CompositeSequenceFrame(p, 0, 1, pool, true);
        EXPECT_TRUE(srv != nullptr);
        std::vector<uint8_t> out;
        EXPECT_TRUE(comp.ReadbackCurrentTarget(out));
        int nonBlack = 0;
        for (size_t i = 0; i < out.size(); i += 4) {
            if (out[i + 0] > 10 || out[i + 1] > 10 || out[i + 2] > 10) ++nonBlack;
        }
        EXPECT_TRUE(nonBlack > 1000);
        std::printf("[PASS] TestGpuZeroCopyD3D11DecodeAndNv12Composite (zeroCopy=%s, gpuCnt=%llu, cpuCnt=%llu)\n",
                    f->IsGpuZeroCopy() ? "YES" : "NO",
                    static_cast<unsigned long long>(pool.GpuZeroCopyCount()),
                    static_cast<unsigned long long>(pool.CpuFallbackCount()));
    }
    pool.Clear();
}

static void TestAudioCrossfadeAndPersistence() {
    auto pcm = std::make_shared<DecodedAudioBuffer>();
    pcm->sampleRate = 48000;
    pcm->left.assign(96000, 0.5f);
    pcm->right.assign(96000, 0.5f);

    AudioMixSnapshot snap;
    snap.sampleRate = 48000;
    snap.pcmByAsset[1] = pcm;
    Track tr; tr.type = TrackType::Audio;
    Clip c; c.id = 5; c.assetId = 1; c.timelineStart = 0; c.duration = 2 * kTicksPerSecond;
    c.audio.fadeInTicks = kTicksPerSecond; // 1s fade-in
    c.audio.fadeOutTicks = kTicksPerSecond / 2;
    c.audio.constantPowerFade = true;
    tr.clips.push_back(c);
    snap.audioTracks.push_back(tr);

    std::unordered_map<EntityId, ClipMixDspState> states;
    std::vector<float> oL(512), oR(512);
    // Start of fade-in should be near 0
    RenderMixedAudioBlock(snap, 0, 1.0, 64, 1.0f, false, states, oL.data(), oR.data());
    EXPECT_TRUE(std::fabs(oL[0]) < 0.01f);
    // Midpoint (0.5s) of 1s Constant Power fade-in: sin(pi/4) ~= 0.7071 * 0.5 = 0.3536
    states.clear();
    RenderMixedAudioBlock(snap, SecondsToTicks(0.5), 1.0, 64, 1.0f, false, states, oL.data(), oR.data());
    EXPECT_NEAR(oL[0], 0.5f * std::sinf(static_cast<float>(dsp::kPi * 0.25)), 0.01);

    // Save/load roundtrip preserves fadeInTicks/fadeOutTicks
    const std::string tmpPath = (std::filesystem::temp_directory_path() / "kinetik_test_fade.kproj").string();
    Project p;
    MediaAsset a; a.id = p.AllocId(); a.name = "a.wav"; a.hasAudio = true; a.duration = 2 * kTicksPerSecond;
    p.assets.push_back(a);
    EntityId cid = AppendAssetToTimeline(p, a.id, 0);
    if (Clip* cl = p.sequence.FindClipById(cid)) {
        cl->audio.fadeInTicks = 123456;
        cl->audio.fadeOutTicks = 654321;
        cl->audio.constantPowerFade = false;
    }
    EXPECT_TRUE(SaveProject(p, tmpPath));
    Project loaded;
    EXPECT_TRUE(LoadProject(tmpPath, &loaded));
    const Clip* lc = loaded.sequence.FindClipById(cid);
    EXPECT_TRUE(lc && lc->audio.fadeInTicks == 123456 && lc->audio.fadeOutTicks == 654321 && !lc->audio.constantPowerFade);
    std::filesystem::remove(tmpPath);
    std::printf("[PASS] TestAudioCrossfadeAndPersistence\n");
}

static void TestStressStabilityAndConcurrency() {
    // A. Concurrent VideoDecoderPool stress (TryGetFrameAsync + PrefetchAhead + Clear)
    {
        VideoDecoderPool pool(32);
        MediaAsset dummy;
        dummy.id = 999;
        dummy.hasVideo = true;
        dummy.fps = { 60, 1 };
        dummy.duration = 60 * kTicksPerSecond;
        dummy.path = DemoSamplePath();

        std::atomic<bool> done{ false };
        std::thread t1([&]() {
            for (int i = 0; i < 100; ++i) {
                (void)pool.TryGetFrameAsync(dummy, FrameToTicks(i % 30, dummy.fps), 320);
                pool.PrefetchAhead(dummy, FrameToTicks(i % 30, dummy.fps), 1, 5, 320);
            }
            done.store(true, std::memory_order_release);
        });
        std::thread t2([&]() {
            for (int i = 0; i < 100; ++i) {
                if (i % 5 == 0) pool.Clear();
                (void)pool.TryGetFrameAsync(dummy, FrameToTicks((i * 3) % 30, dummy.fps), 320);
            }
        });
        t1.join();
        t2.join();
        pool.Clear();
        EXPECT_TRUE(done.load());
    }

    // B. RenderMixedAudioBlock with outputSampleRateOverride across 1,000 clips
    {
        auto pcm = std::make_shared<DecodedAudioBuffer>();
        pcm->sampleRate = 48000;
        pcm->left.assign(48000, 0.25f);
        pcm->right.assign(48000, 0.25f);

        AudioMixSnapshot snap;
        snap.sampleRate = 44100; // intentionally differ from override
        snap.pcmByAsset[1] = pcm;
        Track tr;
        tr.type = TrackType::Audio;
        for (int i = 0; i < 1000; ++i) {
            Clip c;
            c.id = static_cast<EntityId>(i + 1);
            c.assetId = 1;
            c.timelineStart = static_cast<TickTime>(i) * (kTicksPerSecond / 2);
            c.duration = kTicksPerSecond / 2;
            tr.clips.push_back(c);
        }
        snap.audioTracks.push_back(std::move(tr));

        std::unordered_map<EntityId, ClipMixDspState> states;
        std::vector<float> oL(512), oR(512);
        RenderMixedAudioBlock(snap, 0, 1.0, 512, 1.0f, false, states, oL.data(), oR.data(), 48000);
        double energy = 0.0;
        for (uint32_t i = 0; i < 512; ++i) energy += std::fabs(oL[i]) + std::fabs(oR[i]);
        EXPECT_TRUE(energy > 10.0);
    }

    std::printf("[PASS] TestStressStabilityAndConcurrency\n");
}

static void TestLongRecordingPagedAudioAndZoom() {
    const std::string mp4Path = (std::filesystem::temp_directory_path() / "kinetik_test_paged_audio.mp4").string();
    {
        // Generate a 3-second 440Hz stereo tone MP4
        auto tone = std::make_shared<DecodedAudioBuffer>();
        tone->sampleRate = 48000;
        tone->channels = 2;
        const size_t n = 48000u * 3u;
        tone->left.resize(n);
        tone->right.resize(n);
        for (size_t i = 0; i < n; ++i) {
            const float s = 0.45f * std::sinf(static_cast<float>(2.0 * dsp::kPi * 440.0 * static_cast<double>(i) / 48000.0));
            tone->left[i] = s;
            tone->right[i] = s;
        }
        tone->totalFrames = static_cast<int64_t>(n);

        AudioMixSnapshot snap;
        snap.sampleRate = 48000;
        snap.pcmByAsset[1] = tone;
        Track tr;
        tr.type = TrackType::Audio;
        Clip c;
        c.id = 10; c.assetId = 1; c.timelineStart = 0; c.duration = 3 * kTicksPerSecond;
        tr.clips.push_back(c);
        snap.audioTracks.push_back(tr);

        ExportSettings es;
        es.outputPath = mp4Path;
        es.width = 128; es.height = 72; es.fps = { 30, 1 };
        es.preferNvenc = false;
        auto blackCb = [](TickTime, int32_t w, int32_t h, std::vector<uint8_t>& outBgra) {
            outBgra.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0);
            return true;
        };
        EXPECT_TRUE(RunMp4ExportSync(es, 3 * kTicksPerSecond, snap, blackCb, nullptr));
    }

    // 1. Paged audio open & random-access seek (start, middle, end)
    auto paged = OpenAudioForPlayback(mp4Path, 48000, 120, /*forcePaged=*/true);
    EXPECT_TRUE(paged != nullptr && paged->IsPaged());
    EXPECT_TRUE(paged->FrameCount() > 100000);
    if (paged && paged->IsPaged()) {
        std::vector<float> bufL(2048), bufR(2048);
        auto energyAt = [&](double sec) {
            const int64_t start = static_cast<int64_t>(sec * 48000.0);
            paged->ReadRange(start, 2048, bufL.data(), bufR.data(), /*blocking=*/true);
            double e = 0.0;
            for (size_t i = 0; i < 2048; ++i) e += std::fabs(bufL[i]);
            return e;
        };
        const double eEnd = energyAt(2.5);
        const double eStart = energyAt(0.2);
        const double eMid = energyAt(1.5);
        EXPECT_TRUE(eStart > 50.0 && eMid > 50.0 && eEnd > 50.0);

        // 2. RenderMixedAudioBlock with paged audio (both 1x linear and 150% time-remapped)
        AudioMixSnapshot snap;
        snap.sampleRate = 48000;
        snap.pcmByAsset[1] = paged;
        Track tr;
        tr.type = TrackType::Audio;
        Clip c;
        c.id = 20; c.assetId = 1; c.timelineStart = 0; c.duration = 3 * kTicksPerSecond;
        tr.clips.push_back(c);
        snap.audioTracks.push_back(tr);

        std::unordered_map<EntityId, ClipMixDspState> states;
        std::vector<float> oL(1024), oR(1024);
        RenderMixedAudioBlock(snap, SecondsToTicks(2.2), 1.0, 1024, 1.0f, false, states, oL.data(), oR.data(), 48000, true);
        double mixE1 = 0.0;
        for (size_t i = 0; i < 1024; ++i) mixE1 += std::fabs(oL[i]);
        EXPECT_TRUE(mixE1 > 20.0);

        snap.audioTracks[0].clips[0].audio.timeRemapEnabled = true;
        snap.audioTracks[0].clips[0].audio.speedPercent.defaultValue = 150.0;
        states.clear();
        RenderMixedAudioBlock(snap, SecondsToTicks(1.0), 1.0, 1024, 1.0f, false, states, oL.data(), oR.data(), 48000, true);
        double mixE2 = 0.0;
        for (size_t i = 0; i < 1024; ++i) mixE2 += std::fabs(oL[i]);
        EXPECT_TRUE(mixE2 > 20.0);
    }

    // 3. Streaming full-duration waveform peaks + cancel hook
    int progressCalls = 0;
    auto peakSet = StreamWaveformPeaksFromFile(
        mp4Path, 48000, 100.0,
        []() { return false; },
        [&](std::shared_ptr<const WaveformPeakSet>) { ++progressCalls; });
    EXPECT_TRUE(peakSet != nullptr && peakSet->peaks.size() >= 280);
    float maxPk = 0.0f;
    if (peakSet) {
        for (const auto& pk : peakSet->peaks) maxPk = std::max(maxPk, pk.maxVal);
    }
    EXPECT_TRUE(maxPk > 0.2f);
    EXPECT_TRUE(progressCalls >= 1);

    // 4. Unlimited DecodeAudioToStereoPcm default (maxSeconds=0)
    auto fullPcm = DecodeAudioToStereoPcm(mp4Path, 48000);
    EXPECT_TRUE(fullPcm != nullptr && fullPcm->FrameCount() > 130000);

    const size_t pagedFrames = paged ? paged->FrameCount() : 0;
    paged.reset(); // Release open FFmpeg handle before deleting temp MP4 on Windows
    std::filesystem::remove(mp4Path);
    std::printf("[PASS] TestLongRecordingPagedAudioAndZoom (frames=%zu, peaks=%zu, maxPk=%.2f)\n",
                pagedFrames, peakSet ? peakSet->peaks.size() : 0, maxPk);
}

static void TestPlaybackFifoNoBackwardSeekAndDropTelemetry() {
    GpuCompositor comp;
    EXPECT_TRUE(comp.Initialize(nullptr, 320, 180));
    const std::string demoMp4 = DemoSamplePath();
    if (!std::filesystem::exists(demoMp4)) {
        std::printf("[SKIP] TestPlaybackFifoNoBackwardSeekAndDropTelemetry (missing demo_sample.mp4)\n");
        return;
    }

    MediaAsset asset;
    std::string err;
    EXPECT_TRUE(ProbeMediaFile(demoMp4, &asset, &err));
    asset.id = 888;

    Project p;
    p.sequence.width = 320;
    p.sequence.height = 180;
    p.sequence.fps = asset.fps;
    p.assets.push_back(asset);
    AppendAssetToTimeline(p, asset.id, 0);

    VideoDecoderPool pool(64);
    pool.AttachD3D11Device(comp.Device(), comp.Context());
    pool.SetPlaybackMode(true, 1);

    // 1. Cold frame request reports exactHit == false (real drop telemetry)
    bool exactHit = true;
    (void)pool.TryGetFrameAsync(asset, 0, 0, &exactHit);
    EXPECT_TRUE(!exactHit);

    // 2. Deep 20-frame prefetch populates frames 1..10 sequentially without backward GOP seek
    pool.PrefetchAhead(asset, 0, 1, 20, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    int hits = 0;
    for (int f = 1; f <= 10; ++f) {
        bool hit = false;
        (void)pool.TryGetFrameAsync(asset, FrameToTicks(f, asset.fps), 0, &hit);
        if (!hit) {
            for (int tries = 0; tries < 50 && !hit; ++tries) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                (void)pool.TryGetFrameAsync(asset, FrameToTicks(f, asset.fps), 0, &hit);
            }
        }
        if (hit) ++hits;
    }
    EXPECT_TRUE(hits >= 9);
    EXPECT_TRUE(pool.GpuZeroCopyCount() > 0);

    // 3. CompositeSequenceFrame outFrameMissed reports false on cached frame, true on uncached far frame
    bool missedCached = true;
    (void)comp.CompositeSequenceFrame(p, FrameToTicks(10, asset.fps), 1, pool, /*syncDecode=*/false, 0, &missedCached);
    EXPECT_TRUE(!missedCached);

    bool missedFar = false;
    const TickTime farTick = std::min<TickTime>(std::max<TickTime>(0, asset.duration - FrameDurationTicks(asset.fps) * 2),
                                                FrameToTicks(120, asset.fps));
    (void)comp.CompositeSequenceFrame(p, farTick, 1, pool, /*syncDecode=*/false, 0, &missedFar);
    EXPECT_TRUE(missedFar);

    pool.SetPlaybackMode(false, 1);
    pool.Clear();
    std::printf("[PASS] TestPlaybackFifoNoBackwardSeekAndDropTelemetry (hits=%d/10, gpuCnt=%llu)\n",
                hits, static_cast<unsigned long long>(pool.GpuZeroCopyCount()));
}

static void TestMiddleClickSeekDuringPlaybackNoPingPong() {
    GpuCompositor comp;
    EXPECT_TRUE(comp.Initialize(nullptr, 320, 180));
    const std::string demoMp4 = DemoSamplePath();
    if (!std::filesystem::exists(demoMp4)) {
        std::printf("[SKIP] TestMiddleClickSeekDuringPlaybackNoPingPong (missing demo_sample.mp4)\n");
        return;
    }

    MediaAsset asset;
    std::string err;
    EXPECT_TRUE(ProbeMediaFile(demoMp4, &asset, &err));
    asset.id = 889;

    Project p;
    p.sequence.width = 320;
    p.sequence.height = 180;
    p.sequence.fps = asset.fps;
    p.assets.push_back(asset);
    AppendAssetToTimeline(p, asset.id, 0);

    VideoDecoderPool pool(64);
    pool.AttachD3D11Device(comp.Device(), comp.Context());
    pool.SetPlaybackMode(true, 1);

    // 1. Start playback around frame 40 and queue future prefetch jobs 41..60
    (void)comp.CompositeSequenceFrame(p, FrameToTicks(40, asset.fps), 1, pool, false, 1);
    pool.PrefetchAhead(asset, FrameToTicks(40, asset.fps), 1, 20, 0);

    // Prime Source Monitor at frame 0 (caches once in sourceSrv_)
    (void)comp.CompositeSingleAssetFrame(asset, 0, pool, 720);
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    (void)comp.CompositeSingleAssetFrame(asset, 0, pool, 720);

    // 2. Simulate middle-click backward seek to frame 5 during active playback
    pool.FlushQueues();
    bool missed = false;
    (void)comp.CompositeSequenceFrame(p, FrameToTicks(5, asset.fps), 1, pool, false, 1, &missed);
    std::this_thread::sleep_for(std::chrono::milliseconds(250));

    // Step forward through frames 6..15 while Source Monitor stays idle at frame 0
    int hits = 0;
    for (int f = 6; f <= 15; ++f) {
        (void)comp.CompositeSingleAssetFrame(asset, 0, pool, 720);
        bool fMissed = false;
        (void)comp.CompositeSequenceFrame(p, FrameToTicks(f, asset.fps), 1, pool, false, 1, &fMissed);
        if (fMissed) {
            for (int tries = 0; tries < 50 && fMissed; ++tries) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                (void)comp.CompositeSequenceFrame(p, FrameToTicks(f, asset.fps), 1, pool, false, 1, &fMissed);
            }
        }
        if (!fMissed) ++hits;
    }
    EXPECT_TRUE(hits >= 9);
    const uint64_t gpuCnt = pool.GpuZeroCopyCount();
    EXPECT_TRUE(gpuCnt > 0 && gpuCnt < 120);

    pool.SetPlaybackMode(false, 1);
    pool.Clear();
    std::printf("[PASS] TestMiddleClickSeekDuringPlaybackNoPingPong (hits=%d/10, gpuCnt=%llu)\n",
                hits, static_cast<unsigned long long>(gpuCnt));
}

static void TestKeyboardShortcutsPersistenceAndEditing() {
    ShortcutMap sm;
    EXPECT_TRUE(sm.PresetIndex() == 0);
    EXPECT_TRUE(sm.PrimaryShortcutText(ShortcutAction::RippleTrimPrev) == "Q");
    EXPECT_TRUE(sm.PrimaryShortcutText(ShortcutAction::AddEdit) == "Ctrl+K");
    EXPECT_TRUE(sm.PrimaryShortcutText(ShortcutAction::ZoomIn) == "=");

    // Preset 1: Kinetik Fast Edit
    sm.LoadPreset(1);
    EXPECT_TRUE(sm.PresetIndex() == 1);
    EXPECT_TRUE(sm.PrimaryShortcutText(ShortcutAction::AddEdit) == "E");
    EXPECT_TRUE(sm.PrimaryShortcutText(ShortcutAction::RippleDelete) == "D");

    // Rebind Q with conflict replacement -> steals Q from Ripple Trim Previous
    sm.LoadPreset(0);
    std::vector<std::string> replaced;
    EXPECT_TRUE(sm.AddBinding(ShortcutAction::AddEdit, { "Q" }, true, &replaced));
    EXPECT_TRUE(sm.PresetIndex() == 2);
    EXPECT_TRUE(replaced.size() == 1 && replaced[0] == "Ripple Trim Previous");
    EXPECT_TRUE(sm.PrimaryShortcutText(ShortcutAction::RippleTrimPrev).empty());
    EXPECT_TRUE(sm.AllShortcutsText(ShortcutAction::AddEdit) == "Ctrl+K, Q");

    // Remove single binding & clear all bindings
    EXPECT_TRUE(sm.RemoveBinding(ShortcutAction::AddEdit, 0));
    EXPECT_TRUE(sm.PrimaryShortcutText(ShortcutAction::AddEdit) == "Q");
    sm.ClearBindings(ShortcutAction::ToggleSnap);
    EXPECT_TRUE(sm.PrimaryShortcutText(ShortcutAction::ToggleSnap).empty());

    // Save/load JSON roundtrip preserves custom bindings and explicitly empty [] commands
    const std::string tmpJson = (std::filesystem::temp_directory_path() / "kinetik_test_shortcuts.json").string();
    EXPECT_TRUE(sm.SaveToFile(tmpJson));

    ShortcutMap loaded;
    EXPECT_TRUE(loaded.LoadFromFile(tmpJson));
    EXPECT_TRUE(loaded.PresetIndex() == 2);
    EXPECT_TRUE(loaded.PrimaryShortcutText(ShortcutAction::AddEdit) == "Q");
    EXPECT_TRUE(loaded.PrimaryShortcutText(ShortcutAction::RippleTrimPrev).empty());
    EXPECT_TRUE(loaded.PrimaryShortcutText(ShortcutAction::ToggleSnap).empty());
    EXPECT_TRUE(loaded.PrimaryShortcutText(ShortcutAction::PlayPause) == "Space");

    std::filesystem::remove(tmpJson);
    std::printf("[PASS] TestKeyboardShortcutsPersistenceAndEditing\n");
}

static void TestOverlappingClipsLookupAndAudioMix() {
    Project p;
    MediaAsset a;
    a.id = p.AllocId();
    a.name = "long.mp4";
    a.hasVideo = true;
    a.hasAudio = true;
    a.fps = { 60, 1 };
    a.sampleRate = 48000;
    a.duration = SecondsToTicks(7400.0);
    p.assets.push_back(a);

    // 5 short intro clips (0..7.65s) + 1 long clip (7.65..7372.65s) moved onto 0s
    const double starts[] = { 0.0, 2.0, 4.0, 5.5, 6.5 };
    const double durs[]   = { 2.0, 2.0, 1.5, 1.0, 1.15 };
    for (int i = 0; i < 5; ++i) {
        AppendAssetToTimeline(p, a.id, SecondsToTicks(starts[i]), 0, 0, SecondsToTicks(starts[i]), SecondsToTicks(durs[i]));
    }
    const EntityId longVId = AppendAssetToTimeline(p, a.id, SecondsToTicks(7.65), 0, 0, 0, SecondsToTicks(7365.0));
    EXPECT_TRUE(!p.sequence.videoTracks[0].hasOverlappingClips);
    EXPECT_TRUE(!p.sequence.audioTracks[0].hasOverlappingClips);

    // Overlap long clip onto 0s over the 5 short clips
    EXPECT_TRUE(MoveClip(p, longVId, 0, true));
    const Track& v1 = p.sequence.videoTracks[0];
    const Track& a1 = p.sequence.audioTracks[0];
    EXPECT_TRUE(v1.hasOverlappingClips);
    EXPECT_TRUE(a1.hasOverlappingClips);

    // Lookup past all short clips (3702s) MUST find the long clip (not -1)
    const int vIdx = v1.FindClipAt(SecondsToTicks(3702.0));
    EXPECT_TRUE(vIdx >= 0 && v1.clips[static_cast<size_t>(vIdx)].id == longVId);

    const auto [aBeg, aEnd] = a1.FindVisibleRange(SecondsToTicks(3702.0), SecondsToTicks(3702.05));
    bool foundLongAudio = false;
    for (size_t i = aBeg; i < aEnd; ++i) {
        if (a1.clips[i].linkedClipId == longVId) foundLongAudio = true;
    }
    EXPECT_TRUE(foundLongAudio);

    // Audio mix at 10.0s (past the short intro clips) must produce non-zero energy
    auto pcm = std::make_shared<DecodedAudioBuffer>();
    pcm->sampleRate = 48000;
    pcm->left.assign(48000 * 12, 0.5f);
    pcm->right.assign(48000 * 12, 0.5f);
    AudioMixSnapshot snap;
    snap.sampleRate = 48000;
    snap.pcmByAsset[a.id] = pcm;
    snap.audioTracks = p.sequence.audioTracks;
    std::unordered_map<EntityId, ClipMixDspState> states;
    std::vector<float> oL(512), oR(512);
    RenderMixedAudioBlock(snap, SecondsToTicks(10.0), 1.0, 512, 1.0f, false, states, oL.data(), oR.data());
    double energy = 0.0;
    for (uint32_t i = 0; i < 512; ++i) energy += std::fabs(oL[i]) + std::fabs(oR[i]);
    EXPECT_TRUE(energy > 50.0);

    // Deleting the overlapping clip clears hasOverlappingClips and keeps lookup accurate
    EXPECT_TRUE(DeleteClips(p, { longVId }, true));
    EXPECT_TRUE(!p.sequence.videoTracks[0].hasOverlappingClips);
    EXPECT_TRUE(!p.sequence.audioTracks[0].hasOverlappingClips);
    EXPECT_TRUE(p.sequence.videoTracks[0].FindClipAt(SecondsToTicks(3702.0)) == -1);
    EXPECT_TRUE(p.sequence.videoTracks[0].FindClipAt(SecondsToTicks(1.0)) >= 0);

    // TrimClipRight extending clip 0 over clip 1 must update hasOverlappingClips
    const EntityId c0Id = p.sequence.videoTracks[0].clips[0].id;
    EXPECT_TRUE(TrimClipRight(p, c0Id, SecondsToTicks(5.0), true));
    EXPECT_TRUE(p.sequence.videoTracks[0].hasOverlappingClips);
    EXPECT_TRUE(p.sequence.audioTracks[0].hasOverlappingClips);
    std::printf("[PASS] TestOverlappingClipsLookupAndAudioMix\n");
}

static void TestMultiTrackAudioImportPlaybackAndLinking() {
    const std::string ffmpegExe = BundledFfmpegPath();
    const std::filesystem::path tmpMp4 = std::filesystem::temp_directory_path() / "kinetik_test_multitrack.mp4";
    const std::filesystem::path tmpKproj = std::filesystem::temp_directory_path() / "kinetik_test_multitrack.kproj";
    EXPECT_TRUE(std::filesystem::exists(ffmpegExe));

    // Generate 2s MP4 with 1 video + 3 stereo AAC audio tracks: 440Hz, 880Hz, silence.
    const std::string cmd = "\"\"" + ffmpegExe + "\" -y -v error "
        "-f lavfi -i color=c=blue:s=320x180:r=30:d=2 "
        "-f lavfi -i \"sine=frequency=440:sample_rate=48000:duration=2\" "
        "-f lavfi -i \"sine=frequency=880:sample_rate=48000:duration=2\" "
        "-f lavfi -i \"anullsrc=r=48000:cl=stereo:d=2\" "
        "-map 0:v -map 1:a -map 2:a -map 3:a "
        "-c:v libx264 -preset ultrafast -pix_fmt yuv420p "
        "-c:a aac -ac 2 -ar 48000 -shortest \"" + tmpMp4.string() + "\"\"";
    const int ffRc = std::system(cmd.c_str());
    EXPECT_TRUE(ffRc == 0 && std::filesystem::exists(tmpMp4));
    if (ffRc != 0 || !std::filesystem::exists(tmpMp4)) return;

    MediaAsset asset;
    std::string err;
    EXPECT_TRUE(ProbeMediaFile(tmpMp4.string(), &asset, &err));
    EXPECT_TRUE(asset.hasVideo && asset.hasAudio);
    EXPECT_TRUE(asset.audioStreamCount == 3);

    auto zeroCrossings = [](const std::vector<float>& s) -> int {
        int zc = 0;
        for (size_t i = 1; i < s.size(); ++i) {
            if ((s[i - 1] <= 0.0f && s[i] > 0.0f) || (s[i - 1] >= 0.0f && s[i] < 0.0f)) ++zc;
        }
        return zc;
    };
    auto maxAbs = [](const std::vector<float>& s) -> float {
        float m = 0.0f;
        for (float v : s) m = std::max(m, std::fabs(v));
        return m;
    };

    // Decode all 3 streams directly & verify 440Hz vs 880Hz vs silence are DISTINCT streams.
    auto pcm0 = DecodeAudioToStereoPcm(tmpMp4.string(), 48000, 10, 0);
    auto pcm1 = DecodeAudioToStereoPcm(tmpMp4.string(), 48000, 10, 1);
    auto pcm2 = DecodeAudioToStereoPcm(tmpMp4.string(), 48000, 10, 2);
    EXPECT_TRUE(pcm0 && pcm1 && pcm2);
    EXPECT_TRUE(maxAbs(pcm0->left) > 0.05f);
    EXPECT_TRUE(maxAbs(pcm1->left) > 0.05f);
    EXPECT_TRUE(maxAbs(pcm2->left) < 0.01f);
    const int zc0 = zeroCrossings(pcm0->left);
    const int zc1 = zeroCrossings(pcm1->left);
    EXPECT_TRUE(zc0 > 1000 && zc1 > static_cast<int>(zc0 * 1.7));

    // Verify paged playback opens each stream independently.
    {
        auto pg0 = OpenAudioForPlayback(tmpMp4.string(), 48000, 120, true, 0);
        auto pg1 = OpenAudioForPlayback(tmpMp4.string(), 48000, 120, true, 1);
        auto pg2 = OpenAudioForPlayback(tmpMp4.string(), 48000, 120, true, 2);
        EXPECT_TRUE(pg0 && pg1 && pg2 && pg0->IsPaged() && pg1->IsPaged() && pg2->IsPaged());
        std::vector<float> bL0(4800), bR0(4800), bL1(4800), bR1(4800), bL2(4800), bR2(4800);
        EXPECT_TRUE(pg0->ReadRange(0, 4800, bL0.data(), bR0.data(), true));
        EXPECT_TRUE(pg1->ReadRange(0, 4800, bL1.data(), bR1.data(), true));
        EXPECT_TRUE(pg2->ReadRange(0, 4800, bL2.data(), bR2.data(), true));
        EXPECT_TRUE(maxAbs(bL0) > 0.05f && maxAbs(bL1) > 0.05f && maxAbs(bL2) < 0.01f);
        EXPECT_TRUE(zeroCrossings(bL1) > static_cast<int>(zeroCrossings(bL0) * 1.7));
        pg0.reset(); pg1.reset(); pg2.reset();
    }

    // Single-pass waveform generation across all 3 streams.
    auto allPeaks = StreamAllWaveformPeaksFromFile(tmpMp4.string(), 48000, 100.0, nullptr);
    EXPECT_TRUE(allPeaks.size() == 3);
    auto peakMax = [](const std::shared_ptr<WaveformPeakSet>& ps) -> float {
        float m = 0.0f;
        if (ps) for (const auto& pk : ps->peaks) m = std::max(m, std::max(std::fabs(pk.maxL), std::fabs(pk.minL)));
        return m;
    };
    EXPECT_TRUE(peakMax(allPeaks[0]) > 0.05f);
    EXPECT_TRUE(peakMax(allPeaks[1]) > 0.05f);
    EXPECT_TRUE(peakMax(allPeaks[2]) < 0.01f);

    // AppendAssetToTimeline places V1 + A1(s=0) + A2(s=1) + A3(s=2) in ONE 4-clip link group.
    Project proj;
    asset.id = proj.AllocId();
    proj.assets.push_back(asset);
    const EntityId vId = AppendAssetToTimeline(proj, asset.id, 0);
    EXPECT_TRUE(vId != 0);
    EXPECT_TRUE(proj.sequence.videoTracks[0].clips.size() == 1);
    EXPECT_TRUE(proj.sequence.audioTracks.size() >= 3);
    EXPECT_TRUE(proj.sequence.audioTracks[0].clips.size() == 1 && proj.sequence.audioTracks[0].clips[0].audioStreamIndex == 0);
    EXPECT_TRUE(proj.sequence.audioTracks[1].clips.size() == 1 && proj.sequence.audioTracks[1].clips[0].audioStreamIndex == 1);
    EXPECT_TRUE(proj.sequence.audioTracks[2].clips.size() == 1 && proj.sequence.audioTracks[2].clips[0].audioStreamIndex == 2);

    const auto grp = proj.sequence.GetLinkedGroup(vId);
    EXPECT_TRUE(grp.size() == 4);
    const EntityId g0 = proj.sequence.FindClipById(vId)->linkGroupId;
    EXPECT_TRUE(g0 != 0);
    for (EntityId id : grp) {
        EXPECT_TRUE(proj.sequence.FindClipById(id)->linkGroupId == g0);
    }

    // Audio mix honours each stream independently.
    AudioMixSnapshot snap;
    snap.sampleRate = 48000;
    snap.pcmByAsset[MakeAudioStreamKey(asset.id, 0)] = pcm0;
    snap.pcmByAsset[MakeAudioStreamKey(asset.id, 1)] = pcm1;
    snap.pcmByAsset[MakeAudioStreamKey(asset.id, 2)] = pcm2;
    snap.audioTracks = proj.sequence.audioTracks;

    auto mixEnergy = [&](bool muteA1, bool muteA2, bool muteA3) -> double {
        snap.audioTracks[0].muted = muteA1;
        snap.audioTracks[1].muted = muteA2;
        snap.audioTracks[2].muted = muteA3;
        std::unordered_map<EntityId, ClipMixDspState> states;
        std::vector<float> oL(1024), oR(1024);
        RenderMixedAudioBlock(snap, SecondsToTicks(0.2), 1.0, 1024, 1.0f, false, states, oL.data(), oR.data());
        double e = 0.0;
        for (uint32_t i = 0; i < 1024; ++i) e += std::fabs(oL[i]) + std::fabs(oR[i]);
        return e;
    };
    EXPECT_TRUE(mixEnergy(true, true, false) < 1.0);   // isolated silent stream 2
    EXPECT_TRUE(mixEnergy(true, false, true) > 20.0);  // isolated 880Hz stream 1
    EXPECT_TRUE(mixEnergy(false, true, true) > 20.0);  // isolated 440Hz stream 0

    // Save/Load roundtrip preserves audioStreamCount, audioStreamIndex, linkGroupId.
    EXPECT_TRUE(SaveProject(proj, tmpKproj.string()));
    Project loaded;
    EXPECT_TRUE(LoadProject(tmpKproj.string(), &loaded));
    EXPECT_TRUE(loaded.FindAsset(asset.id)->audioStreamCount == 3);
    EXPECT_TRUE(loaded.sequence.audioTracks[1].clips[0].audioStreamIndex == 1);
    EXPECT_TRUE(loaded.sequence.audioTracks[2].clips[0].audioStreamIndex == 2);
    EXPECT_TRUE(loaded.sequence.GetLinkedGroup(vId).size() == 4);

    // MoveClip moves all 4 together.
    EXPECT_TRUE(MoveClip(proj, vId, SecondsToTicks(1.0), true));
    for (EntityId id : grp) {
        EXPECT_TRUE(proj.sequence.FindClipById(id)->timelineStart == SecondsToTicks(1.0));
    }

    // TrimClipLeft & TrimClipRight trim all 4 together.
    EXPECT_TRUE(TrimClipLeft(proj, vId, SecondsToTicks(1.2), true));
    EXPECT_TRUE(TrimClipRight(proj, vId, SecondsToTicks(2.8), true));
    for (EntityId id : grp) {
        const Clip* c = proj.sequence.FindClipById(id);
        EXPECT_TRUE(c && c->timelineStart == SecondsToTicks(1.2) && c->TimelineEnd() == SecondsToTicks(2.8));
    }

    // RazorCutAt creates a fresh 4-clip link group on the right side.
    EXPECT_TRUE(RazorCutAt(proj, SecondsToTicks(2.0)));
    EXPECT_TRUE(proj.sequence.videoTracks[0].clips.size() == 2);
    EXPECT_TRUE(proj.sequence.audioTracks[0].clips.size() == 2);
    EXPECT_TRUE(proj.sequence.audioTracks[1].clips.size() == 2);
    EXPECT_TRUE(proj.sequence.audioTracks[2].clips.size() == 2);
    const EntityId rVid = proj.sequence.videoTracks[0].clips[1].id;
    const auto rGrp = proj.sequence.GetLinkedGroup(rVid);
    EXPECT_TRUE(rGrp.size() == 4);
    EXPECT_TRUE(proj.sequence.FindClipById(rVid)->linkGroupId != g0);

    // ToggleLinkClips unlinks all 4 and re-links all 4.
    EXPECT_TRUE(ToggleLinkClips(proj, { rVid }));
    for (EntityId id : rGrp) EXPECT_TRUE(!proj.sequence.FindClipById(id)->IsLinked());
    EXPECT_TRUE(ToggleLinkClips(proj, rGrp));
    EXPECT_TRUE(proj.sequence.GetLinkedGroup(rVid).size() == 4);

    // Copy & Paste preserves the 4-clip link group with fresh IDs.
    ClipClipboard cb = CopyClips(proj, { rVid });
    auto pasted = PasteClips(proj, cb, SecondsToTicks(5.0));
    EXPECT_TRUE(pasted.size() == 4);
    const EntityId pGroup = proj.sequence.FindClipById(pasted[0])->linkGroupId;
    EXPECT_TRUE(pGroup != 0 && pGroup != proj.sequence.FindClipById(rVid)->linkGroupId);
    EXPECT_TRUE(proj.sequence.GetLinkedGroup(pasted[0]).size() == 4);

    pcm0.reset(); pcm1.reset(); pcm2.reset();
    snap.pcmByAsset.clear();
    std::filesystem::remove(tmpMp4);
    std::filesystem::remove(tmpKproj);
    std::printf("[PASS] TestMultiTrackAudioImportPlaybackAndLinking (zc0=%d zc1=%d)\n", zc0, zc1);
}

static void TestGpuZeroCopyNvencExportAndHevc() {
    const std::string ffmpegExe = BundledFfmpegPath();
    const std::filesystem::path srcMp4 = std::filesystem::temp_directory_path() / "kinetik_test_exp_src.mp4";
    const std::filesystem::path outH264 = std::filesystem::temp_directory_path() / "kinetik_test_exp_h264.mp4";
    const std::filesystem::path outHevc = std::filesystem::temp_directory_path() / "kinetik_test_exp_hevc.mp4";
    EXPECT_TRUE(std::filesystem::exists(ffmpegExe));

    // Generate 3s 1080p60 synthetic source clip (180 frames) with stereo tone.
    const std::string cmd = "\"\"" + ffmpegExe + "\" -y -v error "
        "-f lavfi -i testsrc2=size=1920x1080:rate=60:duration=3 "
        "-f lavfi -i \"sine=frequency=440:sample_rate=48000:duration=3\" "
        "-c:v libx264 -preset ultrafast -pix_fmt yuv420p "
        "-c:a aac -ac 2 -ar 48000 -shortest \"" + srcMp4.string() + "\"\"";
    const int ffRc = std::system(cmd.c_str());
    EXPECT_TRUE(ffRc == 0 && std::filesystem::exists(srcMp4));
    if (ffRc != 0 || !std::filesystem::exists(srcMp4)) return;

    Project proj;
    MediaAsset asset;
    EXPECT_TRUE(ProbeMediaFile(srcMp4.string(), &asset));
    asset.id = proj.AllocId();
    proj.assets.push_back(asset);
    proj.sequence.width = 1920;
    proj.sequence.height = 1080;
    proj.sequence.fps = { 60, 1 };
    AppendAssetToTimeline(proj, asset.id, 0);

    AudioMixSnapshot snap;
    snap.sampleRate = 48000;
    snap.audioTracks = proj.sequence.audioTracks;
    auto pcm = DecodeAudioToStereoPcm(srcMp4.string(), 48000, 10, 0);
    EXPECT_TRUE(pcm != nullptr);
    snap.pcmByAsset[MakeAudioStreamKey(asset.id, 0)] = pcm;

    GpuCompositor comp;
    EXPECT_TRUE(comp.Initialize(nullptr, 1920, 1080));
    VideoDecoderPool pool(32);
    pool.AttachD3D11Device(comp.Device(), comp.Context());

    auto runCase = [&](const std::filesystem::path& outPath, ExportVideoCodec codec, int32_t preset, TickTime dur, ExportProgress& prog) -> bool {
        RenderFrameD3D11Callback gpuCb = [&](TickTime t, int32_t w, int32_t h) -> ID3D11Texture2D* {
            proj.sequence.width = w;
            proj.sequence.height = h;
            comp.CompositeSequenceFrame(proj, t, 1, pool, /*syncDecode=*/true, /*prefetchDir=*/0);
            return comp.SequenceTexture();
        };
        RenderFrameBgraCallback cpuCb = [&](TickTime t, int32_t w, int32_t h, std::vector<uint8_t>& outBgra) {
            proj.sequence.width = w;
            proj.sequence.height = h;
            comp.CompositeSequenceFrame(proj, t, 1, pool, /*syncDecode=*/true, /*prefetchDir=*/0);
            return comp.ReadbackCurrentTarget(outBgra);
        };
        ExportSettings s;
        s.outputPath = outPath.string();
        s.width = 1920;
        s.height = 1080;
        s.fps = { 60, 1 };
        s.videoBitrate = 16000000;
        s.videoCodec = codec;
        s.presetSpeed = preset;
        s.preferNvenc = true;
        return RunMp4ExportGpuSync(s, dur, snap, comp.Device(), comp.Context(), gpuCb, cpuCb, &prog);
    };

    ExportProgress pH264;
    EXPECT_TRUE(runCase(outH264, ExportVideoCodec::H264, 1, SecondsToTicks(3.0), pH264));
    EXPECT_TRUE(pH264.succeeded.load());
    if (pH264.GetUsedEncoder() == "h264_nvenc") {
        EXPECT_TRUE(pH264.usedZeroCopyGpu.load());
    }
    MediaAsset probedH264;
    EXPECT_TRUE(ProbeMediaFile(outH264.string(), &probedH264));
    EXPECT_TRUE(probedH264.hasVideo && probedH264.hasAudio && probedH264.width == 1920 && probedH264.height == 1080);

    ExportProgress pHevc;
    EXPECT_TRUE(runCase(outHevc, ExportVideoCodec::HEVC, 2, SecondsToTicks(1.0), pHevc));
    EXPECT_TRUE(pHevc.succeeded.load());
    MediaAsset probedHevc;
    EXPECT_TRUE(ProbeMediaFile(outHevc.string(), &probedHevc));
    EXPECT_TRUE(probedHevc.hasVideo && probedHevc.hasAudio && probedHevc.width == 1920 && probedHevc.height == 1080);

    const float h264Fps = pH264.currentFps.load();
    const bool h264Zc = pH264.usedZeroCopyGpu.load();
    const std::string h264Enc = pH264.GetUsedEncoder();
    const float hevcFps = pHevc.currentFps.load();
    const bool hevcZc = pHevc.usedZeroCopyGpu.load();
    const std::string hevcEnc = pHevc.GetUsedEncoder();

    pool.Clear();
    pcm.reset();
    snap.pcmByAsset.clear();
    std::filesystem::remove(srcMp4);
    std::filesystem::remove(outH264);
    std::filesystem::remove(outHevc);
    std::printf("[PASS] TestGpuZeroCopyNvencExportAndHevc (%s=%.1f fps zc=%s, %s=%.1f fps zc=%s)\n",
                h264Enc.c_str(), h264Fps, h264Zc ? "YES" : "NO",
                hevcEnc.c_str(), hevcFps, hevcZc ? "YES" : "NO");
}

static void TestMultiClipMoveAndLinkedSelection() {
    Project p;
    MediaAsset a;
    a.id = p.AllocId();
    a.name = "linked.mp4";
    a.hasVideo = true;
    a.hasAudio = true;
    a.audioStreamCount = 1;
    a.fps = { 30, 1 };
    a.duration = SecondsToTicks(10.0);
    p.assets.push_back(a);

    const EntityId v1 = AppendAssetToTimeline(p, a.id, SecondsToTicks(1.0), 0, 0, 0, SecondsToTicks(2.0));
    const EntityId v2 = AppendAssetToTimeline(p, a.id, SecondsToTicks(4.0), 0, 0, 0, SecondsToTicks(2.0));
    EXPECT_TRUE(p.sequence.GetLinkedGroup(v1).size() == 2);
    EXPECT_TRUE(p.sequence.GetLinkedGroup(v2).size() == 2);

    // Move both linked clip groups forward by +3s and up +1 video track simultaneously.
    EXPECT_TRUE(MoveClips(p, { v1, v2 }, SecondsToTicks(3.0), 1, 0, true));
    EXPECT_TRUE(p.sequence.videoTracks[1].clips.size() == 2);
    EXPECT_TRUE(p.sequence.videoTracks[0].clips.empty());
    EXPECT_TRUE(std::llabs(p.sequence.FindClipById(v1)->timelineStart - SecondsToTicks(4.0)) < 100);
    EXPECT_TRUE(std::llabs(p.sequence.FindClipById(v2)->timelineStart - SecondsToTicks(7.0)) < 100);
    for (EntityId id : p.sequence.GetLinkedGroup(v1)) {
        EXPECT_TRUE(std::llabs(p.sequence.FindClipById(id)->timelineStart - SecondsToTicks(4.0)) < 100);
    }

    // Clamp at 0s (trying to move -10s shifts by -4s, preserving relative 3s gap!)
    EXPECT_TRUE(MoveClips(p, { v1, v2 }, -SecondsToTicks(10.0), 0, 0, true));
    EXPECT_TRUE(p.sequence.FindClipById(v1)->timelineStart == 0);
    EXPECT_TRUE(std::llabs(p.sequence.FindClipById(v2)->timelineStart - SecondsToTicks(3.0)) < 100);

    std::printf("[PASS] TestMultiClipMoveAndLinkedSelection\n");
}

static void TestTextClipCreationAndGpuComposite() {
    Project p;
    p.sequence.width = 640;
    p.sequence.height = 360;
    p.sequence.fps = { 30, 1 };
    const EntityId tid = AddTextClip(p, 0, "KINETIK", -1, SecondsToTicks(5.0));
    Clip* tc = p.sequence.FindClipById(tid);
    EXPECT_TRUE(tc != nullptr && tc->IsTextClip());
    tc->text.fontSize = 96.0f;
    tc->text.color[0] = 1.0f; tc->text.color[1] = 1.0f; tc->text.color[2] = 1.0f; tc->text.color[3] = 1.0f;
    tc->text.bgEnabled = true;
    tc->text.bgColor[0] = 0.0f; tc->text.bgColor[1] = 0.3f; tc->text.bgColor[2] = 0.9f; tc->text.bgColor[3] = 1.0f;

    // Save/load roundtrip preserves TextParams
    const std::string tmpProj = (std::filesystem::temp_directory_path() / "kinetik_test_text.kproj").string();
    std::string err;
    EXPECT_TRUE(SaveProject(p, tmpProj, &err));
    Project loaded;
    EXPECT_TRUE(LoadProject(tmpProj, &loaded, &err));
    std::filesystem::remove(tmpProj);
    const Clip* ltc = loaded.sequence.FindClipById(tid);
    EXPECT_TRUE(ltc != nullptr && ltc->IsTextClip() && ltc->text.text == "KINETIK" && ltc->text.bgEnabled);

    // GPU rasterize & composite onto black sequence produces visible bright + blue pixels
    GpuCompositor comp;
    EXPECT_TRUE(comp.Initialize(nullptr, 640, 360));
    auto frame = comp.RasterizeTextClip(tc->text, 640, 360);
    EXPECT_TRUE(frame && frame->width == 640 && frame->height == 360);
    size_t nonZero = 0;
    for (size_t i = 3; i < frame->bgra.size(); i += 4) {
        if (frame->bgra[i] > 10) ++nonZero;
    }
    EXPECT_TRUE(nonZero > 500);

    VideoDecoderPool pool(8);
    pool.AttachD3D11Device(comp.Device(), comp.Context());
    EXPECT_TRUE(comp.CompositeSequenceFrame(p, SecondsToTicks(1.0), 1, pool, true) != nullptr);
    std::vector<uint8_t> outBgra;
    EXPECT_TRUE(comp.ReadbackCurrentTarget(outBgra));
    size_t brightPx = 0;
    for (size_t i = 0; i < outBgra.size(); i += 4) {
        if (outBgra[i] > 80 || outBgra[i + 1] > 80 || outBgra[i + 2] > 80) ++brightPx;
    }
    EXPECT_TRUE(brightPx > 500);
    std::printf("[PASS] TestTextClipCreationAndGpuComposite (alphaPx=%zu, brightPx=%zu)\n", nonZero, brightPx);
}

static void TestPreferencesPersistence() {
    Preferences p;
    p.defaultStillDurationSec = 7.5f;
    p.accentPreset = 2;
    p.clipCornerRadius = 6.0f;
    p.scrollbarSize = 15.0f;
    p.autoSaveIntervalMin = 12;
    p.showTooltips = false;

    const std::string tmpPath = (std::filesystem::temp_directory_path() / "kinetik_test_prefs.json").string();
    EXPECT_TRUE(SavePreferencesToFile(tmpPath, p));

    Preferences loaded;
    EXPECT_TRUE(LoadPreferencesFromFile(tmpPath, loaded));
    std::filesystem::remove(tmpPath);

    EXPECT_TRUE(std::fabs(loaded.defaultStillDurationSec - 7.5f) < 1e-3f);
    EXPECT_TRUE(loaded.accentPreset == 2);
    EXPECT_TRUE(std::fabs(loaded.clipCornerRadius - 6.0f) < 1e-3f);
    EXPECT_TRUE(std::fabs(loaded.scrollbarSize - 15.0f) < 1e-3f);
    EXPECT_TRUE(loaded.autoSaveIntervalMin == 12);
    EXPECT_TRUE(!loaded.showTooltips);
    std::printf("[PASS] TestPreferencesPersistence\n");
}

int main() {
    TestTimeMath();
    TestKeyframesAndGraphFreeze();
    TestTrackSearchAndBinsOnTop();
    TestCommandsAndUndoRedo();
    TestProjectSaveLoadRoundtrip();
    TestAudioDspAndLinearFilterTiming();
    TestMediaExportProbeDecodeAndD3D11();
    TestAdvancedEditingCommands();
    TestAudioLowpassHighpassAndPanInLinearTime();
    TestGpuColorBlurCropAndBlend();
    TestGpuZeroCopyD3D11DecodeAndNv12Composite();
    TestAudioCrossfadeAndPersistence();
    TestStressStabilityAndConcurrency();
    TestLongRecordingPagedAudioAndZoom();
    TestPlaybackFifoNoBackwardSeekAndDropTelemetry();
    TestMiddleClickSeekDuringPlaybackNoPingPong();
    TestKeyboardShortcutsPersistenceAndEditing();
    TestOverlappingClipsLookupAndAudioMix();
    TestMultiTrackAudioImportPlaybackAndLinking();
    TestGpuZeroCopyNvencExportAndHevc();
    TestMultiClipMoveAndLinkedSelection();
    TestTextClipCreationAndGpuComposite();
    TestPreferencesPersistence();

    if (g_failures == 0) {
        std::printf("ALL Kinetik tests passed.\n");
        return 0;
    }
    std::printf("%d Kinetik test(s) FAILED.\n", g_failures);
    return 1;
}

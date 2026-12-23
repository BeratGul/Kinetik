#pragma once

#include "core/keyframes.h"
#include "core/time.h"

#include <cstdint>
#include <string>
#include <vector>

namespace kinetik {

using EntityId = uint64_t;

// Encodes (assetId, audioStreamIndex) into one map key; stream 0 == assetId for backward compat.
inline constexpr uint64_t MakeAudioStreamKey(EntityId assetId, int32_t audioStreamIndex) noexcept {
    return (static_cast<uint64_t>(static_cast<uint32_t>(audioStreamIndex < 0 ? 0 : audioStreamIndex)) << 48)
         | (assetId & 0x0000FFFFFFFFFFFFULL);
}

enum class TrackType : uint8_t {
    Video = 0,
    Audio = 1,
};

enum class BlendMode : uint8_t {
    Normal = 0,
    Add = 1,
    Multiply = 2,
    Screen = 3,
    Overlay = 4,
};

enum class ClipOverlayMode : uint8_t {
    None = 0,
    Opacity = 1,
    Volume = 2,
    TimeRemapSpeed = 3,
};

struct WaveformPeak {
    float minL = 0.0f;
    float maxL = 0.0f;
    float minR = 0.0f;
    float maxR = 0.0f;
    float minVal = 0.0f;
    float maxVal = 0.0f;
};

struct MediaAsset {
    EntityId id = 0;
    EntityId binId = 0; // 0 = root
    std::string name;
    std::string path;
    bool hasVideo = false;
    bool hasAudio = false;
    bool isStill = false;
    int32_t width = 0;
    int32_t height = 0;
    Rational fps{ 30, 1 };
    int32_t sampleRate = 0;
    int32_t channels = 0;
    int32_t audioStreamCount = 0;
    TickTime duration = 0;
    uint32_t labelColor = 0xFFB8855Cu; // Iris Blue (ABGR)

    // Populated asynchronously by media engine (read-only after ready).
    std::vector<WaveformPeak> waveformPeaks;
    double waveformBucketsPerSec = 200.0;
};

struct Bin {
    EntityId id = 0;
    EntityId parentBinId = 0;
    std::string name;
    bool expanded = true;
};

struct TransformParams {
    KeyframedParam posX{ 0.5 };        // normalized sequence width (0.5 = center)
    KeyframedParam posY{ 0.5 };        // normalized sequence height (0.5 = center)
    KeyframedParam scaleX{ 100.0 };    // percent
    KeyframedParam scaleY{ 100.0 };    // percent
    bool uniformScale = true;
    KeyframedParam rotation{ 0.0 };    // degrees
    KeyframedParam anchorX{ 0.5 };     // normalized source width
    KeyframedParam anchorY{ 0.5 };     // normalized source height
    KeyframedParam opacity{ 100.0 };   // 0..100%
    KeyframedParam antiFlicker{ 0.0 };   // 0..1.00
    double shutterAngle = 0.0;         // 0..360 deg motion blur
    bool timeRemapEnabled = false;
    KeyframedParam speedPercent{ 100.0 };
};

struct ColorParams {
    bool enabled = false;
    KeyframedParam exposure{ 0.0 };       // -4..+4 EV
    KeyframedParam contrast{ 0.0 };       // -100..+100
    KeyframedParam saturation{ 100.0 };   // 0..200%
    KeyframedParam temperature{ 0.0 };    // -100..+100
    KeyframedParam tint{ 0.0 };           // -100..+100
    KeyframedParam highlights{ 0.0 };     // -100..+100
    KeyframedParam shadows{ 0.0 };        // -100..+100
};

struct BlurParams {
    bool enabled = false;
    KeyframedParam radius{ 0.0 }; // 0..60 px
};

struct CropParams {
    bool enabled = false;
    KeyframedParam left{ 0.0 };   // 0..100%
    KeyframedParam right{ 0.0 };  // 0..100%
    KeyframedParam top{ 0.0 };    // 0..100%
    KeyframedParam bottom{ 0.0 }; // 0..100%
};

struct TextParams {
    bool enabled = false;
    std::string text = "New Text";
    std::string fontFamily = "Segoe UI";
    float fontSize = 72.0f;
    bool bold = true;
    bool italic = false;
    int alignment = 1; // 0 = Left, 1 = Center, 2 = Right
    float color[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    bool strokeEnabled = false;
    float strokeWidth = 4.0f;
    float strokeColor[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    bool shadowEnabled = true;
    float shadowOffsetX = 3.0f;
    float shadowOffsetY = 3.0f;
    float shadowColor[4] = { 0.0f, 0.0f, 0.0f, 0.7f };
    bool bgEnabled = false;
    float bgPadding = 18.0f;
    float bgColor[4] = { 0.0f, 0.0f, 0.0f, 0.6f };
    float lineSpacing = 1.15f;
};

struct AudioParams {
    KeyframedParam volumeDb{ 0.0 };       // dB (-60..+12)
    double clipGainDb = 0.0;              // static Audio Gain (-48..+24 dB)
    KeyframedParam pan{ 0.0 };            // -1.0 left .. +1.0 right
    bool muted = false;
    bool timeRemapEnabled = false;
    bool maintainPitch = false;           // false = Varispeed, true = WSOLA
    KeyframedParam speedPercent{ 100.0 };
    bool lowpassEnabled = false;
    KeyframedParam lowpassCutoffHz{ 20000.0 }; // 40..20000 Hz
    bool highpassEnabled = false;
    KeyframedParam highpassCutoffHz{ 20.0 };   // 20..12000 Hz
    TickTime fadeInTicks = 0;                  // Constant Power / Linear fade-in
    TickTime fadeOutTicks = 0;                 // Constant Power / Linear fade-out
    bool constantPowerFade = true;
};

struct Clip {
    EntityId id = 0;
    EntityId assetId = 0;
    EntityId linkedClipId = 0;         // 0 = unlinked (kept for 2-clip backward compat)
    EntityId linkGroupId = 0;          // 0 = unlinked (shared ID across N-clip link groups: V1+A1+A2+A3...)
    int32_t audioStreamIndex = 0;      // ordinal audio stream index within asset (0, 1, 2, ...)
    std::string name;
    TickTime timelineStart = 0;
    TickTime duration = 0;
    TickTime sourceIn = 0;
    bool disabled = false;
    bool reverseSpeed = false;
    uint32_t color = 0xFFB8855Cu;
    BlendMode blendMode = BlendMode::Normal;
    ClipOverlayMode overlayMode = ClipOverlayMode::Opacity;
    TransformParams transform;
    ColorParams colorGrade;
    BlurParams blur;
    CropParams crop;
    TextParams text;
    AudioParams audio;

    constexpr TickTime TimelineEnd() const noexcept { return timelineStart + duration; }

    // Linear clip time L(t_seq) -> used for ALL effect keyframes (never lags under Time Remapping!).
    constexpr TickTime SeqToLinearClipTime(TickTime seqTick) const noexcept {
        return seqTick - timelineStart;
    }

    // Active speed curve helpers (Audio or Video Time Remapping).
    bool IsTimeRemapActive() const noexcept {
        return audio.timeRemapEnabled || transform.timeRemapEnabled;
    }
    const KeyframedParam& ActiveSpeedParam() const noexcept {
        return audio.timeRemapEnabled ? audio.speedPercent : transform.speedPercent;
    }

    // Maps sequence tick -> source media tick M(t_seq), honoring Time Remapping & reverseSpeed.
    TickTime SeqToSourceMediaTime(TickTime seqTick) const;
    double InstantSpeedRate(TickTime seqTick) const;
    bool HasActiveEffects() const noexcept;
    bool IsLinked() const noexcept { return linkGroupId != 0 || linkedClipId != 0; }
    bool IsTextClip() const noexcept { return text.enabled; }
};

struct Track {
    EntityId id = 0;
    TrackType type = TrackType::Video;
    std::string name;        // short badge ("V1", "A1")
    std::string displayName; // subtitle ("Audio 1", "Microphone", etc.)
    bool muted = false;
    bool solo = false;
    bool locked = false;
    bool visible = true;
    bool sourcePatch = false;
    bool targeted = true;
    bool syncLock = true;
    float heightPx = 52.0f;
    std::vector<Clip> clips; // invariant: sorted ascending by timelineStart
    bool hasOverlappingClips = false;

    void SortClips();
    // O(log N) lookup returning index of clip covering tick, or -1.
    int FindClipAt(TickTime tick) const;
    int FindClipById(EntityId clipId) const;
    // O(log N) half-open index range [beginIdx, endIdx) of clips overlapping [startTick, endTick).
    std::pair<size_t, size_t> FindVisibleRange(TickTime startTick, TickTime endTick) const;
};

struct TimelineMarker {
    EntityId id = 0;
    TickTime tick = 0;
    std::string name;
    uint32_t color = 0xFF6CD64Eu; // green marker (ABGR)
};

struct Sequence {
    std::string name = "Sequence 01";
    int32_t width = 1920;
    int32_t height = 1080;
    Rational fps{ 30, 1 };
    int32_t sampleRate = 48000;
    TickTime inPoint = -1;  // -1 = unset
    TickTime outPoint = -1; // -1 = unset
    std::vector<TimelineMarker> markers;
    std::vector<Track> videoTracks;
    std::vector<Track> audioTracks;

    TickTime Duration() const;
    Clip* FindClipById(EntityId clipId, Track** outTrack = nullptr, int* outIdx = nullptr);
    const Clip* FindClipById(EntityId clipId, const Track** outTrack = nullptr, int* outIdx = nullptr) const;
    std::vector<EntityId> GetLinkedGroup(EntityId clipId) const;
    std::vector<TickTime> CollectSnapPoints(TickTime excludeStart = -1, TickTime excludeEnd = -1) const;
    void SortAllTracks();
};

struct Project {
    std::string name = "Untitled";
    std::string filePath;
    EntityId nextId = 1;
    std::vector<Bin> bins;
    std::vector<MediaAsset> assets;
    Sequence sequence;

    Project();
    EntityId AllocId() noexcept { return nextId++; }
    MediaAsset* FindAsset(EntityId id);
    const MediaAsset* FindAsset(EntityId id) const;
};

struct ProjectListEntry {
    bool isBin = false;
    EntityId id = 0;
    std::string name;
    TickTime duration = 0;
};

// Always pins bins above non-bin items regardless of ascending/descending sort direction.
void SortProjectItemsBinsOnTop(std::vector<ProjectListEntry>& entries, bool ascending, bool sortByDuration = false);

} // namespace kinetik

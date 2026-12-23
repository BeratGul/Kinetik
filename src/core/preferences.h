#pragma once

#include <json.hpp>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

namespace kinetik {

struct Preferences {
    // General
    float defaultStillDurationSec = 5.0f;
    int defaultTransitionFrames = 24;
    bool showTooltips = true;

    // Appearance
    int accentPreset = 0; // 0 = Blue, 1 = Cyan, 2 = Violet
    float clipCornerRadius = 1.0f;
    float scrollbarSize = 13.0f;

    // Audio
    bool audioScrubbing = true;
    int defaultAudioFadeFrames = 12;
    float masterVolumeDb = 0.0f;

    // Playback
    int defaultPlaybackDownsample = 1; // 1 = Full, 2 = 1/2, 4 = 1/4
    bool loopPlayback = false;
    bool highQualityPlayback = true;
    bool showDroppedFrameIndicator = true;

    // Timeline
    float defaultVideoTrackH = 40.0f;
    float defaultAudioTrackH = 40.0f;
    bool snapEnabled = true;
    bool linkedSelection = true;
    bool showVideoThumbnails = true;
    bool showAudioWaveforms = true;
    bool showFxBadges = true;

    // Auto Save
    bool autoSaveEnabled = true;
    int autoSaveIntervalMin = 5;
    int maxAutoSaveVersions = 10;

    // Memory
    int decoderCacheFrames = 192;
};

inline bool SavePreferencesToFile(const std::string& path, const Preferences& p) {
    try {
        std::filesystem::path fp(path);
        if (fp.has_parent_path()) std::filesystem::create_directories(fp.parent_path());
        nlohmann::json j{
            { "version", 1 },
            { "defaultStillDurationSec", p.defaultStillDurationSec },
            { "defaultTransitionFrames", p.defaultTransitionFrames },
            { "showTooltips", p.showTooltips },
            { "accentPreset", p.accentPreset },
            { "clipCornerRadius", p.clipCornerRadius },
            { "scrollbarSize", p.scrollbarSize },
            { "audioScrubbing", p.audioScrubbing },
            { "defaultAudioFadeFrames", p.defaultAudioFadeFrames },
            { "masterVolumeDb", p.masterVolumeDb },
            { "defaultPlaybackDownsample", p.defaultPlaybackDownsample },
            { "loopPlayback", p.loopPlayback },
            { "highQualityPlayback", p.highQualityPlayback },
            { "showDroppedFrameIndicator", p.showDroppedFrameIndicator },
            { "defaultVideoTrackH", p.defaultVideoTrackH },
            { "defaultAudioTrackH", p.defaultAudioTrackH },
            { "snapEnabled", p.snapEnabled },
            { "linkedSelection", p.linkedSelection },
            { "showVideoThumbnails", p.showVideoThumbnails },
            { "showAudioWaveforms", p.showAudioWaveforms },
            { "showFxBadges", p.showFxBadges },
            { "autoSaveEnabled", p.autoSaveEnabled },
            { "autoSaveIntervalMin", p.autoSaveIntervalMin },
            { "maxAutoSaveVersions", p.maxAutoSaveVersions },
            { "decoderCacheFrames", p.decoderCacheFrames },
        };
        std::ofstream ofs(path, std::ios::trunc);
        if (!ofs) return false;
        ofs << j.dump(2);
        return ofs.good();
    } catch (...) {
        return false;
    }
}

inline bool LoadPreferencesFromFile(const std::string& path, Preferences& p) {
    try {
        std::ifstream ifs(path);
        if (!ifs) return false;
        nlohmann::json j;
        ifs >> j;
        if (!j.is_object()) return false;
        p.defaultStillDurationSec   = std::clamp(j.value("defaultStillDurationSec", p.defaultStillDurationSec), 0.5f, 120.0f);
        p.defaultTransitionFrames   = std::clamp(j.value("defaultTransitionFrames", p.defaultTransitionFrames), 1, 300);
        p.showTooltips              = j.value("showTooltips", p.showTooltips);
        p.accentPreset              = std::clamp(j.value("accentPreset", p.accentPreset), 0, 2);
        p.clipCornerRadius          = std::clamp(j.value("clipCornerRadius", p.clipCornerRadius), 0.0f, 10.0f);
        p.scrollbarSize             = std::clamp(j.value("scrollbarSize", p.scrollbarSize), 8.0f, 20.0f);
        p.audioScrubbing            = j.value("audioScrubbing", p.audioScrubbing);
        p.defaultAudioFadeFrames    = std::clamp(j.value("defaultAudioFadeFrames", p.defaultAudioFadeFrames), 1, 240);
        p.masterVolumeDb            = std::clamp(j.value("masterVolumeDb", p.masterVolumeDb), -60.0f, 12.0f);
        const int ds                = j.value("defaultPlaybackDownsample", p.defaultPlaybackDownsample);
        p.defaultPlaybackDownsample = (ds == 2 || ds == 4) ? ds : 1;
        p.loopPlayback              = j.value("loopPlayback", p.loopPlayback);
        p.highQualityPlayback       = j.value("highQualityPlayback", p.highQualityPlayback);
        p.showDroppedFrameIndicator = j.value("showDroppedFrameIndicator", p.showDroppedFrameIndicator);
        p.defaultVideoTrackH        = std::clamp(j.value("defaultVideoTrackH", p.defaultVideoTrackH), 24.0f, 140.0f);
        p.defaultAudioTrackH        = std::clamp(j.value("defaultAudioTrackH", p.defaultAudioTrackH), 28.0f, 160.0f);
        p.snapEnabled               = j.value("snapEnabled", p.snapEnabled);
        p.linkedSelection           = j.value("linkedSelection", p.linkedSelection);
        p.showVideoThumbnails       = j.value("showVideoThumbnails", p.showVideoThumbnails);
        p.showAudioWaveforms        = j.value("showAudioWaveforms", p.showAudioWaveforms);
        p.showFxBadges              = j.value("showFxBadges", p.showFxBadges);
        p.autoSaveEnabled           = j.value("autoSaveEnabled", p.autoSaveEnabled);
        p.autoSaveIntervalMin       = std::clamp(j.value("autoSaveIntervalMin", p.autoSaveIntervalMin), 1, 60);
        p.maxAutoSaveVersions       = std::clamp(j.value("maxAutoSaveVersions", p.maxAutoSaveVersions), 1, 50);
        p.decoderCacheFrames        = std::clamp(j.value("decoderCacheFrames", p.decoderCacheFrames), 32, 512);
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace kinetik

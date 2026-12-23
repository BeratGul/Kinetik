#include "core/model.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace kinetik {

namespace {

int CompareCaseInsensitive(const std::string& a, const std::string& b) {
    const size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        const unsigned char ca = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(a[i])));
        const unsigned char cb = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(b[i])));
        if (ca < cb) return -1;
        if (ca > cb) return 1;
    }
    if (a.size() < b.size()) return -1;
    if (a.size() > b.size()) return 1;
    return 0;
}

} // namespace

TickTime Clip::SeqToSourceMediaTime(TickTime seqTick) const {
    const TickTime local = std::clamp<TickTime>(SeqToLinearClipTime(seqTick), 0, duration);
    if (!IsTimeRemapActive()) {
        const TickTime offset = reverseSpeed ? (duration - local) : local;
        return std::max<TickTime>(0, sourceIn + offset);
    }
    const KeyframedParam& sp = ActiveSpeedParam();
    const TickTime mapped = sp.IntegrateSpeedPercent(0, local);
    if (reverseSpeed) {
        const TickTime totalSpan = sp.IntegrateSpeedPercent(0, duration);
        return std::max<TickTime>(0, sourceIn + (totalSpan - mapped));
    }
    return std::max<TickTime>(0, sourceIn + mapped);
}

double Clip::InstantSpeedRate(TickTime seqTick) const {
    const double sign = reverseSpeed ? -1.0 : 1.0;
    if (!IsTimeRemapActive()) return sign;
    return sign * ActiveSpeedParam().Evaluate(SeqToLinearClipTime(seqTick)) * 0.01;
}

bool Clip::HasActiveEffects() const noexcept {
    if (text.enabled) return true;
    if (colorGrade.enabled || blur.enabled || crop.enabled) return true;
    if (audio.lowpassEnabled || audio.highpassEnabled) return true;
    if (audio.timeRemapEnabled || transform.timeRemapEnabled || reverseSpeed) return true;
    if (blendMode != BlendMode::Normal) return true;
    if (transform.posX.animated || transform.posY.animated || transform.scaleX.animated ||
        transform.scaleY.animated || transform.rotation.animated || transform.opacity.animated ||
        audio.volumeDb.animated || audio.pan.animated) {
        return true;
    }
    if (std::fabs(transform.posX.defaultValue - 0.5) > 1e-4 ||
        std::fabs(transform.posY.defaultValue - 0.5) > 1e-4 ||
        std::fabs(transform.scaleX.defaultValue - 100.0) > 1e-3 ||
        std::fabs(transform.scaleY.defaultValue - 100.0) > 1e-3 ||
        std::fabs(transform.rotation.defaultValue) > 1e-3 ||
        std::fabs(transform.opacity.defaultValue - 100.0) > 1e-3 ||
        std::fabs(transform.shutterAngle) > 1e-3 ||
        std::fabs(audio.volumeDb.defaultValue) > 1e-3 ||
        std::fabs(audio.clipGainDb) > 1e-3 ||
        std::fabs(audio.pan.defaultValue) > 1e-3) {
        return true;
    }
    return false;
}

void Track::SortClips() {
    std::sort(clips.begin(), clips.end(), [](const Clip& a, const Clip& b) {
        if (a.timelineStart != b.timelineStart) return a.timelineStart < b.timelineStart;
        return a.id < b.id;
    });
    hasOverlappingClips = false;
    TickTime maxEnd = 0;
    for (size_t i = 0; i < clips.size(); ++i) {
        if (i > 0 && clips[i].timelineStart < maxEnd) hasOverlappingClips = true;
        maxEnd = std::max(maxEnd, clips[i].TimelineEnd());
    }
}

int Track::FindClipAt(TickTime tick) const {
    if (clips.empty()) return -1;
    auto it = std::upper_bound(clips.begin(), clips.end(), tick, [](TickTime t, const Clip& c) {
        return t < c.timelineStart;
    });
    if (it == clips.begin()) return -1;
    const int lastIdx = static_cast<int>(it - clips.begin()) - 1;
    if (tick >= clips[lastIdx].timelineStart && tick < clips[lastIdx].TimelineEnd()) {
        return lastIdx;
    }
    if (!hasOverlappingClips) return -1;
    for (int i = lastIdx - 1; i >= 0; --i) {
        if (tick >= clips[i].timelineStart && tick < clips[i].TimelineEnd()) {
            return i;
        }
    }
    return -1;
}

int Track::FindClipById(EntityId clipId) const {
    for (size_t i = 0; i < clips.size(); ++i) {
        if (clips[i].id == clipId) return static_cast<int>(i);
    }
    return -1;
}

std::pair<size_t, size_t> Track::FindVisibleRange(TickTime startTick, TickTime endTick) const {
    if (clips.empty() || endTick <= startTick) return { 0, 0 };
    auto endIt = std::lower_bound(clips.begin(), clips.end(), endTick, [](const Clip& c, TickTime t) {
        return c.timelineStart < t;
    });
    auto startIt = std::lower_bound(clips.begin(), endIt, startTick, [](const Clip& c, TickTime t) {
        return c.timelineStart < t;
    });
    size_t startIdx = static_cast<size_t>(startIt - clips.begin());
    const size_t endIdx = static_cast<size_t>(endIt - clips.begin());
    size_t scan = startIdx;
    while (scan > 0) {
        --scan;
        if (clips[scan].TimelineEnd() > startTick) {
            startIdx = scan;
        } else if (!hasOverlappingClips) {
            break;
        }
    }
    return { startIdx, endIdx };
}

TickTime Sequence::Duration() const {
    TickTime mx = 0;
    for (const auto& tr : videoTracks) {
        for (const auto& c : tr.clips) mx = std::max(mx, c.TimelineEnd());
    }
    for (const auto& tr : audioTracks) {
        for (const auto& c : tr.clips) mx = std::max(mx, c.TimelineEnd());
    }
    return mx;
}

Clip* Sequence::FindClipById(EntityId clipId, Track** outTrack, int* outIdx) {
    for (auto& tr : videoTracks) {
        const int idx = tr.FindClipById(clipId);
        if (idx >= 0) {
            if (outTrack) *outTrack = &tr;
            if (outIdx) *outIdx = idx;
            return &tr.clips[idx];
        }
    }
    for (auto& tr : audioTracks) {
        const int idx = tr.FindClipById(clipId);
        if (idx >= 0) {
            if (outTrack) *outTrack = &tr;
            if (outIdx) *outIdx = idx;
            return &tr.clips[idx];
        }
    }
    return nullptr;
}

const Clip* Sequence::FindClipById(EntityId clipId, const Track** outTrack, int* outIdx) const {
    for (const auto& tr : videoTracks) {
        const int idx = tr.FindClipById(clipId);
        if (idx >= 0) {
            if (outTrack) *outTrack = &tr;
            if (outIdx) *outIdx = idx;
            return &tr.clips[idx];
        }
    }
    for (const auto& tr : audioTracks) {
        const int idx = tr.FindClipById(clipId);
        if (idx >= 0) {
            if (outTrack) *outTrack = &tr;
            if (outIdx) *outIdx = idx;
            return &tr.clips[idx];
        }
    }
    return nullptr;
}

std::vector<EntityId> Sequence::GetLinkedGroup(EntityId clipId) const {
    const Clip* c = FindClipById(clipId);
    if (!c) return {};
    std::vector<EntityId> out;
    if (c->linkGroupId != 0) {
        const EntityId gid = c->linkGroupId;
        auto collect = [&](const std::vector<Track>& tracks) {
            for (const auto& tr : tracks) {
                for (const auto& cl : tr.clips) {
                    if (cl.linkGroupId == gid) out.push_back(cl.id);
                }
            }
        };
        collect(videoTracks);
        collect(audioTracks);
        if (std::find(out.begin(), out.end(), clipId) == out.end()) out.push_back(clipId);
        return out;
    }
    out.push_back(clipId);
    if (c->linkedClipId != 0 && FindClipById(c->linkedClipId) != nullptr) {
        out.push_back(c->linkedClipId);
    }
    return out;
}

std::vector<TickTime> Sequence::CollectSnapPoints(TickTime excludeStart, TickTime excludeEnd) const {
    std::vector<TickTime> pts;
    pts.push_back(0);
    if (inPoint >= 0) pts.push_back(inPoint);
    if (outPoint >= 0) pts.push_back(outPoint);
    for (const auto& m : markers) pts.push_back(m.tick);
    auto collect = [&](const std::vector<Track>& tracks) {
        for (const auto& tr : tracks) {
            for (const auto& c : tr.clips) {
                if (excludeStart >= 0 && c.timelineStart >= excludeStart && c.TimelineEnd() <= excludeEnd) {
                    continue;
                }
                pts.push_back(c.timelineStart);
                pts.push_back(c.TimelineEnd());
            }
        }
    };
    collect(videoTracks);
    collect(audioTracks);
    std::sort(pts.begin(), pts.end());
    pts.erase(std::unique(pts.begin(), pts.end()), pts.end());
    return pts;
}

void Sequence::SortAllTracks() {
    for (auto& tr : videoTracks) tr.SortClips();
    for (auto& tr : audioTracks) tr.SortClips();
}

Project::Project() {
    auto makeTrack = [&](TrackType type, const char* name, const char* label, float h, bool primary) {
        Track t;
        t.id = AllocId();
        t.type = type;
        t.name = name;
        t.displayName = label;
        t.sourcePatch = primary;
        t.targeted = primary;
        t.heightPx = h;
        return t;
    };
    sequence.name = "Sequence 01";
    sequence.videoTracks = {
        makeTrack(TrackType::Video, "V1", "Video 1", 40.0f, true),
        makeTrack(TrackType::Video, "V2", "Video 2", 40.0f, false),
        makeTrack(TrackType::Video, "V3", "Video 3", 40.0f, false),
    };
    sequence.audioTracks = {
        makeTrack(TrackType::Audio, "A1", "Audio 1", 40.0f, true),
        makeTrack(TrackType::Audio, "A2", "Audio 2", 40.0f, false),
        makeTrack(TrackType::Audio, "A3", "Audio 3", 40.0f, false),
        makeTrack(TrackType::Audio, "A4", "Audio 4", 40.0f, false),
    };
    for (auto& at : sequence.audioTracks) at.targeted = true;
}

MediaAsset* Project::FindAsset(EntityId id) {
    for (auto& a : assets) {
        if (a.id == id) return &a;
    }
    return nullptr;
}

const MediaAsset* Project::FindAsset(EntityId id) const {
    for (const auto& a : assets) {
        if (a.id == id) return &a;
    }
    return nullptr;
}

void SortProjectItemsBinsOnTop(std::vector<ProjectListEntry>& entries, bool ascending, bool sortByDuration) {
    std::sort(entries.begin(), entries.end(), [&](const ProjectListEntry& a, const ProjectListEntry& b) {
        if (a.isBin != b.isBin) {
            return a.isBin; // bins always pinned above clips/sequences
        }
        if (sortByDuration && !a.isBin && a.duration != b.duration) {
            return ascending ? (a.duration < b.duration) : (a.duration > b.duration);
        }
        const int cmp = CompareCaseInsensitive(a.name, b.name);
        if (cmp != 0) return ascending ? (cmp < 0) : (cmp > 0);
        return a.id < b.id;
    });
}

} // namespace kinetik

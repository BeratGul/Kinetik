#include "core/commands.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace kinetik {

namespace {

std::unordered_set<EntityId> ExpandWithLinked(const Sequence& seq, const std::vector<EntityId>& ids, bool includeLinked) {
    std::unordered_set<EntityId> out(ids.begin(), ids.end());
    if (!includeLinked) return out;
    for (EntityId id : ids) {
        for (EntityId gid : seq.GetLinkedGroup(id)) {
            out.insert(gid);
        }
    }
    return out;
}

template <typename Fn>
void ForEachKeyframeParam(Clip& c, Fn&& fn) {
    fn(c.transform.posX);
    fn(c.transform.posY);
    fn(c.transform.scaleX);
    fn(c.transform.scaleY);
    fn(c.transform.rotation);
    fn(c.transform.anchorX);
    fn(c.transform.anchorY);
    fn(c.transform.opacity);
    fn(c.transform.speedPercent);
    fn(c.colorGrade.exposure);
    fn(c.colorGrade.contrast);
    fn(c.colorGrade.saturation);
    fn(c.colorGrade.temperature);
    fn(c.colorGrade.tint);
    fn(c.colorGrade.highlights);
    fn(c.colorGrade.shadows);
    fn(c.blur.radius);
    fn(c.crop.left);
    fn(c.crop.right);
    fn(c.crop.top);
    fn(c.crop.bottom);
    fn(c.audio.volumeDb);
    fn(c.audio.pan);
    fn(c.audio.speedPercent);
    fn(c.audio.lowpassCutoffHz);
    fn(c.audio.highpassCutoffHz);
}

void TrimClipKeyframesLeft(Clip& c, TickTime deltaLocal) {
    if (deltaLocal <= 0) return;
    ForEachKeyframeParam(c, [&](KeyframedParam& p) {
        if (!p.animated || p.keys.empty()) return;
        p = p.SliceFrom(deltaLocal);
    });
}

void TrimClipKeyframesRight(Clip& c, TickTime maxLocal) {
    if (maxLocal < 0) return;
    ForEachKeyframeParam(c, [&](KeyframedParam& p) {
        p.TrimAfter(maxLocal);
    });
}

void SplitClipPair(Project& project, Clip& left, TickTime localCut, Clip* outRight) {
    Clip right = left;
    right.id = project.AllocId();
    right.linkedClipId = 0;
    right.linkGroupId = 0;
    const TickTime rightDur = left.duration - localCut;
    right.timelineStart = left.timelineStart + localCut;
    right.duration = rightDur;
    if (left.IsTimeRemapActive()) {
        right.sourceIn = left.sourceIn + left.ActiveSpeedParam().IntegrateSpeedPercent(0, localCut);
    } else {
        right.sourceIn = left.sourceIn + localCut;
    }
    TrimClipKeyframesLeft(right, localCut);

    left.duration = localCut;
    TrimClipKeyframesRight(left, localCut);
    *outRight = std::move(right);
}

void ShiftAllTracksAfter(Sequence& seq, TickTime pivot, TickTime delta) {
    if (delta == 0) return;
    auto shiftVec = [&](std::vector<Track>& tracks) {
        for (auto& tr : tracks) {
            if (tr.locked) continue;
            for (auto& c : tr.clips) {
                if (c.timelineStart >= pivot - 1000) {
                    c.timelineStart = std::max<TickTime>(0, c.timelineStart + delta);
                }
            }
            tr.SortClips();
        }
    };
    shiftVec(seq.videoTracks);
    shiftVec(seq.audioTracks);
}

int FindTrackIndex(const std::vector<Track>& tracks, EntityId trackId) {
    for (size_t i = 0; i < tracks.size(); ++i) {
        if (tracks[i].id == trackId) return static_cast<int>(i);
    }
    return -1;
}

int DefaultPatchedTrack(const std::vector<Track>& tracks) {
    for (size_t i = 0; i < tracks.size(); ++i) {
        if (tracks[i].sourcePatch) return static_cast<int>(i);
    }
    return 0;
}

} // namespace

void CommandHistory::PushSnapshot(const Project& before) {
    undoStack.push_back(before);
    if (undoStack.size() > maxDepth) {
        undoStack.erase(undoStack.begin());
    }
    redoStack.clear();
}

bool CommandHistory::Undo(Project& project) {
    if (undoStack.empty()) return false;
    redoStack.push_back(project);
    project = std::move(undoStack.back());
    undoStack.pop_back();
    return true;
}

bool CommandHistory::Redo(Project& project) {
    if (redoStack.empty()) return false;
    undoStack.push_back(project);
    project = std::move(redoStack.back());
    redoStack.pop_back();
    return true;
}

void CommandHistory::Clear() {
    undoStack.clear();
    redoStack.clear();
}

std::pair<TickTime, bool> FindMagneticSnap(
    TickTime candidateTick,
    const std::vector<TickTime>& snapPoints,
    TickTime toleranceTicks)
{
    if (toleranceTicks <= 0 || snapPoints.empty()) return { candidateTick, false };
    TickTime best = candidateTick;
    TickTime bestDist = toleranceTicks + 1;
    for (TickTime pt : snapPoints) {
        const TickTime d = std::llabs(pt - candidateTick);
        if (d < bestDist) {
            bestDist = d;
            best = pt;
        }
    }
    if (bestDist <= toleranceTicks) {
        return { best, true };
    }
    return { candidateTick, false };
}

EntityId AppendAssetToTimeline(
    Project& project,
    EntityId assetId,
    TickTime atTick,
    int preferredVideoTrack,
    int preferredAudioTrack,
    TickTime sourceIn,
    TickTime subclipDuration)
{
    const MediaAsset* asset = project.FindAsset(assetId);
    if (!asset || (!asset->hasVideo && !asset->hasAudio)) return 0;

    TickTime srcIn = std::max<TickTime>(0, sourceIn);
    TickTime dur = (subclipDuration > 0) ? subclipDuration : (asset->duration - srcIn);
    if (dur <= 0) dur = 5 * kTicksPerSecond;
    if (atTick < 0) atTick = 0;

    EntityId vClipId = 0;
    std::vector<EntityId> audioClipIds;

    if (asset->hasVideo && !project.sequence.videoTracks.empty()) {
        const int defVt = (preferredVideoTrack >= 0) ? preferredVideoTrack : DefaultPatchedTrack(project.sequence.videoTracks);
        const int vt = std::clamp(defVt, 0, static_cast<int>(project.sequence.videoTracks.size()) - 1);
        Clip vc;
        vc.id = project.AllocId();
        vc.assetId = asset->id;
        vc.name = asset->name;
        vc.timelineStart = atTick;
        vc.duration = dur;
        vc.sourceIn = srcIn;
        vc.color = 0xFF855214u; // Cerulean Blue (ABGR)
        vc.overlayMode = ClipOverlayMode::Opacity;
        vClipId = vc.id;
        project.sequence.videoTracks[vt].clips.push_back(std::move(vc));
    }

    if (asset->hasAudio && !project.sequence.audioTracks.empty()) {
        const int32_t nAudio = std::max<int32_t>(1, asset->audioStreamCount);
        const int baseAt = (preferredAudioTrack >= 0) ? preferredAudioTrack : DefaultPatchedTrack(project.sequence.audioTracks);
        const int safeBaseAt = std::max(0, baseAt);
        while (static_cast<int>(project.sequence.audioTracks.size()) < safeBaseAt + nAudio) {
            AddTrack(project, TrackType::Audio);
        }
        for (int32_t s = 0; s < nAudio; ++s) {
            Clip ac;
            ac.id = project.AllocId();
            ac.assetId = asset->id;
            ac.audioStreamIndex = s;
            ac.name = asset->name;
            ac.timelineStart = atTick;
            ac.duration = dur;
            ac.sourceIn = srcIn;
            // Linked V+A shares Cerulean Blue; audio-only uses Forest Green.
            ac.color = asset->hasVideo ? 0xFF754812u : 0xFF346126u;
            ac.overlayMode = ClipOverlayMode::Volume;
            audioClipIds.push_back(ac.id);
            project.sequence.audioTracks[safeBaseAt + s].clips.push_back(std::move(ac));
        }
    }

    if ((vClipId != 0 ? 1u : 0u) + audioClipIds.size() >= 2u) {
        const EntityId groupId = project.AllocId();
        if (vClipId != 0) {
            if (Clip* vc = project.sequence.FindClipById(vClipId)) {
                vc->linkGroupId = groupId;
                vc->linkedClipId = audioClipIds.empty() ? 0 : audioClipIds[0];
            }
        }
        for (size_t i = 0; i < audioClipIds.size(); ++i) {
            if (Clip* ac = project.sequence.FindClipById(audioClipIds[i])) {
                ac->linkGroupId = groupId;
                ac->linkedClipId = vClipId ? vClipId : (audioClipIds.size() > 1 ? audioClipIds[i == 0 ? 1 : 0] : 0);
            }
        }
    }
    project.sequence.SortAllTracks();
    return vClipId ? vClipId : (audioClipIds.empty() ? 0 : audioClipIds[0]);
}

bool DeleteClips(Project& project, const std::vector<EntityId>& clipIds, bool includeLinked) {
    if (clipIds.empty()) return false;
    const auto toRemove = ExpandWithLinked(project.sequence, clipIds, includeLinked);
    bool removed = false;
    auto eraseFrom = [&](std::vector<Track>& tracks) {
        for (auto& tr : tracks) {
            if (tr.locked) continue;
            auto it = std::remove_if(tr.clips.begin(), tr.clips.end(), [&](const Clip& c) {
                return toRemove.count(c.id) > 0;
            });
            if (it != tr.clips.end()) {
                tr.clips.erase(it, tr.clips.end());
                removed = true;
            }
        }
    };
    eraseFrom(project.sequence.videoTracks);
    eraseFrom(project.sequence.audioTracks);
    if (removed) project.sequence.SortAllTracks();
    return removed;
}

bool RippleDeleteClips(Project& project, const std::vector<EntityId>& clipIds, bool includeLinked) {
    if (clipIds.empty()) return false;
    const auto toRemove = ExpandWithLinked(project.sequence, clipIds, includeLinked);

    std::vector<std::pair<TickTime, TickTime>> intervals;
    auto collect = [&](const std::vector<Track>& tracks) {
        for (const auto& tr : tracks) {
            if (tr.locked) continue;
            for (const auto& c : tr.clips) {
                if (toRemove.count(c.id) > 0) {
                    intervals.emplace_back(c.timelineStart, c.TimelineEnd());
                }
            }
        }
    };
    collect(project.sequence.videoTracks);
    collect(project.sequence.audioTracks);
    if (intervals.empty()) return false;

    std::sort(intervals.begin(), intervals.end());
    std::vector<std::pair<TickTime, TickTime>> merged;
    for (const auto& iv : intervals) {
        if (merged.empty() || iv.first > merged.back().second) {
            merged.push_back(iv);
        } else {
            merged.back().second = std::max(merged.back().second, iv.second);
        }
    }

    DeleteClips(project, clipIds, includeLinked);

    for (auto it = merged.rbegin(); it != merged.rend(); ++it) {
        const TickTime gapLen = it->second - it->first;
        if (gapLen > 0) {
            ShiftAllTracksAfter(project.sequence, it->second, -gapLen);
        }
    }
    return true;
}

bool MoveClip(Project& project, EntityId clipId, TickTime newStart, bool moveLinked) {
    Clip* c = project.sequence.FindClipById(clipId);
    if (!c) return false;
    newStart = std::max<TickTime>(0, newStart);
    const TickTime delta = newStart - c->timelineStart;
    if (delta == 0) return false;
    const auto partners = moveLinked ? project.sequence.GetLinkedGroup(clipId) : std::vector<EntityId>{};
    c->timelineStart = newStart;
    if (moveLinked) {
        for (EntityId pid : partners) {
            if (pid == clipId) continue;
            if (Clip* lc = project.sequence.FindClipById(pid)) {
                lc->timelineStart = std::max<TickTime>(0, lc->timelineStart + delta);
            }
        }
    }
    project.sequence.SortAllTracks();
    return true;
}

bool MoveClipToTrack(Project& project, EntityId clipId, TickTime newStart, int targetTrackIdx, bool moveLinked) {
    Track* srcTrack = nullptr;
    int srcIdx = -1;
    Clip* c = project.sequence.FindClipById(clipId, &srcTrack, &srcIdx);
    if (!c || !srcTrack || srcTrack->locked) return false;

    auto& tracks = (srcTrack->type == TrackType::Video)
                       ? project.sequence.videoTracks
                       : project.sequence.audioTracks;
    const int srcTrackIdx = FindTrackIndex(tracks, srcTrack->id);
    if (srcTrackIdx < 0 || tracks.empty()) return false;
    const int dstTrackIdx = std::clamp(targetTrackIdx, 0, static_cast<int>(tracks.size()) - 1);
    if (tracks[dstTrackIdx].locked) return false;

    newStart = std::max<TickTime>(0, newStart);
    const TickTime deltaTicks = newStart - c->timelineStart;
    const int deltaTrack = dstTrackIdx - srcTrackIdx;
    if (deltaTicks == 0 && deltaTrack == 0) return false;

    const std::vector<EntityId> partners = moveLinked ? project.sequence.GetLinkedGroup(clipId) : std::vector<EntityId>{};
    Clip moved = std::move(srcTrack->clips[srcIdx]);
    srcTrack->clips.erase(srcTrack->clips.begin() + srcIdx);
    moved.timelineStart = newStart;
    tracks[dstTrackIdx].clips.push_back(std::move(moved));

    if (moveLinked && !partners.empty()) {
        struct PartnerMove {
            EntityId id = 0;
            TrackType type = TrackType::Audio;
            int srcTrackIdx = -1;
        };
        std::vector<PartnerMove> vMoves, aMoves;
        for (EntityId pid : partners) {
            if (pid == clipId) continue;
            Track* pTrack = nullptr;
            int pIdx = -1;
            if (Clip* pc = project.sequence.FindClipById(pid, &pTrack, &pIdx); pc && pTrack && !pTrack->locked) {
                auto& pTracks = (pTrack->type == TrackType::Video)
                                    ? project.sequence.videoTracks
                                    : project.sequence.audioTracks;
                const int pSrcIdx = FindTrackIndex(pTracks, pTrack->id);
                if (pSrcIdx >= 0) {
                    if (pTrack->type == TrackType::Video) vMoves.push_back({ pid, pTrack->type, pSrcIdx });
                    else aMoves.push_back({ pid, pTrack->type, pSrcIdx });
                }
            }
        }
        auto applyGroupMoves = [&](std::vector<Track>& gTracks, const std::vector<PartnerMove>& moves) {
            if (moves.empty() || gTracks.empty()) return;
            int minIdx = moves[0].srcTrackIdx;
            int maxIdx = moves[0].srcTrackIdx;
            for (const auto& m : moves) {
                minIdx = std::min(minIdx, m.srcTrackIdx);
                maxIdx = std::max(maxIdx, m.srcTrackIdx);
            }
            const int effDelta = std::clamp(deltaTrack, -minIdx, static_cast<int>(gTracks.size()) - 1 - maxIdx);
            for (const auto& m : moves) {
                Track* pTrack = nullptr;
                int pIdx = -1;
                if (Clip* pc = project.sequence.FindClipById(m.id, &pTrack, &pIdx); pc && pTrack && !pTrack->locked) {
                    const int dstIdx = std::clamp(m.srcTrackIdx + effDelta, 0, static_cast<int>(gTracks.size()) - 1);
                    Clip pMoved = std::move(pTrack->clips[pIdx]);
                    pTrack->clips.erase(pTrack->clips.begin() + pIdx);
                    pMoved.timelineStart = std::max<TickTime>(0, pMoved.timelineStart + deltaTicks);
                    if (!gTracks[dstIdx].locked) gTracks[dstIdx].clips.push_back(std::move(pMoved));
                    else gTracks[m.srcTrackIdx].clips.push_back(std::move(pMoved));
                }
            }
        };
        applyGroupMoves(project.sequence.videoTracks, vMoves);
        applyGroupMoves(project.sequence.audioTracks, aMoves);
    }

    project.sequence.SortAllTracks();
    return true;
}

bool MoveClips(
    Project& project,
    const std::vector<EntityId>& clipIds,
    TickTime deltaTicks,
    int videoTrackDelta,
    int audioTrackDelta,
    bool includeLinked)
{
    if (clipIds.empty() || (deltaTicks == 0 && videoTrackDelta == 0 && audioTrackDelta == 0)) return false;
    const auto toMove = ExpandWithLinked(project.sequence, clipIds, includeLinked);
    if (toMove.empty()) return false;

    struct PendingMove {
        TrackType type = TrackType::Video;
        int srcTrackIdx = 0;
        int dstTrackIdx = 0;
        Clip clip;
    };

    TickTime minStart = std::numeric_limits<TickTime>::max();
    int vMin = 1000000, vMax = -1;
    int aMin = 1000000, aMax = -1;
    bool anyFound = false;

    auto inspect = [&](const std::vector<Track>& tracks, int& tMin, int& tMax) {
        for (size_t ti = 0; ti < tracks.size(); ++ti) {
            if (tracks[ti].locked) continue;
            for (const auto& c : tracks[ti].clips) {
                if (toMove.count(c.id) == 0) continue;
                anyFound = true;
                minStart = std::min(minStart, c.timelineStart);
                tMin = std::min(tMin, static_cast<int>(ti));
                tMax = std::max(tMax, static_cast<int>(ti));
            }
        }
    };
    inspect(project.sequence.videoTracks, vMin, vMax);
    inspect(project.sequence.audioTracks, aMin, aMax);
    if (!anyFound) return false;

    const TickTime effDelta = std::max(deltaTicks, -minStart);
    int effVDelta = 0;
    if (vMax >= 0 && !project.sequence.videoTracks.empty()) {
        effVDelta = std::clamp(videoTrackDelta, -vMin, static_cast<int>(project.sequence.videoTracks.size()) - 1 - vMax);
    }
    int effADelta = 0;
    if (aMax >= 0 && !project.sequence.audioTracks.empty()) {
        effADelta = std::clamp(audioTrackDelta, -aMin, static_cast<int>(project.sequence.audioTracks.size()) - 1 - aMax);
    }
    if (effDelta == 0 && effVDelta == 0 && effADelta == 0) return false;

    // Respect locked destination tracks: if any destination track is locked, cancel that track-type delta.
    auto checkLockedDst = [&](const std::vector<Track>& tracks, int effD) -> int {
        if (effD == 0) return 0;
        for (size_t ti = 0; ti < tracks.size(); ++ti) {
            if (tracks[ti].locked) continue;
            for (const auto& c : tracks[ti].clips) {
                if (toMove.count(c.id) == 0) continue;
                const int dst = std::clamp(static_cast<int>(ti) + effD, 0, static_cast<int>(tracks.size()) - 1);
                if (tracks[dst].locked) return 0;
            }
        }
        return effD;
    };
    effVDelta = checkLockedDst(project.sequence.videoTracks, effVDelta);
    effADelta = checkLockedDst(project.sequence.audioTracks, effADelta);
    if (effDelta == 0 && effVDelta == 0 && effADelta == 0) return false;

    std::vector<PendingMove> moved;
    auto extract = [&](std::vector<Track>& tracks, TrackType tt, int effD) {
        for (size_t ti = 0; ti < tracks.size(); ++ti) {
            if (tracks[ti].locked) continue;
            std::vector<Clip> keep;
            keep.reserve(tracks[ti].clips.size());
            for (auto& c : tracks[ti].clips) {
                if (toMove.count(c.id) > 0) {
                    const int dst = std::clamp(static_cast<int>(ti) + effD, 0, static_cast<int>(tracks.size()) - 1);
                    c.timelineStart = std::max<TickTime>(0, c.timelineStart + effDelta);
                    moved.push_back({ tt, static_cast<int>(ti), dst, std::move(c) });
                } else {
                    keep.push_back(std::move(c));
                }
            }
            tracks[ti].clips = std::move(keep);
        }
    };
    extract(project.sequence.videoTracks, TrackType::Video, effVDelta);
    extract(project.sequence.audioTracks, TrackType::Audio, effADelta);

    for (auto& pm : moved) {
        auto& tracks = (pm.type == TrackType::Video) ? project.sequence.videoTracks : project.sequence.audioTracks;
        tracks[pm.dstTrackIdx].clips.push_back(std::move(pm.clip));
    }
    project.sequence.SortAllTracks();
    return true;
}

EntityId AddTextClip(
    Project& project,
    TickTime atTick,
    const std::string& initialText,
    int preferredVideoTrack,
    TickTime durationTicks)
{
    if (project.sequence.videoTracks.empty()) {
        AddTrack(project, TrackType::Video);
    }
    int vt = preferredVideoTrack;
    if (vt < 0 || vt >= static_cast<int>(project.sequence.videoTracks.size())) {
        // Prefer an upper video track that does not already have a clip covering atTick.
        vt = -1;
        for (int i = 0; i < static_cast<int>(project.sequence.videoTracks.size()); ++i) {
            if (!project.sequence.videoTracks[i].locked && project.sequence.videoTracks[i].FindClipAt(atTick) < 0) {
                vt = i;
                if (i >= 1) break;
            }
        }
        if (vt < 0) {
            AddTrack(project, TrackType::Video);
            vt = static_cast<int>(project.sequence.videoTracks.size()) - 1;
        }
    }

    Clip tc;
    tc.id = project.AllocId();
    tc.assetId = 0;
    tc.name = initialText.empty() ? "New Text" : initialText;
    tc.timelineStart = std::max<TickTime>(0, atTick);
    tc.duration = std::max<TickTime>(FrameDurationTicks(project.sequence.fps), durationTicks);
    tc.sourceIn = 0;
    tc.color = 0xFF763A84u; // Purple/magenta graphic clip tint (ABGR)
    tc.overlayMode = ClipOverlayMode::Opacity;
    tc.text.enabled = true;
    tc.text.text = initialText.empty() ? "New Text" : initialText;
    const EntityId id = tc.id;
    project.sequence.videoTracks[vt].clips.push_back(std::move(tc));
    project.sequence.SortAllTracks();
    return id;
}

bool TrimClipLeft(Project& project, EntityId clipId, TickTime newTimelineStart, bool trimLinked) {
    const TickTime minDur = FrameDurationTicks(project.sequence.fps);
    auto apply = [&](EntityId id) -> bool {
        Clip* c = project.sequence.FindClipById(id);
        if (!c) return false;
        const TickTime maxStart = c->TimelineEnd() - minDur;
        TickTime clamped = std::clamp<TickTime>(newTimelineStart, 0, maxStart);
        TickTime delta = clamped - c->timelineStart;
        if (!c->IsTimeRemapActive() && c->sourceIn + delta < 0) {
            delta = -c->sourceIn;
            clamped = c->timelineStart + delta;
        }
        if (delta == 0) return false;
        c->timelineStart = clamped;
        c->duration -= delta;
        if (delta > 0) {
            if (c->IsTimeRemapActive()) {
                c->sourceIn += c->ActiveSpeedParam().IntegrateSpeedPercent(0, delta);
            } else {
                c->sourceIn += delta;
            }
            TrimClipKeyframesLeft(*c, delta);
        } else {
            c->sourceIn = std::max<TickTime>(0, c->sourceIn + delta);
        }
        return true;
    };

    Clip* orig = project.sequence.FindClipById(clipId);
    if (!orig) return false;
    const std::vector<EntityId> targets = trimLinked ? project.sequence.GetLinkedGroup(clipId) : std::vector<EntityId>{ clipId };
    bool changed = false;
    for (EntityId tid : targets) changed = apply(tid) || changed;
    if (changed) project.sequence.SortAllTracks();
    return changed;
}

bool TrimClipRight(Project& project, EntityId clipId, TickTime newTimelineEnd, bool trimLinked) {
    const TickTime minDur = FrameDurationTicks(project.sequence.fps);
    auto apply = [&](EntityId id) -> bool {
        Clip* c = project.sequence.FindClipById(id);
        if (!c) return false;
        const TickTime minEnd = c->timelineStart + minDur;
        TickTime clampedEnd = std::max(newTimelineEnd, minEnd);
        if (const MediaAsset* asset = project.FindAsset(c->assetId)) {
            if (!asset->isStill && !c->IsTimeRemapActive() && asset->duration > 0) {
                const TickTime maxEnd = c->timelineStart + std::max<TickTime>(minDur, asset->duration - c->sourceIn);
                clampedEnd = std::min(clampedEnd, maxEnd);
            }
        }
        const TickTime newDur = clampedEnd - c->timelineStart;
        if (newDur == c->duration) return false;
        c->duration = newDur;
        TrimClipKeyframesRight(*c, newDur);
        return true;
    };

    Clip* orig = project.sequence.FindClipById(clipId);
    if (!orig) return false;
    const std::vector<EntityId> targets = trimLinked ? project.sequence.GetLinkedGroup(clipId) : std::vector<EntityId>{ clipId };
    bool changed = false;
    for (EntityId tid : targets) changed = apply(tid) || changed;
    if (changed) project.sequence.SortAllTracks();
    return changed;
}

bool RazorCutAt(Project& project, TickTime cutTick, const std::vector<EntityId>& filterClipIds) {
    const TickTime minPiece = FrameDurationTicks(project.sequence.fps);
    std::unordered_set<EntityId> filter;
    if (!filterClipIds.empty()) {
        filter = ExpandWithLinked(project.sequence, filterClipIds, true);
    }

    struct CutRightEntry {
        EntityId rightId = 0;
        bool isVideo = false;
    };
    std::unordered_map<EntityId, std::vector<CutRightEntry>> newRightGroups;
    bool didCut = false;

    auto cutTrackList = [&](std::vector<Track>& tracks) {
        for (auto& tr : tracks) {
            if (tr.locked) continue;
            const int idx = tr.FindClipAt(cutTick);
            if (idx < 0) continue;
            Clip& left = tr.clips[idx];
            if (!filter.empty() && filter.count(left.id) == 0) continue;
            const TickTime localCut = cutTick - left.timelineStart;
            if (localCut < minPiece || (left.duration - localCut) < minPiece) continue;
            const EntityId oldGroupKey = left.linkGroupId
                                             ? left.linkGroupId
                                             : (left.linkedClipId ? std::min(left.id, left.linkedClipId) : 0);
            Clip right;
            SplitClipPair(project, left, localCut, &right);
            if (oldGroupKey != 0) {
                newRightGroups[oldGroupKey].push_back({ right.id, tr.type == TrackType::Video });
            }
            tr.clips.push_back(std::move(right));
            tr.SortClips();
            didCut = true;
        }
    };
    cutTrackList(project.sequence.videoTracks);
    cutTrackList(project.sequence.audioTracks);

    for (const auto& [oldKey, entries] : newRightGroups) {
        if (entries.size() < 2) continue;
        const EntityId newGroupId = project.AllocId();
        EntityId firstV = 0, firstA = 0;
        for (const auto& e : entries) {
            if (e.isVideo && firstV == 0) firstV = e.rightId;
            if (!e.isVideo && firstA == 0) firstA = e.rightId;
        }
        for (size_t i = 0; i < entries.size(); ++i) {
            if (Clip* rc = project.sequence.FindClipById(entries[i].rightId)) {
                rc->linkGroupId = newGroupId;
                if (entries[i].isVideo) {
                    rc->linkedClipId = firstA;
                } else {
                    rc->linkedClipId = firstV ? firstV : (entries[i].rightId == entries[0].rightId ? entries[1].rightId : entries[0].rightId);
                }
            }
        }
    }
    return didCut;
}

bool RippleTrimPrev(Project& project, TickTime playhead, TickTime* outNewPlayhead) {
    const TickTime minDur = FrameDurationTicks(project.sequence.fps);
    TickTime maxTrimDelta = 0;
    TickTime cutPoint = playhead;
    bool found = false;

    auto findTrim = [&](const std::vector<Track>& tracks) {
        for (const auto& tr : tracks) {
            if (tr.locked) continue;
            const int idx = tr.FindClipAt(playhead);
            if (idx < 0) continue;
            const Clip& c = tr.clips[idx];
            const TickTime delta = playhead - c.timelineStart;
            if (delta > 0 && c.duration - delta >= minDur) {
                if (!found || delta < maxTrimDelta) {
                    maxTrimDelta = delta;
                    cutPoint = c.timelineStart;
                }
                found = true;
            }
        }
    };
    findTrim(project.sequence.videoTracks);
    findTrim(project.sequence.audioTracks);
    if (!found || maxTrimDelta <= 0) return false;

    const TickTime trimStartPivot = playhead - maxTrimDelta;
    auto applyTrim = [&](std::vector<Track>& tracks) {
        for (auto& tr : tracks) {
            if (tr.locked) continue;
            const int idx = tr.FindClipAt(playhead);
            if (idx >= 0) {
                Clip& c = tr.clips[idx];
                const TickTime localDelta = std::min(maxTrimDelta, c.duration - minDur);
                if (localDelta > 0) {
                    c.timelineStart += localDelta;
                    c.duration -= localDelta;
                    if (c.IsTimeRemapActive()) {
                        c.sourceIn += c.ActiveSpeedParam().IntegrateSpeedPercent(0, localDelta);
                    } else {
                        c.sourceIn += localDelta;
                    }
                    TrimClipKeyframesLeft(c, localDelta);
                }
            }
            for (auto& c : tr.clips) {
                if (c.timelineStart >= trimStartPivot - 1000) {
                    c.timelineStart = std::max<TickTime>(0, c.timelineStart - maxTrimDelta);
                }
            }
            tr.SortClips();
        }
    };
    applyTrim(project.sequence.videoTracks);
    applyTrim(project.sequence.audioTracks);
    if (outNewPlayhead) *outNewPlayhead = cutPoint;
    return true;
}

bool RippleTrimNext(Project& project, TickTime playhead) {
    const TickTime minDur = FrameDurationTicks(project.sequence.fps);
    TickTime trimDelta = 0;
    TickTime shiftPivot = 0;
    bool found = false;

    auto findTrim = [&](const std::vector<Track>& tracks) {
        for (const auto& tr : tracks) {
            if (tr.locked) continue;
            const int idx = tr.FindClipAt(playhead);
            if (idx < 0) continue;
            const Clip& c = tr.clips[idx];
            const TickTime delta = c.TimelineEnd() - playhead;
            if (delta > 0 && playhead - c.timelineStart >= minDur) {
                if (!found || delta < trimDelta) {
                    trimDelta = delta;
                    shiftPivot = c.TimelineEnd();
                }
                found = true;
            }
        }
    };
    findTrim(project.sequence.videoTracks);
    findTrim(project.sequence.audioTracks);
    if (!found || trimDelta <= 0) return false;

    auto applyTrim = [&](std::vector<Track>& tracks) {
        for (auto& tr : tracks) {
            if (tr.locked) continue;
            const int idx = tr.FindClipAt(playhead);
            if (idx >= 0) {
                Clip& c = tr.clips[idx];
                const TickTime newDur = std::max(minDur, playhead - c.timelineStart);
                if (newDur < c.duration) {
                    c.duration = newDur;
                    TrimClipKeyframesRight(c, newDur);
                }
            }
            for (auto& c : tr.clips) {
                if (c.timelineStart >= shiftPivot - 1000) {
                    c.timelineStart = std::max<TickTime>(0, c.timelineStart - trimDelta);
                }
            }
            tr.SortClips();
        }
    };
    applyTrim(project.sequence.videoTracks);
    applyTrim(project.sequence.audioTracks);
    return true;
}

Track& AddTrack(Project& project, TrackType type) {
    auto& tracks = (type == TrackType::Video) ? project.sequence.videoTracks : project.sequence.audioTracks;
    Track t;
    t.id = project.AllocId();
    t.type = type;
    t.name = (type == TrackType::Video ? "V" : "A") + std::to_string(tracks.size() + 1);
    t.displayName = (type == TrackType::Video ? "Video " : "Audio ") + std::to_string(tracks.size() + 1);
    t.heightPx = 40.0f;
    t.targeted = true;
    tracks.push_back(std::move(t));
    return tracks.back();
}

bool DeleteTrack(Project& project, TrackType type, int trackIdx) {
    auto& tracks = (type == TrackType::Video) ? project.sequence.videoTracks : project.sequence.audioTracks;
    if (tracks.size() <= 1 || trackIdx < 0 || trackIdx >= static_cast<int>(tracks.size())) return false;
    // Clear partner links for clips removed with this track and collapse singleton link groups.
    std::unordered_set<EntityId> removedIds;
    std::unordered_set<EntityId> affectedGroups;
    for (const auto& c : tracks[trackIdx].clips) {
        removedIds.insert(c.id);
        if (c.linkGroupId != 0) affectedGroups.insert(c.linkGroupId);
        if (c.linkedClipId != 0) {
            if (Clip* partner = project.sequence.FindClipById(c.linkedClipId)) {
                partner->linkedClipId = 0;
            }
        }
    }
    tracks.erase(tracks.begin() + trackIdx);
    auto fixRemaining = [&](std::vector<Track>& list) {
        for (auto& tr : list) {
            for (auto& c : tr.clips) {
                if (removedIds.count(c.linkedClipId) > 0) c.linkedClipId = 0;
            }
        }
    };
    fixRemaining(project.sequence.videoTracks);
    fixRemaining(project.sequence.audioTracks);
    for (EntityId gid : affectedGroups) {
        std::vector<Clip*> members;
        auto scan = [&](std::vector<Track>& list) {
            for (auto& tr : list) {
                for (auto& c : tr.clips) {
                    if (c.linkGroupId == gid) members.push_back(&c);
                }
            }
        };
        scan(project.sequence.videoTracks);
        scan(project.sequence.audioTracks);
        if (members.size() <= 1) {
            for (Clip* m : members) { m->linkGroupId = 0; m->linkedClipId = 0; }
        }
    }
    const char* prefix = (type == TrackType::Video) ? "V" : "A";
    for (size_t i = 0; i < tracks.size(); ++i) {
        tracks[i].name = std::string(prefix) + std::to_string(i + 1);
    }
    return true;
}

bool ToggleLinkClips(Project& project, const std::vector<EntityId>& clipIds) {
    if (clipIds.empty()) return false;
    bool anyLinked = false;
    for (EntityId id : clipIds) {
        if (const Clip* c = project.sequence.FindClipById(id)) {
            if (c->IsLinked()) { anyLinked = true; break; }
        }
    }
    if (anyLinked) {
        for (EntityId id : clipIds) {
            for (EntityId mid : project.sequence.GetLinkedGroup(id)) {
                if (Clip* m = project.sequence.FindClipById(mid)) {
                    m->linkGroupId = 0;
                    m->linkedClipId = 0;
                }
            }
        }
        return true;
    }
    std::vector<std::pair<EntityId, bool>> uniqueClips;
    std::unordered_set<EntityId> seen;
    for (EntityId id : clipIds) {
        if (!seen.insert(id).second) continue;
        Track* tr = nullptr;
        if (project.sequence.FindClipById(id, &tr) && tr) {
            uniqueClips.emplace_back(id, tr->type == TrackType::Video);
        }
    }
    if (uniqueClips.size() >= 2) {
        const EntityId groupId = project.AllocId();
        EntityId firstV = 0, firstA = 0;
        for (const auto& [cid, isV] : uniqueClips) {
            if (isV && firstV == 0) firstV = cid;
            if (!isV && firstA == 0) firstA = cid;
        }
        for (const auto& [cid, isV] : uniqueClips) {
            if (Clip* c = project.sequence.FindClipById(cid)) {
                c->linkGroupId = groupId;
                if (uniqueClips.size() == 2) {
                    c->linkedClipId = (cid == uniqueClips[0].first) ? uniqueClips[1].first : uniqueClips[0].first;
                } else if (isV) {
                    c->linkedClipId = firstA;
                } else {
                    c->linkedClipId = firstV ? firstV : (cid == uniqueClips[0].first ? uniqueClips[1].first : uniqueClips[0].first);
                }
            }
        }
        return true;
    }
    return false;
}

bool ToggleDisableClips(Project& project, const std::vector<EntityId>& clipIds) {
    if (clipIds.empty()) return false;
    const auto ids = ExpandWithLinked(project.sequence, clipIds, true);
    bool targetDisable = true;
    bool found = false;
    for (EntityId id : ids) {
        if (const Clip* c = project.sequence.FindClipById(id)) {
            if (!found) { targetDisable = !c->disabled; found = true; }
        }
    }
    if (!found) return false;
    for (EntityId id : ids) {
        if (Clip* c = project.sequence.FindClipById(id)) {
            c->disabled = targetDisable;
        }
    }
    return true;
}

ClipClipboard CopyClips(const Project& project, const std::vector<EntityId>& clipIds) {
    ClipClipboard cb;
    if (clipIds.empty()) return cb;
    const auto ids = ExpandWithLinked(project.sequence, clipIds, true);
    bool first = true;
    auto collect = [&](const std::vector<Track>& tracks) {
        for (size_t ti = 0; ti < tracks.size(); ++ti) {
            for (const auto& c : tracks[ti].clips) {
                if (ids.count(c.id) > 0) {
                    if (first) { cb.minStart = c.timelineStart; first = false; }
                    else cb.minStart = std::min(cb.minStart, c.timelineStart);
                    cb.items.emplace_back(tracks[ti].type, std::make_pair(static_cast<int>(ti), c));
                }
            }
        }
    };
    collect(project.sequence.videoTracks);
    collect(project.sequence.audioTracks);
    return cb;
}

std::vector<EntityId> PasteClips(Project& project, const ClipClipboard& clipboard, TickTime atTick) {
    std::vector<EntityId> newIds;
    if (clipboard.Empty()) return newIds;
    atTick = std::max<TickTime>(0, atTick);

    std::unordered_map<EntityId, EntityId> oldToNew;
    std::unordered_map<EntityId, EntityId> oldGroupToNewGroup;
    for (const auto& [type, pair] : clipboard.items) {
        const EntityId newId = project.AllocId();
        oldToNew[pair.second.id] = newId;
        if (pair.second.linkGroupId != 0 && oldGroupToNewGroup.find(pair.second.linkGroupId) == oldGroupToNewGroup.end()) {
            oldGroupToNewGroup[pair.second.linkGroupId] = project.AllocId();
        }
    }

    for (const auto& [type, pair] : clipboard.items) {
        auto& tracks = (type == TrackType::Video) ? project.sequence.videoTracks : project.sequence.audioTracks;
        if (tracks.empty()) continue;
        const int ti = std::clamp(pair.first, 0, static_cast<int>(tracks.size()) - 1);
        Clip nc = pair.second;
        nc.id = oldToNew[nc.id];
        auto lit = oldToNew.find(nc.linkedClipId);
        nc.linkedClipId = (lit != oldToNew.end()) ? lit->second : 0;
        auto git = oldGroupToNewGroup.find(nc.linkGroupId);
        nc.linkGroupId = (git != oldGroupToNewGroup.end()) ? git->second : 0;
        nc.timelineStart = std::max<TickTime>(0, atTick + (nc.timelineStart - clipboard.minStart));
        newIds.push_back(nc.id);
        tracks[ti].clips.push_back(std::move(nc));
    }
    project.sequence.SortAllTracks();
    return newIds;
}

std::vector<EntityId> TrackSelectForward(const Project& project, TickTime fromTick) {
    std::vector<EntityId> ids;
    auto collect = [&](const std::vector<Track>& tracks) {
        for (const auto& tr : tracks) {
            if (tr.locked) continue;
            for (const auto& c : tr.clips) {
                if (c.TimelineEnd() > fromTick) ids.push_back(c.id);
            }
        }
    };
    collect(project.sequence.videoTracks);
    collect(project.sequence.audioTracks);
    return ids;
}

bool RippleEditEdge(Project& project, EntityId clipId, bool isLeftEdge, TickTime newTick) {
    Clip* c = project.sequence.FindClipById(clipId);
    if (!c) return false;
    const TickTime origStart = c->timelineStart;
    const TickTime origEnd = c->TimelineEnd();
    const TickTime origDur = c->duration;

    if (isLeftEdge) {
        if (!TrimClipLeft(project, clipId, newTick, true)) return false;
        c = project.sequence.FindClipById(clipId);
        if (!c) return false;
        const TickTime delta = c->duration - origDur; // negative when shortened
        ShiftAllTracksAfter(project.sequence, origStart, delta);
        // Keep the trimmed clip itself anchored at origStart so the gap closes seamlessly.
        if (c->timelineStart != origStart) {
            const TickTime fix = origStart - c->timelineStart;
            MoveClip(project, clipId, origStart, true);
            (void)fix;
        }
        project.sequence.SortAllTracks();
        return true;
    } else {
        if (!TrimClipRight(project, clipId, newTick, true)) return false;
        c = project.sequence.FindClipById(clipId);
        if (!c) return false;
        const TickTime delta = c->duration - origDur;
        ShiftAllTracksAfter(project.sequence, origEnd, delta);
        return true;
    }
}

bool RollingEditEdge(Project& project, EntityId clipId, bool isLeftEdge, TickTime newTick) {
    Track* tr = nullptr;
    int idx = -1;
    Clip* c = project.sequence.FindClipById(clipId, &tr, &idx);
    if (!c || !tr || tr->locked) return false;

    const TickTime cutTick = isLeftEdge ? c->timelineStart : c->TimelineEnd();
    const int neighborIdx = isLeftEdge ? (idx - 1) : (idx + 1);
    if (neighborIdx < 0 || neighborIdx >= static_cast<int>(tr->clips.size())) {
        return isLeftEdge ? TrimClipLeft(project, clipId, newTick, true)
                          : TrimClipRight(project, clipId, newTick, true);
    }
    const Clip& neighbor = tr->clips[neighborIdx];
    const TickTime tol = FrameDurationTicks(project.sequence.fps) * 2;
    const bool touching = isLeftEdge ? (std::llabs(neighbor.TimelineEnd() - cutTick) <= tol)
                                     : (std::llabs(neighbor.timelineStart - cutTick) <= tol);
    if (!touching) {
        return isLeftEdge ? TrimClipLeft(project, clipId, newTick, true)
                          : TrimClipRight(project, clipId, newTick, true);
    }

    const EntityId neighborId = neighbor.id;
    bool changed = false;
    if (isLeftEdge) {
        changed = TrimClipRight(project, neighborId, newTick, true);
        if (changed) {
            if (const Clip* nAfter = project.sequence.FindClipById(neighborId)) {
                TrimClipLeft(project, clipId, nAfter->TimelineEnd(), true);
            }
        }
    } else {
        changed = TrimClipRight(project, clipId, newTick, true);
        if (changed) {
            if (const Clip* cAfter = project.sequence.FindClipById(clipId)) {
                TrimClipLeft(project, neighborId, cAfter->TimelineEnd(), true);
            }
        }
    }
    return changed;
}

bool RateStretchClip(Project& project, EntityId clipId, bool isLeftEdge, TickTime newTick) {
    const TickTime minDur = FrameDurationTicks(project.sequence.fps) * 2;
    Clip* orig = project.sequence.FindClipById(clipId);
    if (!orig) return false;
    const TickTime origStart = orig->timelineStart;
    const TickTime origEnd = orig->TimelineEnd();
    const TickTime origDur = orig->duration;
    const double curSpeed = orig->IsTimeRemapActive() ? orig->ActiveSpeedParam().defaultValue : 100.0;
    const TickTime baseMediaDur = static_cast<TickTime>(std::llround(static_cast<double>(origDur) * (curSpeed / 100.0)));

    TickTime newStart = origStart;
    TickTime newEnd = origEnd;
    if (isLeftEdge) newStart = std::clamp<TickTime>(newTick, 0, origEnd - minDur);
    else newEnd = std::max(newTick, origStart + minDur);

    const TickTime newDur = newEnd - newStart;
    if (newDur <= 0 || newDur == origDur) return false;
    const double newSpeedPct = std::clamp(
        (static_cast<double>(baseMediaDur) / static_cast<double>(newDur)) * 100.0, 10.0, 1000.0);

    auto apply = [&](EntityId id) {
        Clip* c = project.sequence.FindClipById(id);
        if (!c) return;
        c->timelineStart = newStart;
        c->duration = newDur;
        c->audio.timeRemapEnabled = true;
        c->audio.speedPercent.defaultValue = newSpeedPct;
        c->audio.speedPercent.animated = false;
        c->audio.speedPercent.keys.clear();
        c->transform.timeRemapEnabled = true;
        c->transform.speedPercent.defaultValue = newSpeedPct;
        c->transform.speedPercent.animated = false;
        c->transform.speedPercent.keys.clear();
    };
    const auto targets = project.sequence.GetLinkedGroup(clipId);
    for (EntityId tid : targets) apply(tid);
    project.sequence.SortAllTracks();
    return true;
}

bool SlipClip(Project& project, EntityId clipId, TickTime deltaSourceTicks) {
    if (deltaSourceTicks == 0) return false;
    auto apply = [&](EntityId id) -> bool {
        Clip* c = project.sequence.FindClipById(id);
        if (!c) return false;
        TickTime maxSrcIn = kTicksPerSecond * 36000;
        if (const MediaAsset* asset = project.FindAsset(c->assetId)) {
            if (!asset->isStill && asset->duration > 0) {
                const TickTime mediaSpan = c->IsTimeRemapActive()
                                               ? c->ActiveSpeedParam().IntegrateSpeedPercent(0, c->duration)
                                               : c->duration;
                maxSrcIn = std::max<TickTime>(0, asset->duration - mediaSpan);
            }
        }
        const TickTime next = std::clamp<TickTime>(c->sourceIn + deltaSourceTicks, 0, maxSrcIn);
        if (next == c->sourceIn) return false;
        c->sourceIn = next;
        return true;
    };
    Clip* orig = project.sequence.FindClipById(clipId);
    if (!orig) return false;
    const auto targets = project.sequence.GetLinkedGroup(clipId);
    bool changed = false;
    for (EntityId tid : targets) changed = apply(tid) || changed;
    return changed;
}

bool SetClipSpeedDuration(
    Project& project,
    EntityId clipId,
    double speedPct,
    bool reverse,
    bool maintainPitch,
    bool rippleTrailing)
{
    speedPct = std::clamp(speedPct, 5.0, 1000.0);
    Clip* orig = project.sequence.FindClipById(clipId);
    if (!orig) return false;

    const TickTime minDur = FrameDurationTicks(project.sequence.fps);
    const TickTime origEnd = orig->TimelineEnd();
    const double curSpeed = orig->IsTimeRemapActive() ? orig->ActiveSpeedParam().defaultValue : 100.0;
    const TickTime mediaSpan = static_cast<TickTime>(std::llround(static_cast<double>(orig->duration) * (curSpeed / 100.0)));
    const TickTime newDur = std::max(minDur, static_cast<TickTime>(std::llround(static_cast<double>(mediaSpan) * (100.0 / speedPct))));
    const TickTime delta = newDur - orig->duration;

    auto apply = [&](EntityId id) {
        Clip* c = project.sequence.FindClipById(id);
        if (!c) return;
        c->duration = newDur;
        c->reverseSpeed = reverse;
        c->audio.maintainPitch = maintainPitch;
        const bool nonDefault = std::fabs(speedPct - 100.0) > 1e-2 || reverse;
        c->audio.timeRemapEnabled = nonDefault;
        c->audio.speedPercent.defaultValue = speedPct;
        c->audio.speedPercent.animated = false;
        c->audio.speedPercent.keys.clear();
        c->transform.timeRemapEnabled = nonDefault;
        c->transform.speedPercent.defaultValue = speedPct;
        c->transform.speedPercent.animated = false;
        c->transform.speedPercent.keys.clear();
    };
    const auto targets = project.sequence.GetLinkedGroup(clipId);
    for (EntityId tid : targets) apply(tid);

    if (rippleTrailing && delta != 0) {
        ShiftAllTracksAfter(project.sequence, origEnd, delta);
    }
    project.sequence.SortAllTracks();
    return true;
}

bool AddEditAtPlayhead(Project& project, TickTime playhead) {
    std::vector<EntityId> targets;
    auto collect = [&](const std::vector<Track>& tracks) {
        for (const auto& tr : tracks) {
            if (tr.locked || !tr.targeted) continue;
            const int idx = tr.FindClipAt(playhead);
            if (idx >= 0) targets.push_back(tr.clips[idx].id);
        }
    };
    collect(project.sequence.videoTracks);
    collect(project.sequence.audioTracks);
    if (targets.empty()) return false;
    return RazorCutAt(project, playhead, targets);
}

bool AddOrToggleMarker(Project& project, TickTime tick, const std::string& name) {
    const TickTime tol = FrameDurationTicks(project.sequence.fps);
    auto& markers = project.sequence.markers;
    for (auto it = markers.begin(); it != markers.end(); ++it) {
        if (std::llabs(it->tick - tick) <= tol) {
            markers.erase(it);
            return false; // removed
        }
    }
    TimelineMarker m;
    m.id = project.AllocId();
    m.tick = std::max<TickTime>(0, tick);
    m.name = name.empty() ? ("Marker " + std::to_string(markers.size() + 1)) : name;
    markers.push_back(std::move(m));
    std::sort(markers.begin(), markers.end(), [](const TimelineMarker& a, const TimelineMarker& b) {
        return a.tick < b.tick;
    });
    return true;
}

} // namespace kinetik

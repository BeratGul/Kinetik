#pragma once

#include "core/model.h"

#include <string>
#include <utility>
#include <vector>

namespace kinetik {

// Snapshot-based atomic Undo/Redo history for rock-solid compound operations.
// Zero stale references, zero partial-undo drift.
struct CommandHistory {
    std::vector<Project> undoStack;
    std::vector<Project> redoStack;
    size_t maxDepth = 100;

    void PushSnapshot(const Project& before);
    bool CanUndo() const noexcept { return !undoStack.empty(); }
    bool CanRedo() const noexcept { return !redoStack.empty(); }
    bool Undo(Project& project);
    bool Redo(Project& project);
    void Clear();
};

struct ClipClipboard {
    std::vector<std::pair<TrackType, std::pair<int, Clip>>> items;
    TickTime minStart = 0;
    bool Empty() const noexcept { return items.empty(); }
};

// Returns { snappedTick, didSnap } within toleranceTicks of any clip edge or playhead.
std::pair<TickTime, bool> FindMagneticSnap(
    TickTime candidateTick,
    const std::vector<TickTime>& snapPoints,
    TickTime toleranceTicks);

// All edit functions modify Project in-place; callers push a snapshot to CommandHistory first.
// Return value indicates whether anything actually changed.
EntityId AppendAssetToTimeline(
    Project& project,
    EntityId assetId,
    TickTime atTick,
    int preferredVideoTrack = -1,
    int preferredAudioTrack = -1,
    TickTime sourceIn = 0,
    TickTime subclipDuration = -1);
bool DeleteClips(Project& project, const std::vector<EntityId>& clipIds, bool includeLinked = true);
bool RippleDeleteClips(Project& project, const std::vector<EntityId>& clipIds, bool includeLinked = true);
bool MoveClip(Project& project, EntityId clipId, TickTime newStart, bool moveLinked = true);
bool MoveClipToTrack(Project& project, EntityId clipId, TickTime newStart, int targetTrackIdx, bool moveLinked = true);
bool MoveClips(
    Project& project,
    const std::vector<EntityId>& clipIds,
    TickTime deltaTicks,
    int videoTrackDelta,
    int audioTrackDelta,
    bool includeLinked = true);
EntityId AddTextClip(
    Project& project,
    TickTime atTick,
    const std::string& initialText = "New Text",
    int preferredVideoTrack = -1,
    TickTime durationTicks = 5 * kTicksPerSecond);
bool TrimClipLeft(Project& project, EntityId clipId, TickTime newTimelineStart, bool trimLinked = true);
bool TrimClipRight(Project& project, EntityId clipId, TickTime newTimelineEnd, bool trimLinked = true);
bool RazorCutAt(Project& project, TickTime cutTick, const std::vector<EntityId>& filterClipIds = {});
// Q shortcut: trims clips covering playhead from their left edge up to playhead, shifts trailing clips left,
// and returns the new playhead position (at the cut point).
bool RippleTrimPrev(Project& project, TickTime playhead, TickTime* outNewPlayhead = nullptr);
// W shortcut: trims clips covering playhead from playhead to their right edge, shifts trailing clips left.
bool RippleTrimNext(Project& project, TickTime playhead);

// Daily-driver timeline editing commands
Track& AddTrack(Project& project, TrackType type);
bool DeleteTrack(Project& project, TrackType type, int trackIdx);
bool ToggleLinkClips(Project& project, const std::vector<EntityId>& clipIds);
bool ToggleDisableClips(Project& project, const std::vector<EntityId>& clipIds);
ClipClipboard CopyClips(const Project& project, const std::vector<EntityId>& clipIds);
std::vector<EntityId> PasteClips(Project& project, const ClipClipboard& clipboard, TickTime atTick);
std::vector<EntityId> TrackSelectForward(const Project& project, TickTime fromTick);
bool RippleEditEdge(Project& project, EntityId clipId, bool isLeftEdge, TickTime newTick);
bool RollingEditEdge(Project& project, EntityId clipId, bool isLeftEdge, TickTime newTick);
bool RateStretchClip(Project& project, EntityId clipId, bool isLeftEdge, TickTime newTick);
bool SlipClip(Project& project, EntityId clipId, TickTime deltaSourceTicks);
bool SetClipSpeedDuration(
    Project& project,
    EntityId clipId,
    double speedPct,
    bool reverse,
    bool maintainPitch,
    bool rippleTrailing);
bool AddEditAtPlayhead(Project& project, TickTime playhead);
bool AddOrToggleMarker(Project& project, TickTime tick, const std::string& name = "");

} // namespace kinetik

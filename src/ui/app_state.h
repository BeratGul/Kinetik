#pragma once

#include "core/commands.h"
#include "core/keybindings.h"
#include "core/keyframes.h"
#include "core/model.h"
#include "core/preferences.h"
#include "media/audio_engine.h"
#include "media/exporter.h"
#include "media/media_decoder.h"
#include "ui/ui_assets.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace kinetik::ui {

enum class ToolMode : uint8_t {
    Select = 0,             // V
    TrackSelectForward = 1, // A
    RippleEdit = 2,         // B
    RollingEdit = 3,        // N
    RateStretch = 4,        // R
    Razor = 5,              // C
    Slip = 6,               // Y
    Hand = 7,               // H
    Zoom = 8,               // Z
    Type = 9,               // T
};

struct ActiveGraphState {
    EntityId clipId = 0;
    std::string paramName;
    bool showVelocity = false;
    GraphDragRangeFreeze valueFreeze;
    GraphDragRangeFreeze velocityFreeze;
    int draggingKeyIdx = -1;
    int draggingHandle = 0;
};

struct PendingThumbnail {
    EntityId assetId = 0;
    std::shared_ptr<DecodedFrame> frame;
};

struct EventEntry {
    std::string type;
    std::string date;
    std::string details;
};

struct AppState {
    Project project;
    CommandHistory history;
    ShortcutMap shortcuts;
    std::string shortcutsFilePath;
    Preferences prefs;
    std::string prefsFilePath;
    bool showPreferencesModal = false;
    double autoSaveAccumSec = 0.0;
    AudioEngine audioEngine;
    VideoDecoderPool decoderPool{ 192 };

    // Audio PCM buffers & waveform peaks loaded asynchronously (thread-safe shared_ptr swap).
    std::mutex pcmMutex;
    std::unordered_map<EntityId, std::shared_ptr<DecodedAudioBuffer>> pcmByAsset;
    std::unordered_map<EntityId, std::shared_ptr<const WaveformPeakSet>> peaksByAsset;
    std::atomic<bool> audioSnapshotDirty{ true };

    // Bounded 2-worker background media loader with generation token to prevent stale cross-project writes.
    struct MediaLoadJob {
        uint64_t generation = 0;
        MediaAsset asset;
    };
    std::atomic<uint64_t> mediaLoadGen{ 1 };
    std::mutex loadQueueMutex;
    std::condition_variable loadQueueCv;
    std::deque<MediaLoadJob> loadQueue;
    std::atomic<bool> loadStop{ false };
    std::vector<std::thread> loadWorkers;

    // Asset thumbnails decoded asynchronously on bg threads, uploaded to D3D11 on UI thread.
    std::mutex thumbMutex;
    std::deque<PendingThumbnail> pendingThumbs;
    std::unordered_map<EntityId, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> thumbSrvs;

    // UI icons & fonts
    UiAssets assets;
    ImFont* boldFont = nullptr;
    ImFont* menuFont = nullptr;
    bool requestToggleFullscreen = false;
    size_t savedUndoDepth = 0; // undo depth at last save/open; differs => unsaved edits
    bool timelineClosed = false; // Timeline tab closed; double-click the sequence in Project to reopen
    ToolMode rippleGroupTool = ToolMode::RippleEdit; // last tool picked from each flyout group
    ToolMode handGroupTool = ToolMode::Hand;
    bool showVideoThumbnails = true;
    bool showVideoNames = true;
    bool showAudioWaveforms = true;
    bool showAudioKeyframes = true;
    bool compositePreviewDuringTrim = true;
    bool showFxBadges = true;
    bool sequenceActive = false;
    bool projectShowPreviewArea = true;
    bool projectShowThumbnails = true;
    bool projectHoverScrub = true;
    bool projectFreeformView = false;
    float projectThumbScale = 0.0f;
    bool openProjectPanelMenu = false;
    bool openTimelinePanelMenu = false;
    bool openProgramPanelMenu = false;

    // Voice-over banner
    std::string voBannerText;
    double voBannerTimer = 0.0;

    // Transport & preview
    TickTime playhead = 0;
    bool playing = false;
    bool loopPlayback = false;
    double shuttleSpeed = 1.0;
    int32_t playbackDownsample = 1; // 1=Full, 2=1/2, 4=1/4
    float masterVolumeDb = 0.0f;
    bool masterMuted = false;
    float programZoom = 0.0f; // 0 = Fit, else 0.1..4.0
    bool showMotionOverlay = false; // clean monitor frame unless Motion selected/toggled
    bool showTransportControls = true;
    bool showDroppedFrameIndicator = true;
    bool showSafeMargins = false;
    bool showTransparencyGrid = false;
    bool globalFxMute = false;
    bool showProgramRulers = false;
    bool showProgramGuides = false;
    bool highQualityPlayback = true;
    int droppedFrameCount = 0;
    int64_t lastPlayedSeqFrame = -1;
    double droppedFrameFlashTimer = 0.0;
    std::vector<int> progTransportButtons = { 11, 2, 3, 4, 5, 6, 12 };
    bool HasUnsavedChanges() const { return history.undoStack.size() != savedUndoDepth; }

    int workspaceTab = 1; // 0=Import, 1=Edit, 2=Export

    // Meter peak-hold state (UI thread only)
    float peakHoldL = -96.0f;
    float peakHoldR = -96.0f;
    double peakHoldTimerL = 0.0;
    double peakHoldTimerR = 0.0;

    // Source monitor state
    EntityId sourceAssetId = 0;
    TickTime sourcePlayhead = 0;
    TickTime sourceIn = -1;
    TickTime sourceOut = -1;

    // Editing & project view state
    ToolMode tool = ToolMode::Select;
    bool snapEnabled = true;
    bool linkedSelection = true;
    bool showClipKeyframes = true;
    bool binsAlwaysOnTop = true;
    bool projectIconView = false;
    char projectSearch[128]{};
    EntityId selectedAssetId = 0;
    std::unordered_set<EntityId> selectedClipIds;
    EntityId primarySelectedClipId = 0;
    EntityId selectedBinId = 0;
    bool sortAscending = true;
    bool sortByDuration = false;
    ClipClipboard clipboard;

    // Timeline view state
    double timelineSecPerPx = 0.015; // ~66 px/sec default
    TickTime timelineScrollTick = 0;
    float timelineScrollY = 0.0f;

    // Timeline middle-mouse state machine (click = seek+center, drag > 4 px = pan)
    bool midPending = false;
    bool midDragging = false;
    float midDownX = 0.0f, midDownY = 0.0f;
    float midLastX = 0.0f, midLastY = 0.0f;

    // Hand tool & playhead scrub
    bool handDragging = false;
    bool scrubbingPlayhead = false;
    float handLastX = 0.0f, handLastY = 0.0f;

    // Timeline clip drag / trim / rubberband / track resize / marquee
    bool draggingClip = false;
    bool trimmingLeft = false;
    bool trimmingRight = false;
    bool slippingClip = false;
    bool draggingRubberband = false;
    EntityId activeClipId = 0;
    TickTime dragOrigStart = 0;
    TickTime dragOrigEnd = 0;
    TickTime dragOrigSourceIn = 0;
    TickTime dragGrabOffset = 0;
    int dragOrigTrackIdx = 0;
    TrackType dragOrigTrackType = TrackType::Video;
    TickTime dragLastAppliedDelta = 0;
    int dragLastVideoTrackDelta = 0;
    int dragLastAudioTrackDelta = 0;
    bool dragPendingSingleSelect = false;
    bool snapActive = false;
    TickTime snapLineTick = 0;
    bool dragSnapshotPushed = false;
    float dragMouseDownX = 0.0f, dragMouseDownY = 0.0f;
    std::string liveEditTooltip;

    struct MultiDragItem {
        EntityId clipId = 0;
        TrackType type = TrackType::Video;
        int origTrackIdx = 0;
        TickTime origStart = 0;
    };
    std::vector<MultiDragItem> multiDragItems;
    std::unordered_set<EntityId> marqueeBaseSelection;

    bool resizingTrack = false;
    TrackType resizeTrackType = TrackType::Video;
    int resizeTrackIdx = -1;
    float resizeStartY = 0.0f;
    float resizeOrigH = 54.0f;

    bool marqueeActive = false;
    float marqueeStartX = 0.0f, marqueeStartY = 0.0f;
    float marqueeCurX = 0.0f, marqueeCurY = 0.0f;

    // Timeline bottom zoom/scroll rail drag state
    int tlRailDragMode = 0;
    float tlRailDragStartX = 0.0f;
    TickTime tlRailOrigScroll = 0;
    double tlRailOrigSecPerPx = 0.015;
    double tlRailOrigTotalSec = 15.0;
    bool requestTimelineFit = false;
    bool tlFitToggled = false;
    double tlPrevSecPerPx = 0.015;
    TickTime tlPrevScrollTick = 0;

    // Inspector state
    std::string expandedGraphParam;
    ActiveGraphState graphState;
    double ecSecPerPx = 0.012;
    TickTime ecScrollTick = 0;
    float ecScrollY = 0.0f;
    int ecRailDragMode = 0;
    float ecRailDragStartX = 0.0f;
    TickTime ecRailOrigScroll = 0;
    double ecRailOrigSecPerPx = 0.012;
    double ecRailOrigTotalSec = 10.0;
    bool ecMidPending = false;
    bool ecMidDragging = false;
    bool ecScrubbingPlayhead = false;
    float ecMidDownX = 0.0f, ecMidLastX = 0.0f;
    std::string ecDragParam;
    int ecDragKeyIdx = -1;
    EntityId ecSelectedKeyClip = 0;
    std::string ecSelectedKeyParam;
    int ecSelectedKeyIdx = -1;
    bool ecMotionOpen = true;
    bool ecOpacityOpen = true;
    bool ecColorOpen = false;
    bool ecBlurOpen = false;
    bool ecCropOpen = true;
    bool ecVideoTrOpen = true;
    bool ecVolumeOpen = true;
    bool ecChannelVolOpen = false;
    bool ecPanOpen = false;
    bool ecLowpassOpen = false;
    bool ecHighpassOpen = false;
    bool ecAudioTrOpen = true;
    bool ecShowTimeline = true;
    bool ecFilterKeyframedOnly = false;
    bool ecUnassignedMasksOpen = true;
    bool ecVideoSectionOpen = true;
    bool ecAudioSectionOpen = true;

    // Effects browser state
    char effectsSearch[128]{};

    // Program monitor direct manipulation drag
    int monDragMode = 0; // 0=none, 1=move, 2=scale, 3=rotate
    float monDragStartX = 0.0f, monDragStartY = 0.0f;
    double monOrigVal0 = 0.0, monOrigVal1 = 0.0;

    // Live 2-up Trim Monitor preview state (populated during Ripple/Rolling/Slip/Trim drags)
    struct TrimPreviewState {
        bool active = false;
        std::string modeLabel;
        EntityId leftAssetId = 0;
        TickTime leftMediaTick = 0;
        std::string leftLabel;
        EntityId rightAssetId = 0;
        TickTime rightMediaTick = 0;
        std::string rightLabel;
        TickTime deltaTicks = 0;
    } trimPreview;
    bool audioScrubbing = true;

    // Modals
    bool showExportDialog = false;
    bool showSpeedDurationModal = false;
    bool showAudioGainModal = false;
    bool showSequenceSettingsModal = false;
    bool showKeyboardShortcutsModal = false;
    bool warnOnClipMismatch = true;
    bool showClipMismatchModal = false;
    EntityId pendingMismatchAssetId = 0;
    TickTime pendingMismatchTick = 0;
    int pendingMismatchVTrack = -1;
    int pendingMismatchATrack = -1;
    EntityId modalTargetClipId = 0;
    float modalSpeedPct = 100.0f;
    bool modalReverse = false;
    bool modalMaintainPitch = true;
    bool modalRippleEdit = false;
    float modalGainDb = 0.0f;
    bool modalGainRelative = false;

    ExportSettings exportSettings;
    ExportProgress exportProgress;
    std::thread exportThread;

    // Status toast & Events log
    std::string toastText;
    double toastTimer = 0.0;
    std::vector<EventEntry> eventLog;
    int startupFocusStep = 0;

    // App actions queued for main loop
    bool requestImportDialog = false;
    bool requestSave = false;
    bool requestSaveAs = false;
    bool requestOpen = false;
    bool requestDockReset = false;
    bool requestSnapshot = false;
    bool requestNewProject = false;

    bool HasAnyClips() const noexcept {
        for (const auto& t : project.sequence.videoTracks) if (!t.clips.empty()) return true;
        for (const auto& t : project.sequence.audioTracks) if (!t.clips.empty()) return true;
        return false;
    }

    void SetToast(const std::string& msg, double sec = 2.5, const std::string& type = "Info") {
        toastText = msg;
        toastTimer = sec;
        const std::time_t now = std::time(nullptr);
        std::tm localTm{};
        localtime_s(&localTm, &now);
        char dateBuf[32];
        std::snprintf(dateBuf, sizeof(dateBuf), "%04d-%02d-%02d %02d:%02d:%02d",
                      localTm.tm_year + 1900, localTm.tm_mon + 1, localTm.tm_mday,
                      localTm.tm_hour, localTm.tm_min, localTm.tm_sec);
        eventLog.push_back({ type, dateBuf, msg });
        if (eventLog.size() > 128) eventLog.erase(eventLog.begin());
    }

    void MarkAudioDirty() { audioSnapshotDirty.store(true, std::memory_order_release); }

    void PublishAudioSnapshotIfDirty() {
        if (!audioSnapshotDirty.exchange(false, std::memory_order_acq_rel)) return;
        auto snap = std::make_shared<AudioMixSnapshot>();
        snap->audioTracks = project.sequence.audioTracks;
        snap->sampleRate = project.sequence.sampleRate;
        {
            std::lock_guard<std::mutex> lock(pcmMutex);
            snap->pcmByAsset = pcmByAsset;
        }
        audioEngine.UpdateSnapshot(std::move(snap));
    }

    void StartMediaLoaders() {
        if (!loadWorkers.empty()) return;
        loadStop.store(false, std::memory_order_release);
        for (int wi = 0; wi < 2; ++wi) {
            loadWorkers.emplace_back([this]() {
                while (true) {
                    MediaLoadJob job;
                    {
                        std::unique_lock<std::mutex> lk(loadQueueMutex);
                        loadQueueCv.wait(lk, [this]() {
                            return loadStop.load(std::memory_order_acquire) || !loadQueue.empty();
                        });
                        if (loadStop.load(std::memory_order_acquire) && loadQueue.empty()) break;
                        job = std::move(loadQueue.front());
                        loadQueue.pop_front();
                    }
                    if (job.generation != mediaLoadGen.load(std::memory_order_acquire)) continue;

                    if (job.asset.hasAudio) {
                        const int32_t nStreams = std::max<int32_t>(1, job.asset.audioStreamCount);
                        bool anyPaged = false;
                        double maxDurSec = 0.0;
                        for (int32_t s = 0; s < nStreams; ++s) {
                            if (job.generation != mediaLoadGen.load(std::memory_order_acquire)) break;
                            auto pcm = OpenAudioForPlayback(job.asset.path, 48000, /*ramThresholdSec=*/120, /*forcePaged=*/false, s);
                            if (!pcm) continue;
                            const uint64_t aKey = MakeAudioStreamKey(job.asset.id, s);
                            const bool isPaged = pcm->IsPaged();
                            anyPaged |= isPaged;
                            const double durSec = static_cast<double>(pcm->FrameCount()) / std::max(1, pcm->sampleRate);
                            maxDurSec = std::max(maxDurSec, durSec);
                            if (job.generation == mediaLoadGen.load(std::memory_order_acquire)) {
                                {
                                    std::lock_guard<std::mutex> lk(pcmMutex);
                                    pcmByAsset[aKey] = pcm;
                                }
                                MarkAudioDirty();
                            }
                            if (!isPaged) {
                                auto peakSet = std::make_shared<WaveformPeakSet>();
                                peakSet->bucketsPerSec = 400.0;
                                peakSet->peaks = ComputeWaveformPeaks(*pcm, 400.0);
                                if (job.generation == mediaLoadGen.load(std::memory_order_acquire)) {
                                    std::lock_guard<std::mutex> lk(pcmMutex);
                                    peaksByAsset[aKey] = std::move(peakSet);
                                }
                            }
                        }
                        if (anyPaged && job.generation == mediaLoadGen.load(std::memory_order_acquire)) {
                            const double bPerSec = (maxDurSec <= 3600.0) ? 200.0 : 100.0;
                            auto shouldCancel = [this, gen = job.generation]() {
                                return loadStop.load(std::memory_order_acquire) ||
                                       gen != mediaLoadGen.load(std::memory_order_acquire);
                            };
                            auto onProgress = [this, aid = job.asset.id, gen = job.generation](int32_t sOrd, std::shared_ptr<const WaveformPeakSet> partial) {
                                if (gen == mediaLoadGen.load(std::memory_order_acquire)) {
                                    std::lock_guard<std::mutex> lk(pcmMutex);
                                    peaksByAsset[MakeAudioStreamKey(aid, sOrd)] = std::move(partial);
                                }
                            };
                            (void)StreamAllWaveformPeaksFromFile(job.asset.path, 48000, bPerSec, shouldCancel, onProgress);
                        }
                    }
                    if (job.generation != mediaLoadGen.load(std::memory_order_acquire)) continue;
                    if (job.asset.hasVideo) {
                        if (auto thumb = DecodeThumbnailFrame(job.asset, 180)) {
                            if (job.generation == mediaLoadGen.load(std::memory_order_acquire)) {
                                std::lock_guard<std::mutex> lk(thumbMutex);
                                pendingThumbs.push_back({ job.asset.id, std::move(thumb) });
                            }
                        }
                    }
                }
            });
        }
    }

    void EnqueueMediaLoad(const MediaAsset& asset) {
        if (asset.path.empty()) return;
        const uint64_t gen = mediaLoadGen.load(std::memory_order_acquire);
        {
            std::lock_guard<std::mutex> lk(loadQueueMutex);
            loadQueue.push_back({ gen, asset });
        }
        loadQueueCv.notify_one();
    }

    void CancelPendingMediaLoads() {
        mediaLoadGen.fetch_add(1, std::memory_order_acq_rel);
        {
            std::lock_guard<std::mutex> lk(loadQueueMutex);
            loadQueue.clear();
        }
        {
            std::lock_guard<std::mutex> lk(thumbMutex);
            pendingThumbs.clear();
        }
    }

    void JoinBackgroundJobs() {
        if (exportThread.joinable()) {
            exportProgress.cancelRequested.store(true);
            exportThread.join();
        }
        loadStop.store(true, std::memory_order_release);
        {
            std::lock_guard<std::mutex> lk(loadQueueMutex);
            loadQueue.clear();
        }
        loadQueueCv.notify_all();
        for (auto& t : loadWorkers) {
            if (t.joinable()) t.join();
        }
        loadWorkers.clear();
    }

    void SeekTo(TickTime tick, bool triggerScrub = false) {
        const TickTime next = std::max<TickTime>(0, tick);
        const bool changed = (next != playhead);
        playhead = next;
        lastPlayedSeqFrame = -1;
        if (changed) decoderPool.FlushQueues();
        audioEngine.Seek(playhead);
        if (triggerScrub && changed && !playing && audioScrubbing) {
            PublishAudioSnapshotIfDirty();
            audioEngine.TriggerScrubBurst(playhead);
        }
    }

    void TogglePlay() {
        if (playing) {
            playing = false;
            lastPlayedSeqFrame = -1;
            playhead = audioEngine.GetPlaybackTicks();
            audioEngine.Pause();
        } else {
            PublishAudioSnapshotIfDirty();
            shuttleSpeed = 1.0;
            droppedFrameCount = 0;
            lastPlayedSeqFrame = -1;
            droppedFrameFlashTimer = 0.0;
            playing = true;
            audioEngine.Play(playhead, shuttleSpeed);
        }
    }

    void SelectSingleClip(EntityId id) {
        selectedClipIds.clear();
        if (id != 0) selectedClipIds.insert(id);
        primarySelectedClipId = id;
    }

    void SelectClipGroup(EntityId id) {
        selectedClipIds.clear();
        if (id != 0) {
            const auto grp = project.sequence.GetLinkedGroup(id);
            if (grp.empty()) selectedClipIds.insert(id);
            else for (EntityId gid : grp) selectedClipIds.insert(gid);
        }
        primarySelectedClipId = id;
    }

    void SelectClipsWithLink(EntityId id) {
        if (linkedSelection) SelectClipGroup(id);
        else SelectSingleClip(id);
    }

    void ApplyPreferences() {
        audioScrubbing = prefs.audioScrubbing;
        masterVolumeDb = prefs.masterVolumeDb;
        playbackDownsample = prefs.defaultPlaybackDownsample;
        loopPlayback = prefs.loopPlayback;
        highQualityPlayback = prefs.highQualityPlayback;
        showDroppedFrameIndicator = prefs.showDroppedFrameIndicator;
        snapEnabled = prefs.snapEnabled;
        linkedSelection = prefs.linkedSelection;
        showVideoThumbnails = prefs.showVideoThumbnails;
        showAudioWaveforms = prefs.showAudioWaveforms;
        showFxBadges = prefs.showFxBadges;
    }
};

} // namespace kinetik::ui

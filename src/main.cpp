#include "core/commands.h"
#include "core/model.h"
#include "core/project_io.h"
#include "media/audio_engine.h"
#include "media/media_decoder.h"
#include "render/gpu_compositor.h"
#include "ui/app_state.h"
#include "ui/effect_controls_view.h"
#include "ui/effects_view.h"
#include "ui/export_dialog.h"
#include "ui/icons.h"
#include "ui/keybind_imgui.h"
#include "ui/meters_view.h"
#include "ui/modals.h"
#include "ui/monitor_view.h"
#include "ui/project_view.h"
#include "ui/theme.h"
#include "ui/timeline_view.h"
#include "ui/tools_view.h"

#include <windows.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shellscalingapi.h>

#include <imgui.h>
#include <imgui_internal.h>
#include <backends/imgui_impl_dx11.h>
#include <backends/imgui_impl_win32.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

kinetik::ui::AppState* g_app = nullptr;
kinetik::GpuCompositor* g_comp = nullptr;
UINT g_resizeW = 0;
UINT g_resizeH = 0;

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out.data(), n, nullptr, nullptr);
    return out;
}

void QueueAssetBackgroundLoad(kinetik::ui::AppState& app, const kinetik::MediaAsset& asset) {
    if (asset.path.empty() || !std::filesystem::exists(asset.path)) return;
    app.EnqueueMediaLoad(asset);
}

void ResetProjectState(kinetik::ui::AppState& app, kinetik::Project&& nextProj, bool seqActive) {
    app.playing = false;
    app.audioEngine.Pause();
    app.shuttleSpeed = 1.0;
    app.CancelPendingMediaLoads();
    app.project = std::move(nextProj);
    app.history.Clear();
    app.decoderPool.Clear();
    if (g_comp) g_comp->InvalidateSourceCache();
    app.thumbSrvs.clear();
    {
        std::lock_guard<std::mutex> lk(app.pcmMutex);
        app.pcmByAsset.clear();
        app.peaksByAsset.clear();
    }
    app.selectedClipIds.clear();
    app.primarySelectedClipId = 0;
    app.sourceAssetId = 0;
    app.sourcePlayhead = 0;
    app.timelineScrollTick = 0;
    app.SeekTo(0);
    app.sequenceActive = seqActive;
    app.startupFocusStep = 0;
    app.MarkAudioDirty();
}

void ImportMediaPaths(kinetik::ui::AppState& app, const std::vector<std::string>& paths) {
    int imported = 0;
    for (const auto& p : paths) {
        std::string ext = std::filesystem::path(p).extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == ".kproj") {
            kinetik::Project loaded;
            std::string err;
            if (kinetik::LoadProject(p, &loaded, &err)) {
                ResetProjectState(app, std::move(loaded), true);
                for (auto& a : app.project.assets) {
                    QueueAssetBackgroundLoad(app, a);
                }
                if (!app.project.assets.empty()) app.sourceAssetId = app.project.assets.front().id;
                if (!app.project.sequence.videoTracks.empty() && !app.project.sequence.videoTracks[0].clips.empty()) {
                    app.SelectSingleClip(app.project.sequence.videoTracks[0].clips[0].id);
                    // Auto-expand animated Scale graph on load.
                    if (app.project.sequence.videoTracks[0].clips[0].transform.scaleX.animated) {
                        app.expandedGraphParam = "scaleX";
                    }
                }
                if (app.project.sequence.Duration() > kinetik::kTicksPerSecond * 30) {
                    app.requestTimelineFit = true;
                }
                app.SetToast("Opened " + app.project.name);
            } else {
                app.SetToast("Open failed: " + err);
            }
            continue;
        }

        kinetik::MediaAsset asset;
        std::string err;
        if (!kinetik::ProbeMediaFile(p, &asset, &err)) {
            app.SetToast("Import failed: " + err);
            continue;
        }
        asset.id = app.project.AllocId();
        asset.binId = app.selectedBinId;
        QueueAssetBackgroundLoad(app, asset);
        app.sourceAssetId = asset.id;
        app.project.assets.push_back(std::move(asset));
        ++imported;
    }
    if (imported > 0) {
        app.SetToast("Imported " + std::to_string(imported) + " file(s)");
    }
}

std::vector<std::string> ShowImportDialog(HWND hwnd) {
    std::vector<wchar_t> buf(32768, 0);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"Media & Projects\0*.mp4;*.mov;*.mkv;*.webm;*.avi;*.mp3;*.wav;*.flac;*.png;*.jpg;*.jpeg;*.bmp;*.kproj\0All Files\0*.*\0";
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = static_cast<DWORD>(buf.size());
    ofn.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) return {};

    std::vector<std::string> result;
    const wchar_t* p = buf.data();
    std::wstring first = p;
    p += first.size() + 1;
    if (*p == 0) {
        result.push_back(WideToUtf8(first));
    } else {
        while (*p != 0) {
            std::wstring name = p;
            result.push_back(WideToUtf8(first + L"\\" + name));
            p += name.size() + 1;
        }
    }
    return result;
}

std::string ShowSaveProjectDialog(HWND hwnd) {
    wchar_t buf[MAX_PATH] = L"project.kproj";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"Kinetik Project (*.kproj)\0*.kproj\0All Files\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"kproj";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) return {};
    return WideToUtf8(buf);
}

std::string ShowOpenProjectDialog(HWND hwnd) {
    wchar_t buf[MAX_PATH]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"Kinetik Project (*.kproj)\0*.kproj\0All Files\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) return {};
    return WideToUtf8(buf);
}

std::string ShowSaveBmpDialog(HWND hwnd) {
    wchar_t buf[MAX_PATH] = L"snapshot.bmp";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"Bitmap Image (*.bmp)\0*.bmp\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"bmp";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) return {};
    return WideToUtf8(buf);
}

// Default docked workspace layout
bool ProjectHasAnyClips(const kinetik::Project& proj) {
    for (const auto& t : proj.sequence.videoTracks) if (!t.clips.empty()) return true;
    for (const auto& t : proj.sequence.audioTracks) if (!t.clips.empty()) return true;
    return false;
}

void DrawEventsView(kinetik::ui::AppState& state) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 5.0f));
    static bool s_eventsVisible = true;
    const std::string evTitle = std::string("  Events") + (s_eventsVisible ? "      " : "  ") + "###Events";
    s_eventsVisible = ImGui::Begin(evTitle.c_str(), nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    if (!s_eventsVisible) {
        ImGui::End();
        ImGui::PopStyleVar();
        return;
    }

    ImGui::BeginChild("##EventsBody", ImVec2(0.0f, -24.0f), false);
    if (ImGui::BeginTable("##EventsTbl", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY)) {
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 62.0f);
        ImGui::TableSetupColumn("Date", ImGuiTableColumnFlags_WidthFixed, 126.0f);
        ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableHeadersRow();
        for (int i = static_cast<int>(state.eventLog.size()) - 1; i >= 0; --i) {
            const auto& ev = state.eventLog[static_cast<size_t>(i)];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImU32 tc = kinetik::ui::kColAccentBright;
            if (ev.type == "Warning") tc = kinetik::ui::kColRubberAmber;
            else if (ev.type == "Error") tc = kinetik::ui::kColRazorLine;
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(tc), "%s", ev.type.c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::TextDisabled("%s", ev.date.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(ev.details.c_str());
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();

    ImDrawList* fdl = ImGui::GetWindowDrawList();
    const ImVec2 fp = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##evClear", ImVec2(66.0f, 20.0f))) {
        state.eventLog.clear();
    }
    const bool clrHov = ImGui::IsItemHovered();
    if (clrHov) fdl->AddRectFilled(fp, ImVec2(fp.x + 66.0f, fp.y + 20.0f), kinetik::ui::kColBgHover, 2.0f);
    if (!kinetik::ui::DrawUiIcon(fdl, state.assets, kinetik::ui::UiIcon::Trash, ImVec2(fp.x + 10.0f, fp.y + 10.0f), 12.5f, clrHov ? kinetik::ui::kColTextBright : kinetik::ui::kColTextDim)) {
        kinetik::ui::icons::DrawTrash(fdl, ImVec2(fp.x + 10.0f, fp.y + 10.0f), 5.0f, clrHov ? kinetik::ui::kColTextBright : kinetik::ui::kColTextDim);
    }
    fdl->AddText(ImVec2(fp.x + 20.0f, fp.y + 3.0f), clrHov ? kinetik::ui::kColTextBright : kinetik::ui::kColTextDim, "Clear All");
    ImGui::SameLine(0.0f, 6.0f);
    if (ImGui::SmallButton("Refresh")) {
        // Table already binds directly to state.eventLog
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

void BuildDefaultDockLayout(ImGuiID dockId, ImVec2 dockSize) {
    ImGui::DockBuilderRemoveNode(dockId);
    ImGui::DockBuilderAddNode(dockId, ImGuiDockNodeFlags_DockSpace | ImGuiDockNodeFlags_NoWindowMenuButton);
    ImGui::DockBuilderSetNodeSize(dockId, dockSize);

    // Top 63% / Bottom 37%
    ImGuiID topId = 0, bottomId = 0;
    ImGui::DockBuilderSplitNode(dockId, ImGuiDir_Down, 0.37f, &bottomId, &topId);

    // Top row: Left 26% (Project | Effects | Effect Controls | Events) | Center 54% (Program) | Right 20% (Source)
    ImGuiID leftTopId = 0, topMidRightId = 0;
    ImGui::DockBuilderSplitNode(topId, ImGuiDir_Left, 0.26f, &leftTopId, &topMidRightId);

    ImGuiID rightTopId = 0, progId = 0;
    ImGui::DockBuilderSplitNode(topMidRightId, ImGuiDir_Right, 0.27f, &rightTopId, &progId);

    // Bottom row full-width: Tools (32px left) | Timeline (center) | Audio Meters (44px right)
    ImGuiID toolsId = 0, tlMetersId = 0;
    ImGui::DockBuilderSplitNode(bottomId, ImGuiDir_Left, 0.017f, &toolsId, &tlMetersId);

    ImGuiID metersId = 0, timelineId = 0;
    ImGui::DockBuilderSplitNode(tlMetersId, ImGuiDir_Right, 0.030f, &metersId, &timelineId);

    ImGui::DockBuilderDockWindow("###Project", leftTopId);
    ImGui::DockBuilderDockWindow("###Effects", leftTopId);
    ImGui::DockBuilderDockWindow("###EffectControls", leftTopId);
    ImGui::DockBuilderDockWindow("###Events", leftTopId);
    ImGui::DockBuilderDockWindow("###Program", progId);
    ImGui::DockBuilderDockWindow("###Source", rightTopId);
    ImGui::DockBuilderDockWindow("Tools", toolsId);
    ImGui::DockBuilderDockWindow("###Timeline", timelineId);
    ImGui::DockBuilderDockWindow("Audio Meters", metersId);
    ImGui::DockBuilderFinish(dockId);
}

void HandleShortcuts(kinetik::ui::AppState& app) {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || app.showKeyboardShortcutsModal || app.showExportDialog ||
        app.showSpeedDurationModal || app.showAudioGainModal || app.showSequenceSettingsModal ||
        app.showClipMismatchModal) {
        return;
    }

    using kinetik::ShortcutAction;
    using kinetik::ui::IsShortcutActionDown;
    using kinetik::ui::IsShortcutActionPressed;
    const auto& sm = app.shortcuts;

    // Application commands
    if (IsShortcutActionPressed(sm, ShortcutAction::ImportMedia)) app.requestImportDialog = true;
    if (IsShortcutActionPressed(sm, ShortcutAction::SaveProjectAs)) app.requestSaveAs = true;
    else if (IsShortcutActionPressed(sm, ShortcutAction::SaveProject)) {
        if (app.project.filePath.empty()) app.requestSaveAs = true;
        else app.requestSave = true;
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::OpenProject)) app.requestOpen = true;
    if (IsShortcutActionPressed(sm, ShortcutAction::ExportMedia)) app.showExportDialog = true;
    if (IsShortcutActionPressed(sm, ShortcutAction::KeyboardShortcuts)) {
        app.showKeyboardShortcutsModal = true;
        return;
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::Redo)) {
        if (app.history.Redo(app.project)) { app.MarkAudioDirty(); app.SetToast("Redo"); }
        return;
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::Undo)) {
        if (app.history.Undo(app.project)) { app.MarkAudioDirty(); app.SetToast("Undo"); }
        return;
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::Copy) && !app.selectedClipIds.empty()) {
        std::vector<kinetik::EntityId> ids(app.selectedClipIds.begin(), app.selectedClipIds.end());
        app.clipboard = kinetik::CopyClips(app.project, ids);
        app.SetToast("Copied clip(s)");
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::Paste) && !app.clipboard.Empty()) {
        app.history.PushSnapshot(app.project);
        const auto pasted = kinetik::PasteClips(app.project, app.clipboard, app.playhead);
        app.selectedClipIds.clear();
        for (auto id : pasted) app.selectedClipIds.insert(id);
        app.primarySelectedClipId = pasted.empty() ? 0 : pasted.front();
        app.MarkAudioDirty();
        app.SetToast("Pasted clip(s)");
    }

    // Timeline / Editing commands
    if (IsShortcutActionPressed(sm, ShortcutAction::AddEdit)) {
        app.history.PushSnapshot(app.project);
        if (kinetik::AddEditAtPlayhead(app.project, app.playhead)) {
            app.MarkAudioDirty();
            app.SetToast("Add Edit");
        } else {
            app.history.undoStack.pop_back();
        }
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::LinkUnlink) && !app.selectedClipIds.empty()) {
        std::vector<kinetik::EntityId> ids(app.selectedClipIds.begin(), app.selectedClipIds.end());
        app.history.PushSnapshot(app.project);
        if (kinetik::ToggleLinkClips(app.project, ids)) app.SetToast("Toggled Link");
        else app.history.undoStack.pop_back();
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::SpeedDuration) && app.primarySelectedClipId != 0) {
        kinetik::ui::OpenSpeedDurationModal(app, app.primarySelectedClipId);
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::ClearInOut)) {
        app.project.sequence.inPoint = -1;
        app.project.sequence.outPoint = -1;
        app.SetToast("Cleared In/Out");
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::ToggleClipEnable) && !app.selectedClipIds.empty()) {
        std::vector<kinetik::EntityId> ids(app.selectedClipIds.begin(), app.selectedClipIds.end());
        app.history.PushSnapshot(app.project);
        kinetik::ToggleDisableClips(app.project, ids);
        app.MarkAudioDirty();
        app.SetToast("Toggled Clip Enable");
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::ConstantPowerFade) && !app.selectedClipIds.empty()) {
        app.history.PushSnapshot(app.project);
        const kinetik::TickTime fLen = kinetik::FrameDurationTicks(app.project.sequence.fps) * 12;
        bool applied = false;
        for (kinetik::EntityId cid : app.selectedClipIds) {
            if (kinetik::Clip* c = app.project.sequence.FindClipById(cid)) {
                if (c->audio.fadeInTicks > 0 || c->audio.fadeOutTicks > 0) {
                    c->audio.fadeInTicks = 0; c->audio.fadeOutTicks = 0;
                } else {
                    const kinetik::TickTime half = std::max<kinetik::TickTime>(0, c->duration / 2);
                    c->audio.fadeInTicks = std::min(fLen, half);
                    c->audio.fadeOutTicks = std::min(fLen, half);
                    c->audio.constantPowerFade = true;
                }
                applied = true;
            }
        }
        if (applied) { app.MarkAudioDirty(); app.SetToast("Toggled Constant Power Fade"); }
        else app.history.undoStack.pop_back();
    }

    // Playback & transport
    if (IsShortcutActionPressed(sm, ShortcutAction::PlayPause)) app.TogglePlay();
    if (IsShortcutActionPressed(sm, ShortcutAction::GotoStart)) { app.playing = false; app.audioEngine.Pause(); app.SeekTo(0); }
    if (IsShortcutActionPressed(sm, ShortcutAction::GotoEnd)) { app.playing = false; app.audioEngine.Pause(); app.SeekTo(app.project.sequence.Duration()); }
    if (IsShortcutActionPressed(sm, ShortcutAction::MarkIn)) { app.project.sequence.inPoint = app.playhead; app.SetToast("Marked In"); }
    if (IsShortcutActionPressed(sm, ShortcutAction::MarkOut)) { app.project.sequence.outPoint = app.playhead; app.SetToast("Marked Out"); }
    if (IsShortcutActionPressed(sm, ShortcutAction::AddMarker)) {
        app.history.PushSnapshot(app.project);
        const bool added = kinetik::AddOrToggleMarker(app.project, app.playhead);
        app.SetToast(added ? "Added Marker" : "Removed Marker");
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::ToggleSnap)) {
        app.snapEnabled = !app.snapEnabled;
        app.SetToast(app.snapEnabled ? "Snap ON" : "Snap OFF");
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::AudioGain) && app.primarySelectedClipId != 0) {
        kinetik::ui::OpenAudioGainModal(app, app.primarySelectedClipId);
    }

    // Editing Tools
    if (IsShortcutActionPressed(sm, ShortcutAction::ToolSelect)) { app.tool = kinetik::ui::ToolMode::Select; app.SetToast("Selection Tool"); }
    if (IsShortcutActionPressed(sm, ShortcutAction::ToolTrackSelectForward)) { app.tool = kinetik::ui::ToolMode::TrackSelectForward; app.SetToast("Track Select Forward"); }
    if (IsShortcutActionPressed(sm, ShortcutAction::ToolRippleEdit)) { app.tool = kinetik::ui::ToolMode::RippleEdit; app.SetToast("Ripple Edit"); }
    if (IsShortcutActionPressed(sm, ShortcutAction::ToolRollingEdit)) { app.tool = kinetik::ui::ToolMode::RollingEdit; app.SetToast("Rolling Edit"); }
    if (IsShortcutActionPressed(sm, ShortcutAction::ToolRateStretch)) { app.tool = kinetik::ui::ToolMode::RateStretch; app.SetToast("Rate Stretch"); }
    if (IsShortcutActionPressed(sm, ShortcutAction::ToolRazor)) { app.tool = kinetik::ui::ToolMode::Razor; app.SetToast("Razor Tool"); }
    if (IsShortcutActionPressed(sm, ShortcutAction::ToolSlip)) { app.tool = kinetik::ui::ToolMode::Slip; app.SetToast("Slip Tool"); }
    if (IsShortcutActionPressed(sm, ShortcutAction::ToolHand)) { app.tool = kinetik::ui::ToolMode::Hand; app.SetToast("Hand Tool"); }
    if (IsShortcutActionPressed(sm, ShortcutAction::ToolZoom)) { app.tool = kinetik::ui::ToolMode::Zoom; app.SetToast("Zoom Tool"); }

    // J/K/L Shuttle with 1x/2x/4x/8x + K+J/K+L slow-mo and audio scrub
    const bool kHeld = IsShortcutActionDown(sm, ShortcutAction::ShuttleStop);
    if (IsShortcutActionPressed(sm, ShortcutAction::ShuttleLeft)) {
        if (kHeld) {
            app.shuttleSpeed = -0.5;
            app.lastPlayedSeqFrame = -1;
            app.playing = true; app.PublishAudioSnapshotIfDirty(); app.audioEngine.Play(app.playhead, app.shuttleSpeed);
            app.SetToast("Shuttle -0.5x", 0.9);
        } else {
            app.shuttleSpeed = (app.playing && app.shuttleSpeed < 0.0) ? std::max(-8.0, app.shuttleSpeed * 2.0) : -1.0;
            app.lastPlayedSeqFrame = -1;
            app.playing = true; app.PublishAudioSnapshotIfDirty(); app.audioEngine.Play(app.playhead, app.shuttleSpeed);
            app.SetToast("Shuttle " + std::to_string(static_cast<int>(app.shuttleSpeed)) + "x", 0.9);
        }
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::ShuttleStop) && app.playing) {
        app.TogglePlay();
        app.SetToast("Pause", 0.7);
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::ShuttleRight)) {
        if (kHeld) {
            app.shuttleSpeed = 0.5;
            app.lastPlayedSeqFrame = -1;
            app.playing = true; app.PublishAudioSnapshotIfDirty(); app.audioEngine.Play(app.playhead, app.shuttleSpeed);
            app.SetToast("Shuttle +0.5x", 0.9);
        } else {
            app.shuttleSpeed = (app.playing && app.shuttleSpeed > 0.0) ? std::min(8.0, app.shuttleSpeed * 2.0) : 1.0;
            app.lastPlayedSeqFrame = -1;
            app.playing = true; app.PublishAudioSnapshotIfDirty(); app.audioEngine.Play(app.playhead, app.shuttleSpeed);
            app.SetToast("Shuttle +" + std::to_string(static_cast<int>(app.shuttleSpeed)) + "x", 0.9);
        }
    }

    if (IsShortcutActionPressed(sm, ShortcutAction::StepBack5, true)) {
        app.playing = false; app.audioEngine.Pause();
        app.SeekTo(app.playhead - kinetik::FrameDurationTicks(app.project.sequence.fps) * 5, true);
    } else if (IsShortcutActionPressed(sm, ShortcutAction::StepBack, true)) {
        app.playing = false; app.audioEngine.Pause();
        app.SeekTo(app.playhead - kinetik::FrameDurationTicks(app.project.sequence.fps), true);
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::StepForward5, true)) {
        app.playing = false; app.audioEngine.Pause();
        app.SeekTo(app.playhead + kinetik::FrameDurationTicks(app.project.sequence.fps) * 5, true);
    } else if (IsShortcutActionPressed(sm, ShortcutAction::StepForward, true)) {
        app.playing = false; app.audioEngine.Pause();
        app.SeekTo(app.playhead + kinetik::FrameDurationTicks(app.project.sequence.fps), true);
    }

    // Ripple Trim
    if (IsShortcutActionPressed(sm, ShortcutAction::RippleTrimPrev)) {
        if (app.playing) { app.playing = false; app.audioEngine.Pause(); }
        app.history.PushSnapshot(app.project);
        kinetik::TickTime newPh = app.playhead;
        if (kinetik::RippleTrimPrev(app.project, app.playhead, &newPh)) {
            app.SeekTo(newPh); app.MarkAudioDirty(); app.SetToast("Ripple Trim Prev");
        } else app.history.undoStack.pop_back();
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::RippleTrimNext)) {
        app.history.PushSnapshot(app.project);
        if (kinetik::RippleTrimNext(app.project, app.playhead)) {
            app.MarkAudioDirty(); app.SetToast("Ripple Trim Next");
        } else app.history.undoStack.pop_back();
    }

    // Delete / Ripple Delete
    const bool rippleDel = IsShortcutActionPressed(sm, ShortcutAction::RippleDelete);
    const bool normalDel = !rippleDel && IsShortcutActionPressed(sm, ShortcutAction::DeleteSelected);
    if ((rippleDel || normalDel) && !app.selectedClipIds.empty()) {
        std::vector<kinetik::EntityId> ids(app.selectedClipIds.begin(), app.selectedClipIds.end());
        app.history.PushSnapshot(app.project);
        const bool ok = rippleDel ? kinetik::RippleDeleteClips(app.project, ids, app.linkedSelection)
                                  : kinetik::DeleteClips(app.project, ids, app.linkedSelection);
        if (ok) {
            app.selectedClipIds.clear(); app.primarySelectedClipId = 0;
            app.MarkAudioDirty(); app.SetToast(rippleDel ? "Ripple Delete" : "Delete");
        } else app.history.undoStack.pop_back();
    }
}

// Custom dock tab bar overlay: seamless #1D1D1D strip, dimmed inactive tabs,
// bright active tab, tab menu icon on active tab, and crisp #CCCCCC underline under active tab.
void RenderDockTabBars(kinetik::ui::AppState& app) {
    ImGuiContext& g = *GImGui;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const float fontSz = ImGui::GetFontSize();

    for (int i = 0; i < g.DockContext.Nodes.Data.Size; ++i) {
        ImGuiDockNode* node = static_cast<ImGuiDockNode*>(g.DockContext.Nodes.Data[i].val_p);
        if (!node || !node->IsVisible || !node->HostWindow || !node->TabBar) continue;
        if (node->IsHiddenTabBar() || node->IsNoTabBar()) continue;

        ImGuiTabBar* tb = node->TabBar;
        ImDrawList* dl = node->HostWindow->DrawList;
        const ImRect br = tb->BarRect;
        if (br.GetWidth() <= 1.0f || br.GetHeight() <= 1.0f) continue;

        dl->PushClipRect(br.Min, ImVec2(br.Max.x, br.Max.y + 2.0f), true);
        dl->AddRectFilled(br.Min, ImVec2(br.Max.x, br.Max.y + 1.0f), kinetik::ui::kColBgPanel);

        for (int t = 0; t < tb->Tabs.Size; ++t) {
            ImGuiTabItem& tab = tb->Tabs[t];
            if (tab.Flags & ImGuiTabItemFlags_Invisible) continue;

            const char* rawName = tab.Window ? tab.Window->Name : ImGui::TabBarGetTabName(tb, &tab);
            if (!rawName) continue;
            const char* endPtr = ImGui::FindRenderedTextEnd(rawName);
            std::string displayTitle(rawName, static_cast<size_t>(endPtr - rawName));
            while (!displayTitle.empty() && displayTitle.front() == ' ') displayTitle.erase(displayTitle.begin());
            while (!displayTitle.empty() && displayTitle.back() == ' ') displayTitle.pop_back();

            const bool isSel = (tab.ID == tb->SelectedTabId);
            const bool isHov = (g.HoveredId == tab.ID);
            const float tabX0 = br.Min.x + tab.Offset;
            const float tabX1 = tabX0 + tab.Width;
            const float textX = std::floor(tabX0 + 10.0f);
            const float textY = std::floor((br.Min.y + br.Max.y - fontSz) * 0.5f) - 1.0f;
            const ImU32 textCol = isSel ? IM_COL32(232, 232, 232, 255)
                                        : (isHov ? IM_COL32(216, 216, 216, 255) : IM_COL32(160, 160, 160, 255));

            const float clipRight = tabX1 - (isSel ? 22.0f : 4.0f);
            dl->PushClipRect(ImVec2(tabX0 + 4.0f, br.Min.y), ImVec2(std::max(tabX0 + 5.0f, clipRight), br.Max.y), true);
            dl->AddText(ImVec2(textX, textY), textCol, displayTitle.c_str());
            dl->PopClipRect();

            if (isSel) {
                const ImVec2 tsz = ImGui::CalcTextSize(displayTitle.c_str());
                const float maxTextW = std::max(0.0f, tabX1 - textX - 24.0f);
                const float visTextW = std::min(tsz.x, maxTextW);
                const float menuCx = std::min(tabX1 - 11.0f, textX + visTextW + 14.0f);
                const float menuCy = (br.Min.y + br.Max.y) * 0.5f - 1.0f;
                const bool menuHov = (mouse.x >= menuCx - 9.0f && mouse.x <= menuCx + 9.0f &&
                                      mouse.y >= br.Min.y && mouse.y <= br.Max.y);
                const ImU32 menuCol = menuHov ? IM_COL32(245, 245, 245, 255) : IM_COL32(184, 184, 184, 255);
                if (!kinetik::ui::DrawUiIcon(dl, app.assets, kinetik::ui::UiIcon::TabMenu,
                                                   ImVec2(menuCx, menuCy), 12.5f, menuCol)) {
                    for (int l = -1; l <= 1; ++l) {
                        const float ly = menuCy + l * 3.0f;
                        dl->AddLine(ImVec2(menuCx - 4.5f, ly), ImVec2(menuCx + 4.5f, ly), menuCol, 1.3f);
                    }
                }
                if (menuHov && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    if (tab.Window && std::strstr(tab.Window->Name, "###Project")) {
                        app.openProjectPanelMenu = true;
                    }
                }

                const float ulX0 = textX - 2.0f;
                const float ulX1 = std::min(tabX1 - 2.0f, menuCx + 8.0f);
                const float ulY = br.Max.y - 1.5f;
                dl->AddLine(ImVec2(ulX0, ulY), ImVec2(ulX1, ulY), IM_COL32(204, 204, 204, 255), 1.5f);
            }
        }
        dl->PopClipRect();
    }
}

LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) return true;
    switch (msg) {
    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED) return 0;
        g_resizeW = static_cast<UINT>(LOWORD(lParam));
        g_resizeH = static_cast<UINT>(HIWORD(lParam));
        return 0;
    case WM_DROPFILES: {
        HDROP hDrop = reinterpret_cast<HDROP>(wParam);
        const UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
        std::vector<std::string> paths;
        wchar_t buf[MAX_PATH]{};
        for (UINT i = 0; i < count; ++i) {
            if (DragQueryFileW(hDrop, i, buf, MAX_PATH)) paths.push_back(WideToUtf8(buf));
        }
        DragFinish(hDrop);
        if (g_app && !paths.empty()) ImportMediaPaths(*g_app, paths);
        return 0;
    }
    case WM_SYSCOMMAND:
        if ((wParam & 0xFFF0) == SC_KEYMENU) return 0;
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HICON hIconBig = static_cast<HICON>(LoadImageW(
        hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    HICON hIconSmall = static_cast<HICON>(LoadImageW(
        hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = hIconBig;
    wc.hIconSm = hIconSmall;
    wc.lpszClassName = L"KinetikNLEWindow";
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"Kinetik",
        WS_OVERLAPPEDWINDOW, 80, 60, 1680, 980,
        nullptr, nullptr, hInstance, nullptr);
    if (!hwnd) return 1;
    if (hIconBig) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hIconBig));
    if (hIconSmall) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hIconSmall));

    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(hwnd, 20, &darkMode, sizeof(darkMode));
    DragAcceptFiles(hwnd, TRUE);

    kinetik::GpuCompositor compositor;
    if (!compositor.Initialize(hwnd, 1680, 980)) {
        MessageBoxW(hwnd, L"Failed to initialize D3D11 compositor.", L"Kinetik", MB_ICONERROR);
        return 1;
    }
    g_comp = &compositor;

    kinetik::ui::AppState app;
    g_app = &app;
    {
        wchar_t exeBuf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exeBuf, MAX_PATH);
        const std::filesystem::path scPath = std::filesystem::path(exeBuf).parent_path() / "kinetik_shortcuts.json";
        app.shortcutsFilePath = scPath.string();
        app.shortcuts.LoadFromFile(app.shortcutsFilePath);
    }
    app.decoderPool.AttachD3D11Device(compositor.Device(), compositor.Context());
    app.assets.Initialize(compositor.Device());
    app.audioEngine.StartDevice();
    app.StartMediaLoaders();

    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        std::vector<std::string> cliPaths;
        for (int i = 1; i < argc; ++i) cliPaths.push_back(WideToUtf8(argv[i]));
        LocalFree(argv);
        if (!cliPaths.empty()) ImportMediaPaths(app, cliPaths);
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;

    const UINT dpi = GetDpiForWindow(hwnd);
    const float dpiScale = static_cast<float>(dpi) / 96.0f;
    const float fontPx = std::round(15.5f * dpiScale);
    static ImVector<ImWchar> s_glyphRanges;
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
    builder.AddText("\xe2\x89\xa1\xe2\x97\x87\xe2\x96\xb2\xe2\x96\xbc\xe2\x96\xb8\xe2\x99\xaa"); // ≡ ◇ ▲ ▼ ▸ ♪
    builder.BuildRanges(&s_glyphRanges);
    ImFontConfig fcfg;
    fcfg.OversampleH = 2;
    fcfg.OversampleV = 2;
    fcfg.PixelSnapH = true;
    fcfg.RasterizerMultiply = 1.18f;
    if (!app.assets.FontRegularPath().empty()) {
        io.Fonts->AddFontFromFileTTF(app.assets.FontRegularPath().c_str(), fontPx, &fcfg, s_glyphRanges.Data);
    } else {
        io.Fonts->AddFontDefault();
    }
    // Merge Segoe UI fallback glyphs for symbols missing from base font (≡ ◇ ▲ ▼ ▸ ♪)
    if (std::filesystem::exists("C:\\Windows\\Fonts\\segoeui.ttf")) {
        static ImVector<ImWchar> s_symRanges;
        ImFontGlyphRangesBuilder symBuilder;
        symBuilder.AddText("\xe2\x89\xa1\xe2\x97\x87\xe2\x96\xb2\xe2\x96\xbc\xe2\x96\xb8\xe2\x99\xaa");
        symBuilder.BuildRanges(&s_symRanges);
        ImFontConfig mergeCfg;
        mergeCfg.MergeMode = true;
        mergeCfg.OversampleH = 2;
        mergeCfg.OversampleV = 2;
        mergeCfg.PixelSnapH = true;
        mergeCfg.RasterizerMultiply = 1.18f;
        io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", fontPx, &mergeCfg, s_symRanges.Data);
    }
    if (!app.assets.FontBoldPath().empty()) {
        app.boldFont = io.Fonts->AddFontFromFileTTF(app.assets.FontBoldPath().c_str(), fontPx, &fcfg, s_glyphRanges.Data);
    }
    kinetik::ui::ApplyKinetikTheme(dpiScale);

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(compositor.Device(), compositor.Context());

    ShowWindow(hwnd, SW_SHOWMAXIMIZED);
    UpdateWindow(hwnd);

    bool firstLayout = true;
    bool running = true;
    auto lastTime = std::chrono::steady_clock::now();

    while (running) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) running = false;
        }
        if (!running) break;

        if (g_resizeW != 0 && g_resizeH != 0) {
            compositor.ResizeSwapChain(g_resizeW, g_resizeH);
            g_resizeW = g_resizeH = 0;
        }

        // Upload any freshly decoded thumbnails on the main D3D11 thread
        {
            std::deque<kinetik::ui::PendingThumbnail> ready;
            {
                std::lock_guard<std::mutex> lk(app.thumbMutex);
                ready.swap(app.pendingThumbs);
            }
            for (auto& pt : ready) {
                if (pt.frame) {
                    if (auto srv = compositor.CreateTextureFromFrame(*pt.frame)) {
                        app.thumbSrvs[pt.assetId] = std::move(srv);
                    }
                }
            }
        }

        const auto now = std::chrono::steady_clock::now();
        const double dtSec = std::chrono::duration<double>(now - lastTime).count();
        lastTime = now;
        if (app.toastTimer > 0.0) app.toastTimer = std::max(0.0, app.toastTimer - dtSec);
        if (app.voBannerTimer > 0.0) app.voBannerTimer = std::max(0.0, app.voBannerTimer - dtSec);
        if (app.droppedFrameFlashTimer > 0.0) app.droppedFrameFlashTimer = std::max(0.0, app.droppedFrameFlashTimer - dtSec);

        app.PublishAudioSnapshotIfDirty();
        if (app.playing) {
            app.playhead = app.audioEngine.GetPlaybackTicks();
            if (app.shuttleSpeed < 0.0 && app.playhead <= 0) {
                app.playing = false;
                app.audioEngine.Pause();
                app.playhead = 0;
            }
            const kinetik::TickTime seqEnd = app.project.sequence.Duration();
            if (seqEnd > 0 && app.playhead >= seqEnd) {
                if (app.loopPlayback) {
                    app.SeekTo(0);
                    app.audioEngine.Play(0, app.shuttleSpeed);
                } else {
                    app.playing = false;
                    app.audioEngine.Pause();
                    app.playhead = seqEnd;
                }
            }
        }

        // Deferred Win32 dialogs
        if (app.requestNewProject) {
            app.requestNewProject = false;
            ResetProjectState(app, kinetik::Project{}, false);
            app.SetToast("Created new project");
        }
        if (app.requestImportDialog) {
            app.requestImportDialog = false;
            auto files = ShowImportDialog(hwnd);
            if (!files.empty()) ImportMediaPaths(app, files);
        }
        if (app.requestOpen) {
            app.requestOpen = false;
            std::string p = ShowOpenProjectDialog(hwnd);
            if (!p.empty()) ImportMediaPaths(app, { p });
        }
        if (app.requestSaveAs) {
            app.requestSaveAs = false;
            std::string p = ShowSaveProjectDialog(hwnd);
            if (!p.empty()) {
                app.project.filePath = p;
                app.project.name = std::filesystem::path(p).stem().string();
                app.requestSave = true;
            }
        }
        if (app.requestSave) {
            app.requestSave = false;
            std::string err;
            if (!app.project.filePath.empty() && kinetik::SaveProject(app.project, app.project.filePath, &err)) {
                app.SetToast("Saved " + app.project.name);
            } else {
                app.SetToast("Save failed: " + err);
            }
        }
        if (app.requestSnapshot) {
            app.requestSnapshot = false;
            std::string bmpPath = ShowSaveBmpDialog(hwnd);
            if (!bmpPath.empty()) {
                std::vector<uint8_t> bgra;
                int32_t w = 0, h = 0;
                compositor.CompositeSequenceFrame(app.project, app.playhead, 1, app.decoderPool, true);
                if (compositor.ReadbackCurrentTarget(bgra, &w, &h) && kinetik::SaveBgraToBmp(bmpPath, bgra, w, h)) {
                    app.SetToast("Saved frame snapshot");
                } else {
                    app.SetToast("Snapshot export failed");
                }
            }
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        HandleShortcuts(app);

        // ---------- Top Menu Bar + Mode Header ----------
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        float menuH = 0.0f;

        if (ImGui::BeginMainMenuBar()) {
            auto sc = [&](kinetik::ShortcutAction a) -> const char* {
                static std::string s_buf[8];
                static int s_i = 0;
                s_buf[s_i] = app.shortcuts.PrimaryShortcutText(a);
                const char* r = s_buf[s_i].empty() ? nullptr : s_buf[s_i].c_str();
                s_i = (s_i + 1) & 7;
                return r;
            };
            menuH = ImGui::GetWindowSize().y;
            if (ImGui::BeginMenu("File")) {
                if (ImGui::MenuItem("New Project")) app.requestNewProject = true;
                if (ImGui::MenuItem("Open Project...", sc(kinetik::ShortcutAction::OpenProject))) app.requestOpen = true;
                if (ImGui::MenuItem("Save", sc(kinetik::ShortcutAction::SaveProject))) { if (app.project.filePath.empty()) app.requestSaveAs = true; else app.requestSave = true; }
                if (ImGui::MenuItem("Save As...", sc(kinetik::ShortcutAction::SaveProjectAs))) app.requestSaveAs = true;
                ImGui::Separator();
                if (ImGui::MenuItem("Import...", sc(kinetik::ShortcutAction::ImportMedia))) app.requestImportDialog = true;
                if (ImGui::MenuItem("Export Media...", sc(kinetik::ShortcutAction::ExportMedia))) app.showExportDialog = true;
                ImGui::Separator();
                if (ImGui::MenuItem("Exit")) running = false;
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Edit")) {
                if (ImGui::MenuItem("Undo", sc(kinetik::ShortcutAction::Undo), false, app.history.CanUndo())) { if (app.history.Undo(app.project)) app.MarkAudioDirty(); }
                if (ImGui::MenuItem("Redo", sc(kinetik::ShortcutAction::Redo), false, app.history.CanRedo())) { if (app.history.Redo(app.project)) app.MarkAudioDirty(); }
                ImGui::Separator();
                if (ImGui::MenuItem("Copy", sc(kinetik::ShortcutAction::Copy), false, !app.selectedClipIds.empty())) {
                    app.clipboard = kinetik::CopyClips(app.project, { app.selectedClipIds.begin(), app.selectedClipIds.end() });
                }
                if (ImGui::MenuItem("Paste", sc(kinetik::ShortcutAction::Paste), false, !app.clipboard.Empty())) {
                    app.history.PushSnapshot(app.project);
                    kinetik::PasteClips(app.project, app.clipboard, app.playhead);
                    app.MarkAudioDirty();
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Delete", sc(kinetik::ShortcutAction::DeleteSelected), false, !app.selectedClipIds.empty())) {
                    app.history.PushSnapshot(app.project);
                    kinetik::DeleteClips(app.project, { app.selectedClipIds.begin(), app.selectedClipIds.end() }, app.linkedSelection);
                    app.SelectSingleClip(0); app.MarkAudioDirty();
                }
                if (ImGui::MenuItem("Ripple Delete", sc(kinetik::ShortcutAction::RippleDelete), false, !app.selectedClipIds.empty())) {
                    app.history.PushSnapshot(app.project);
                    kinetik::RippleDeleteClips(app.project, { app.selectedClipIds.begin(), app.selectedClipIds.end() }, app.linkedSelection);
                    app.SelectSingleClip(0); app.MarkAudioDirty();
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Keyboard Shortcuts...", sc(kinetik::ShortcutAction::KeyboardShortcuts))) {
                    app.showKeyboardShortcutsModal = true;
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Clip")) {
                const bool hasClip = (app.primarySelectedClipId != 0);
                if (ImGui::MenuItem("Speed/Duration...", sc(kinetik::ShortcutAction::SpeedDuration), false, hasClip)) kinetik::ui::OpenSpeedDurationModal(app, app.primarySelectedClipId);
                if (ImGui::MenuItem("Audio Gain...", sc(kinetik::ShortcutAction::AudioGain), false, hasClip)) kinetik::ui::OpenAudioGainModal(app, app.primarySelectedClipId);
                ImGui::Separator();
                if (ImGui::MenuItem("Link / Unlink", sc(kinetik::ShortcutAction::LinkUnlink), false, hasClip)) {
                    app.history.PushSnapshot(app.project);
                    kinetik::ToggleLinkClips(app.project, { app.selectedClipIds.begin(), app.selectedClipIds.end() });
                }
                if (ImGui::MenuItem("Enable / Disable", sc(kinetik::ShortcutAction::ToggleClipEnable), false, hasClip)) {
                    app.history.PushSnapshot(app.project);
                    kinetik::ToggleDisableClips(app.project, { app.selectedClipIds.begin(), app.selectedClipIds.end() });
                    app.MarkAudioDirty();
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Sequence")) {
                if (ImGui::MenuItem("Sequence Settings...")) app.showSequenceSettingsModal = true;
                ImGui::Separator();
                if (ImGui::MenuItem("Add Edit at Playhead", sc(kinetik::ShortcutAction::AddEdit))) {
                    app.history.PushSnapshot(app.project);
                    if (kinetik::AddEditAtPlayhead(app.project, app.playhead)) app.MarkAudioDirty();
                }
                if (ImGui::MenuItem("Add Video Track")) { app.history.PushSnapshot(app.project); kinetik::AddTrack(app.project, kinetik::TrackType::Video); }
                if (ImGui::MenuItem("Add Audio Track")) { app.history.PushSnapshot(app.project); kinetik::AddTrack(app.project, kinetik::TrackType::Audio); }
                ImGui::Separator();
                if (ImGui::MenuItem("Clear In and Out", sc(kinetik::ShortcutAction::ClearInOut))) {
                    app.project.sequence.inPoint = -1;
                    app.project.sequence.outPoint = -1;
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Markers")) {
                if (ImGui::MenuItem("Add Marker", sc(kinetik::ShortcutAction::AddMarker))) { app.history.PushSnapshot(app.project); kinetik::AddOrToggleMarker(app.project, app.playhead); }
                if (ImGui::MenuItem("Clear All Markers")) { app.history.PushSnapshot(app.project); app.project.sequence.markers.clear(); }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Graphics and Titles")) {
                ImGui::MenuItem("New Text Layer (Coming Soon)", nullptr, false, false);
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("View")) {
                ImGui::MenuItem("Motion Direct Manipulation", nullptr, &app.showMotionOverlay);
                ImGui::MenuItem("Show Clip Keyframes", nullptr, &app.showClipKeyframes);
                ImGui::MenuItem("Audio Scrubbing", nullptr, &app.audioScrubbing);
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Window")) {
                if (ImGui::MenuItem("Reset Editing Workspace")) app.requestDockReset = true;
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Help")) {
                ImGui::MenuItem("Kinetik v1.1", nullptr, false, false);
                ImGui::EndMenu();
            }
            ImGui::EndMainMenuBar();
        }

        // Import | Edit v | Color | Export Mode Header Bar (#1D1D1D, 34px)
        const float modeBarH = 34.0f * dpiScale;
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x, vp->Pos.y + menuH));
        ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, modeBarH));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 5.0f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.114f, 0.114f, 0.114f, 1.0f)); // #1D1D1D
        ImGui::Begin("##ModeBar", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBringToFrontOnFocus);

        ImDrawList* mbDl = ImGui::GetWindowDrawList();
        const ImVec2 mbPos = ImGui::GetWindowPos();
        const float barCy = mbPos.y + modeBarH * 0.5f;
        // Kinetik app logo + Home SVG + mode pills
        if (!kinetik::ui::DrawUiIcon(mbDl, app.assets, kinetik::ui::UiIcon::AppLogo, ImVec2(mbPos.x + 17.0f, barCy), 19.0f * dpiScale)) {
            const ImVec2 l0(mbPos.x + 8.0f, barCy - 9.0f);
            const ImVec2 l1(mbPos.x + 26.0f, barCy + 9.0f);
            mbDl->AddRectFilled(l0, l1, IM_COL32(17, 22, 34, 255), 4.0f);
            mbDl->AddRect(l0, l1, IM_COL32(6, 108, 231, 255), 4.0f, 0, 1.2f);
            if (app.boldFont) ImGui::PushFont(app.boldFont);
            const ImVec2 kSz = ImGui::CalcTextSize("K");
            mbDl->AddText(ImVec2((l0.x + l1.x - kSz.x) * 0.5f, (l0.y + l1.y - kSz.y) * 0.5f), IM_COL32(255, 255, 255, 255), "K");
            if (app.boldFont) ImGui::PopFont();
        }
        if (!kinetik::ui::DrawUiIcon(mbDl, app.assets, kinetik::ui::UiIcon::Home, ImVec2(mbPos.x + 42.0f, barCy), 15.0f * dpiScale, kinetik::ui::kColText)) {
            kinetik::ui::icons::DrawHomeIcon(mbDl, ImVec2(mbPos.x + 42.0f, barCy), 7.5f, kinetik::ui::kColTextDim);
        }
        ImGui::SetCursorPos(ImVec2(60.0f, (modeBarH - ImGui::GetFrameHeight()) * 0.5f));

        auto modePill = [&](const char* lbl, int idx, bool withChevron, auto action) {
            const bool active = (app.workspaceTab == idx);
            ImGui::PushStyleColor(ImGuiCol_Text, active ? ImVec4(0.961f, 0.961f, 0.961f, 1.0f) : ImVec4(0.750f, 0.750f, 0.750f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 1.0f, 1.0f, 0.06f));
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            if (ImGui::SmallButton(lbl)) action();
            const ImVec2 p1 = ImGui::GetItemRectMax();
            if (withChevron) {
                const float cx = p1.x + 6.0f;
                const float cy = (p0.y + p1.y) * 0.5f + 1.0f;
                mbDl->AddLine(ImVec2(cx - 3.5f, cy - 1.5f), ImVec2(cx, cy + 2.0f), active ? kinetik::ui::kColTextBright : kinetik::ui::kColTextDim, 1.3f);
                mbDl->AddLine(ImVec2(cx, cy + 2.0f), ImVec2(cx + 3.5f, cy - 1.5f), active ? kinetik::ui::kColTextBright : kinetik::ui::kColTextDim, 1.3f);
            }
            if (active) {
                const float ulRight = withChevron ? (p1.x + 11.0f) : (p1.x - 2.0f);
                mbDl->AddLine(ImVec2(p0.x + 2.0f, mbPos.y + modeBarH - 2.0f), ImVec2(ulRight, mbPos.y + modeBarH - 2.0f), kinetik::ui::kColTextBright, 2.0f);
            }
            ImGui::PopStyleColor(3);
            ImGui::SameLine(0.0f, withChevron ? 22.0f : 16.0f);
        };
        modePill("Import", 0, false, [&]() { app.requestImportDialog = true; });
        modePill("Edit",   1, true,  [&]() { app.workspaceTab = 1; });
        modePill("Color",  3, false, [&]() { app.workspaceTab = 3; app.ecColorOpen = true; });
        modePill("Export", 2, false, [&]() { app.showExportDialog = true; });

        // Centered "<ProjectName> - Edited" in crisp #E8E8E8
        const std::string titleTxt = app.project.name + " - Edited";
        const ImVec2 tsz = ImGui::CalcTextSize(titleTxt.c_str());
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 12.0f, (vp->WorkSize.x - tsz.x) * 0.5f));
        ImGui::TextColored(ImVec4(0.910f, 0.910f, 0.910f, 1.0f), "%s", titleTxt.c_str());

        // Right-aligned chrome icon cluster
        const float rStart = vp->WorkSize.x - 224.0f;
        const ImU32 ic = kinetik::ui::kColText;
        const float isz = 15.5f * dpiScale;
        auto hdrIc = [&](kinetik::ui::UiIcon icon, float ox, auto fallback) {
            if (!kinetik::ui::DrawUiIcon(mbDl, app.assets, icon, ImVec2(mbPos.x + rStart + ox, barCy), isz, ic)) {
                fallback(mbDl, ImVec2(mbPos.x + rStart + ox, barCy), 6.5f, ic);
            }
        };
        hdrIc(kinetik::ui::UiIcon::QuickExport, 0.0f,   kinetik::ui::icons::DrawExportIcon);
        hdrIc(kinetik::ui::UiIcon::Workspaces,  28.0f,  kinetik::ui::icons::DrawWorkspacesIcon);
        hdrIc(kinetik::ui::UiIcon::CheckCircle, 56.0f,  kinetik::ui::icons::DrawCheckCircleIcon);
        hdrIc(kinetik::ui::UiIcon::Feedback,    84.0f,  kinetik::ui::icons::DrawSpeechIcon);
        hdrIc(kinetik::ui::UiIcon::Help,        112.0f, kinetik::ui::icons::DrawBulbIcon);
        hdrIc(kinetik::ui::UiIcon::Search,      140.0f, kinetik::ui::icons::DrawSearchIcon);
        if (!kinetik::ui::DrawUiIcon(mbDl, app.assets, kinetik::ui::UiIcon::Speaker, ImVec2(mbPos.x + rStart + 168.0f, barCy), isz, ic)) {
            kinetik::ui::icons::DrawSpeaker(mbDl, ImVec2(mbPos.x + rStart + 168.0f, barCy), 6.2f, ic, app.masterMuted);
        }
        hdrIc(kinetik::ui::UiIcon::Fullscreen,  196.0f, kinetik::ui::icons::DrawFullscreenIcon);

        mbDl->AddLine(ImVec2(mbPos.x, mbPos.y + modeBarH - 1.0f), ImVec2(mbPos.x + vp->WorkSize.x, mbPos.y + modeBarH - 1.0f), kinetik::ui::kColBgGutter, 2.0f);
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();

        // ---------- Main DockSpace (exact remaining viewport height + pure black splitters) ----------
        const float dockY = vp->Pos.y + menuH + modeBarH;
        const float dockH = std::max(100.0f, (vp->Pos.y + vp->Size.y) - dockY);
        const ImVec2 dockSize(vp->Size.x, dockH);
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x, dockY));
        ImGui::SetNextWindowSize(dockSize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
        // ImGui::DockNodeUpdate overrides ImGuiCol_Separator with ImGuiCol_Border when drawing dock splitters.
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
        ImGui::Begin("##DockHost", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus);

        const ImGuiID dockId = ImGui::GetID("KinetikWorkspaceDock");
        ImGui::DockSpace(dockId, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_NoWindowMenuButton);
        if (firstLayout || app.requestDockReset) {
            BuildDefaultDockLayout(dockId, dockSize);
            firstLayout = false;
            app.requestDockReset = false;
        }
        ImGui::End();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar();

        kinetik::ui::DrawProjectView(app);
        kinetik::ui::DrawEffectsView(app);
        kinetik::ui::DrawEffectControlsView(app);
        DrawEventsView(app);
        kinetik::ui::DrawMonitorView(app, compositor);
        kinetik::ui::DrawSourceMonitorView(app, compositor);
        kinetik::ui::DrawToolsView(app);
        kinetik::ui::DrawTimelineView(app);
        kinetik::ui::DrawMetersView(app, dtSec);
        kinetik::ui::DrawModals(app);
        kinetik::ui::DrawExportDialog(app, compositor);

        // Smart default tab focus: Empty -> Project + Source, Loaded -> Effect Controls + Source.
        const bool hasClips = ProjectHasAnyClips(app.project);
        if (app.startupFocusStep == 1) {
            ImGui::SetWindowFocus("###Source");
        } else if (app.startupFocusStep == 2) {
            ImGui::SetWindowFocus(hasClips ? "###EffectControls" : "###Project");
        }
        if (app.startupFocusStep < 4) ++app.startupFocusStep;

        RenderDockTabBars(app);
        ImGui::Render();
        ID3D11RenderTargetView* bb = compositor.BackBufferRtv();
        if (bb) {
            compositor.Context()->OMSetRenderTargets(1, &bb, nullptr);
            const float bg[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
            compositor.Context()->ClearRenderTargetView(bb, bg);
        }
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        compositor.Present(/*vsync=*/true);
    }

    app.JoinBackgroundJobs();
    app.audioEngine.StopDevice();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, hInstance);
    return 0;
}

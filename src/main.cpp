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
    app.savedUndoDepth = 0;
    app.timelineClosed = false;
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
                    app.SelectClipsWithLink(app.project.sequence.videoTracks[0].clips[0].id);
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
    s_eventsVisible = ImGui::Begin("Events###Events", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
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

    using kinetik::ui::Px;
    // Fixed-width rails stay the same size on any window; the rest splits proportionally.
    ImGuiID topId = 0, bottomId = 0;
    ImGui::DockBuilderSplitNode(dockId, ImGuiDir_Down, 0.4000f, &bottomId, &topId);

    // Top row: Effects | Effect Controls | Events | Project (26%) - Program - Source (25.5%)
    ImGuiID leftTopId = 0, topMidRightId = 0;
    ImGui::DockBuilderSplitNode(topId, ImGuiDir_Left, 0.2621f, &leftTopId, &topMidRightId);
    ImGuiID rightTopId = 0, progId = 0;
    ImGui::DockBuilderSplitNode(topMidRightId, ImGuiDir_Right, 0.3473f, &rightTopId, &progId);

    // Bottom row: Tools rail | Timeline | Audio Meters
    ImGuiID toolsId = 0, tlMetersId = 0;
    ImGui::DockBuilderSplitNode(bottomId, ImGuiDir_Left, Px(49.0f) / dockSize.x, &toolsId, &tlMetersId);
    ImGuiID metersId = 0, timelineId = 0;
    ImGui::DockBuilderSplitNode(tlMetersId, ImGuiDir_Right, Px(153.0f) / (dockSize.x - Px(53.0f)), &metersId, &timelineId);

    ImGui::DockBuilderDockWindow("###Effects", leftTopId);
    ImGui::DockBuilderDockWindow("###Inspector", leftTopId);
    ImGui::DockBuilderDockWindow("###Events", leftTopId);
    ImGui::DockBuilderDockWindow("###Project", leftTopId);
    ImGui::DockBuilderDockWindow("###Program", progId);
    ImGui::DockBuilderDockWindow("###Source", rightTopId);
    ImGui::DockBuilderDockWindow("Tools", toolsId);
    ImGui::DockBuilderDockWindow("###Timeline", timelineId);
    ImGui::DockBuilderDockWindow("Audio Meters", metersId);
    ImGui::DockBuilderFinish(dockId);
}

// Resizing the window scales every panel proportionally. Dear ImGui would otherwise take the whole change
// out of the central (Program) node. The Tools and Audio Meters rails keep their width.
void RescaleDockLayout(ImGuiID dockId, ImVec2 oldSize, ImVec2 newSize) {
    ImGuiDockNode* root = ImGui::DockBuilderGetNode(dockId);
    if (!root || !root->IsSplitNode() || oldSize.x < 1.0f || oldSize.y < 1.0f) return;
    const ImVec2 k(newSize.x / oldSize.x, newSize.y / oldSize.y);
    auto scale = [&](auto&& self, ImGuiDockNode* n) -> void {
        if (!n) return;
        n->SizeRef = ImVec2(n->Size.x * k.x, n->Size.y * k.y);
        self(self, n->ChildNodes[0]);
        self(self, n->ChildNodes[1]);
    };
    scale(scale, root);
    for (const char* name : { "Tools", "Audio Meters" }) {
        const ImGuiWindow* w = ImGui::FindWindowByName(name);
        ImGuiDockNode* n = w ? w->DockNode : nullptr;
        if (!n || !n->ParentNode || n->ParentNode->SplitAxis != ImGuiAxis_X || ImGui::DockNodeGetRootNode(n) != root) continue;
        ImGuiDockNode* parent = n->ParentNode;
        ImGuiDockNode* sibling = parent->ChildNodes[parent->ChildNodes[0] == n ? 1 : 0];
        n->SizeRef.x = n->Size.x;
        sibling->SizeRef.x = std::max(1.0f, parent->SizeRef.x - n->Size.x - ImGui::GetStyle().DockingSeparatorSize);
    }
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
    if (IsShortcutActionPressed(sm, ShortcutAction::Preferences)) {
        app.showPreferencesModal = true;
        return;
    }
    if (IsShortcutActionPressed(sm, ShortcutAction::NewTextLayer)) {
        app.history.PushSnapshot(app.project);
        const kinetik::EntityId tid = kinetik::AddTextClip(
            app.project, app.playhead, "New Text", -1,
            kinetik::SecondsToTicks(app.prefs.defaultStillDurationSec));
        app.sequenceActive = true;
        app.SelectSingleClip(tid);
        app.SetToast("Added Text Layer");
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
    if (IsShortcutActionPressed(sm, ShortcutAction::ToolType)) { app.tool = kinetik::ui::ToolMode::Type; app.SetToast("Type Tool"); }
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

// Custom dock tab strip: flat #1B1B1B, grey inactive tabs, panel menu icon beside the active tab, an
// underline only where a group holds several tabs, and the blue focus ring around the active panel.
void RenderDockTabBars(kinetik::ui::AppState& app) {
    using namespace kinetik::ui;
    ImGuiContext& g = *GImGui;
    const ImVec2 mouse = ImGui::GetIO().MousePos;

    for (int i = 0; i < g.DockContext.Nodes.Data.Size; ++i) {
        ImGuiDockNode* node = static_cast<ImGuiDockNode*>(g.DockContext.Nodes.Data[i].val_p);
        if (!node || !node->IsVisible || !node->HostWindow || node->IsSplitNode()) continue;

        ImDrawList* dl = node->HostWindow->DrawList;
        const bool hasTabs = node->TabBar && !node->IsHiddenTabBar() && !node->IsNoTabBar();
        if (hasTabs && node->TabBar->BarRect.GetWidth() > 1.0f) {
            ImGuiTabBar* tb = node->TabBar;
            const float x0 = node->Pos.x, x1 = node->Pos.x + node->Size.x;
            const float y0 = node->Pos.y, y1 = tb->BarRect.Max.y;
            const float cy = y0 + Px(12.0f);
            const bool stripHovered = g.HoveredWindow == node->HostWindow && g.OpenPopupStack.Size == 0;

            dl->PushClipRect(ImVec2(x0, y0), ImVec2(x1, y1 + 1.0f), false);
            dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1 + 1.0f), kColBgPanel);

            for (int t = 0; t < tb->Tabs.Size; ++t) {
                ImGuiTabItem& tab = tb->Tabs[t];
                if (tab.Flags & ImGuiTabItemFlags_Invisible) continue;
                const char* rawName = tab.Window ? tab.Window->Name : ImGui::TabBarGetTabName(tb, &tab);
                if (!rawName) continue;
                const std::string title(rawName, ImGui::FindRenderedTextEnd(rawName));
                const bool isSel = (tab.ID == tb->SelectedTabId);
                const bool isHov = (g.HoveredId == tab.ID);
                const bool isTimeline = std::strstr(rawName, "###Timeline") != nullptr;
                const float tabX0 = tb->BarRect.Min.x + tab.Offset - (tb->ScrollingAnim);
                float textX = std::round(tabX0 + Px(12.0f) - (tb->BarRect.Min.x - x0));

                if (isTimeline && title != "Timeline: (no sequences)") {
                    const ImVec2 cc(x0 + Px(13.5f), cy);
                    const bool closeHov = stripHovered && std::fabs(mouse.x - cc.x) <= Px(8.0f) && mouse.y >= y0 && mouse.y <= y1;
                    DrawUiIcon(dl, app.assets, UiIcon::Close, cc, Px(9.0f), closeHov ? kColTextBright : kColIcon);
                    if (closeHov && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                        app.timelineClosed = true;
                        app.SetToast("Closed sequence. Double-click it in Project to reopen", 2.4);
                    }
                    const ImVec2 sw(x0 + Px(26.0f), cy - Px(6.0f));
                    dl->AddRectFilled(sw, ImVec2(sw.x + Px(10.0f), sw.y + Px(10.0f)), kColSwatchGreen);
                    textX = x0 + Px(46.0f);
                }

                const ImU32 textCol = isSel ? kColText : (isHov ? kColText : kColTextDim);
                const ImVec2 tsz = DrawTextAt(dl, nullptr, kFontSmall, textX, cy, textCol, title.c_str());
                if (!isSel) continue;

                const float menuCx = textX + tsz.x + Px(15.0f);
                const bool menuHov = stripHovered && std::fabs(mouse.x - menuCx) <= Px(9.0f) && mouse.y >= y0 && mouse.y <= y1;
                DrawUiIcon(dl, app.assets, UiIcon::TabMenu, ImVec2(menuCx, cy), Px(11.0f), menuHov ? kColTextBright : kColIcon);
                if (menuHov && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    if (std::strstr(rawName, "###Project")) app.openProjectPanelMenu = true;
                    else if (isTimeline) app.openTimelinePanelMenu = true;
                    else if (std::strstr(rawName, "###Program")) app.openProgramPanelMenu = true;
                }
                if (tb->Tabs.Size > 1) {
                    const float uy = y1 - Px(2.0f);
                    dl->AddRectFilled(ImVec2(textX - 1.0f, uy), ImVec2(menuCx + Px(5.0f), uy + Px(2.0f)), IM_COL32(100, 100, 100, 255));
                }
            }
            dl->PopClipRect();
        }

        // Focus ring: the tab strip belongs to the host window, the body to the docked window.
        ImGuiWindow* body = node->VisibleWindow;
        if (body && g.NavWindow && g.NavWindow->RootWindow == body) {
            const ImVec2 r0(node->Pos.x, node->Pos.y);
            const ImVec2 r1(node->Pos.x + node->Size.x, node->Pos.y + node->Size.y);
            for (ImDrawList* fdl : { dl, body->DrawList }) {
                fdl->PushClipRect(r0, r1, false);
                fdl->AddRect(ImVec2(r0.x, r0.y), ImVec2(r1.x, r1.y), kColFocusRing);
                fdl->PopClipRect();
            }
        }
    }
}

void ToggleFullscreen(HWND hwnd) {
    static WINDOWPLACEMENT s_prev{ sizeof(WINDOWPLACEMENT) };
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    if (style & WS_OVERLAPPEDWINDOW) {
        MONITORINFO mi{ sizeof(mi) };
        if (!GetWindowPlacement(hwnd, &s_prev) || !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) return;
        SetWindowLongPtrW(hwnd, GWL_STYLE, style & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW));
        SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(hwnd, &s_prev);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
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
    const COLORREF captionCol = RGB(0, 0, 0), captionText = RGB(255, 255, 255);
    DwmSetWindowAttribute(hwnd, 35, &captionCol, sizeof(captionCol));   // DWMWA_CAPTION_COLOR (Windows 11)
    DwmSetWindowAttribute(hwnd, 36, &captionText, sizeof(captionText)); // DWMWA_TEXT_COLOR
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
        const std::filesystem::path exeDir = std::filesystem::path(exeBuf).parent_path();
        app.shortcutsFilePath = (exeDir / "kinetik_shortcuts.json").string();
        app.shortcuts.LoadFromFile(app.shortcutsFilePath);
        app.prefsFilePath = (exeDir / "kinetik_preferences.json").string();
        kinetik::LoadPreferencesFromFile(app.prefsFilePath, app.prefs);
        app.ApplyPreferences();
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
    kinetik::ui::g_uiScale = dpiScale;
    const float fontPx = kinetik::ui::FontPx(kinetik::ui::kFontUi);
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
    if (!app.assets.MenuFontPath().empty()) {
        app.menuFont = io.Fonts->AddFontFromFileTTF(app.assets.MenuFontPath().c_str(), kinetik::ui::FontPx(kinetik::ui::kFontMenu), &fcfg, s_glyphRanges.Data);
    }
    kinetik::ui::ApplyKinetikTheme(dpiScale, app.prefs.scrollbarSize, app.prefs.accentPreset);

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

        if (app.prefs.autoSaveEnabled && !app.project.filePath.empty()) {
            app.autoSaveAccumSec += dtSec;
            const double intervalSec = std::max(60.0, static_cast<double>(app.prefs.autoSaveIntervalMin) * 60.0);
            if (app.autoSaveAccumSec >= intervalSec) {
                app.autoSaveAccumSec = 0.0;
                const std::filesystem::path projPath(app.project.filePath);
                const std::filesystem::path autoDir = projPath.parent_path() / "Auto-Save";
                std::error_code ec;
                std::filesystem::create_directories(autoDir, ec);
                std::time_t t = std::time(nullptr);
                std::tm ltm{};
                localtime_s(&ltm, &t);
                char tsBuf[32];
                std::snprintf(tsBuf, sizeof(tsBuf), "_%04d%02d%02d_%02d%02d",
                              ltm.tm_year + 1900, ltm.tm_mon + 1, ltm.tm_mday, ltm.tm_hour, ltm.tm_min);
                const std::filesystem::path outPath = autoDir / (projPath.stem().string() + tsBuf + ".kproj");
                std::string err;
                if (kinetik::SaveProject(app.project, outPath.string(), &err)) {
                    app.SetToast("Auto-saved project", 1.8);
                }
            }
        }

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
                app.savedUndoDepth = app.history.undoStack.size();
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

        if (app.requestToggleFullscreen) {
            app.requestToggleFullscreen = false;
            ToggleFullscreen(hwnd);
        }
        {
            // Native title bar: "Kinetik - <project path> *"
            static std::string s_title;
            const std::string title = "Kinetik - " + (app.project.filePath.empty() ? app.project.name : app.project.filePath) +
                                      (app.HasUnsavedChanges() ? " *" : "");
            if (title != s_title) {
                s_title = title;
                const int n = MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, nullptr, 0);
                std::wstring w(static_cast<size_t>(std::max(1, n)), L'\0');
                MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, w.data(), n);
                SetWindowTextW(hwnd, w.c_str());
            }
        }

        // Menus use the native Windows menu face, with the access key underlined.
        if (app.menuFont) ImGui::PushFont(app.menuFont);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(kinetik::ui::Px(6.0f), kinetik::ui::Px(1.0f)));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(kinetik::ui::Px(7.0f), kinetik::ui::Px(4.0f)));
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 255, 255, 255));
        auto topMenu = [](const char* label) {
            const bool open = ImGui::BeginMenu(label);
            const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
            const char first[2] = { label[0], 0 };
            const float tx = std::round((r0.x + r1.x - ImGui::CalcTextSize(label).x) * 0.5f);
            const float uy = std::round((r0.y + r1.y + ImGui::GetFontSize()) * 0.5f) - 2.0f;
            if (!open) ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(tx, uy), ImVec2(tx + ImGui::CalcTextSize(first).x, uy + 1.0f), IM_COL32(255, 255, 255, 220));
            return open;
        };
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
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() - kinetik::ui::Px(4.5f));
            if (topMenu("File")) {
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
            if (topMenu("Edit")) {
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
                if (ImGui::MenuItem("Preferences...", sc(kinetik::ShortcutAction::Preferences))) {
                    app.showPreferencesModal = true;
                }
                ImGui::EndMenu();
            }
            if (topMenu("Clip")) {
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
            if (topMenu("Sequence")) {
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
            if (topMenu("Markers")) {
                if (ImGui::MenuItem("Add Marker", sc(kinetik::ShortcutAction::AddMarker))) { app.history.PushSnapshot(app.project); kinetik::AddOrToggleMarker(app.project, app.playhead); }
                if (ImGui::MenuItem("Clear All Markers")) { app.history.PushSnapshot(app.project); app.project.sequence.markers.clear(); }
                ImGui::EndMenu();
            }
            if (topMenu("Graphics and Titles")) {
                if (ImGui::MenuItem("New Text Layer", sc(kinetik::ShortcutAction::NewTextLayer))) {
                    app.history.PushSnapshot(app.project);
                    const kinetik::EntityId tid = kinetik::AddTextClip(
                        app.project, app.playhead, "New Text", -1,
                        kinetik::SecondsToTicks(app.prefs.defaultStillDurationSec));
                    app.sequenceActive = true;
                    app.SelectSingleClip(tid);
                    app.SetToast("Added Text Layer");
                }
                ImGui::EndMenu();
            }
            if (topMenu("View")) {
                ImGui::MenuItem("Motion Direct Manipulation", nullptr, &app.showMotionOverlay);
                ImGui::MenuItem("Show Clip Keyframes", nullptr, &app.showClipKeyframes);
                ImGui::MenuItem("Audio Scrubbing", nullptr, &app.audioScrubbing);
                ImGui::EndMenu();
            }
            if (topMenu("Window")) {
                if (ImGui::MenuItem("Reset Editing Workspace")) app.requestDockReset = true;
                ImGui::EndMenu();
            }
            if (topMenu("Help")) {
                ImGui::MenuItem("Kinetik v1.1", nullptr, false, false);
                ImGui::EndMenu();
            }
            ImGui::EndMainMenuBar();
        }
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        if (app.menuFont) ImGui::PopFont();

        // ---------- Home | Import | Edit v | Color | Export header bar ----------
        const float modeBarH = kinetik::ui::Px(34.0f);
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x, vp->Pos.y + menuH));
        ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, modeBarH));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, kinetik::ui::kColBgModeBar);
        ImGui::Begin("##ModeBar", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBringToFrontOnFocus);
        {
            using namespace kinetik::ui;
            ImDrawList* mbDl = ImGui::GetWindowDrawList();
            const ImVec2 mb = ImGui::GetWindowPos();
            const float mbW = vp->WorkSize.x;
            const float cy = mb.y + Px(17.0f);

            auto iconBtn = [&](const char* id, UiIcon icon, float cx, float size, const char* tip) {
                const float half = Px(15.0f);
                ImGui::SetCursorScreenPos(ImVec2(cx - half, mb.y + 1.0f));
                const bool clicked = ImGui::InvisibleButton(id, ImVec2(half * 2.0f, modeBarH - Px(4.0f)));
                const bool hov = ImGui::IsItemHovered();
                DrawUiIcon(mbDl, app.assets, icon, ImVec2(cx, cy - 1.0f), Px(size), hov ? kColTextBright : kColIcon);
                if (hov && app.prefs.showTooltips) ImGui::SetTooltip("%s", tip);
                return clicked;
            };
            if (iconBtn("##home", UiIcon::Home, mb.x + Px(39.0f), 19.0f, "Open Project")) app.requestOpen = true;

            auto modeTab = [&](const char* lbl, int idx, float ox, bool chevron) {
                const bool active = (app.workspaceTab == idx);
                const float x = mb.x + Px(ox);
                const ImVec2 tsz = TextSize(nullptr, kFontUi, lbl);
                const float w = tsz.x + (chevron ? Px(16.0f) : 0.0f);
                ImGui::SetCursorScreenPos(ImVec2(x - Px(6.0f), mb.y + 1.0f));
                const bool clicked = ImGui::InvisibleButton(lbl, ImVec2(w + Px(12.0f), modeBarH - Px(4.0f)));
                const ImU32 col = (active || ImGui::IsItemHovered()) ? kColTextBright : kColTextDim;
                DrawTextAt(mbDl, nullptr, kFontUi, x, cy, col, lbl);
                if (chevron) DrawUiIcon(mbDl, app.assets, UiIcon::ChevronDown, ImVec2(x + tsz.x + Px(12.0f), cy), Px(10.0f), col);
                if (active) mbDl->AddRectFilled(ImVec2(x, mb.y + Px(29.0f)), ImVec2(x + w, mb.y + Px(31.0f)), kColText);
                return clicked;
            };
            if (modeTab("Import", 0, 79.0f, false)) app.requestImportDialog = true;
            if (modeTab("Edit", 1, 142.0f, true)) app.workspaceTab = 1;
            if (modeTab("Color", 3, 203.0f, false)) { app.workspaceTab = 3; app.ecColorOpen = true; ImGui::SetWindowFocus("###Inspector"); }
            if (modeTab("Export", 2, 259.0f, false)) app.showExportDialog = true;

            const std::string titleTxt = app.project.name + (app.HasUnsavedChanges() ? " - Edited" : "");
            DrawTextAt(mbDl, nullptr, kFontUi, mb.x + mbW * 0.5f, cy, kColText, titleTxt.c_str(), 0.5f);

            // Right-aligned chrome icons (offsets from the right edge)
            const float rx = mb.x + mbW;
            if (iconBtn("##qexp", UiIcon::QuickExport, rx - Px(379.0f), 17.0f, "Export")) app.showExportDialog = true;
            if (iconBtn("##wksp", UiIcon::Workspaces, rx - Px(335.0f), 17.0f, "Workspaces")) ImGui::OpenPopup("##WorkspacesMenu");
            if (iconBtn("##flask", UiIcon::Flask, rx - Px(291.0f), 18.0f, "Preferences")) app.showPreferencesModal = true;
            if (iconBtn("##evts", UiIcon::Feedback, rx - Px(247.0f), 17.0f, "Events")) ImGui::SetWindowFocus("###Events");
            if (iconBtn("##srch", UiIcon::SearchSparkle, rx - Px(203.0f), 18.0f, "Search Effects")) ImGui::SetWindowFocus("###Effects");
            if (iconBtn("##mute", app.masterMuted ? UiIcon::AudioMute : UiIcon::Speaker, rx - Px(160.0f), 17.0f, "Mute Master Audio")) app.masterMuted = !app.masterMuted;
            DrawUiIcon(mbDl, app.assets, UiIcon::ToolFlyout, ImVec2(rx - Px(147.0f), cy + Px(9.0f)), Px(4.0f), kColIcon);
            if (iconBtn("##full", UiIcon::Fullscreen, rx - Px(115.0f), 17.0f, "Toggle Fullscreen")) app.requestToggleFullscreen = true;
            if (iconBtn("##keys", UiIcon::Help, rx - Px(72.0f), 18.0f, "Keyboard Shortcuts")) app.showKeyboardShortcutsModal = true;
            const ImVec2 logoC(rx - Px(26.0f), cy);
            mbDl->AddCircleFilled(logoC, Px(12.0f), IM_COL32(0, 0, 0, 255), 32);
            DrawUiIcon(mbDl, app.assets, UiIcon::AppLogo, logoC, Px(14.0f));

            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
            if (ImGui::BeginPopup("##WorkspacesMenu")) {
                if (ImGui::MenuItem("Editing", nullptr, app.workspaceTab == 1)) app.workspaceTab = 1;
                if (ImGui::MenuItem("Reset to Saved Layout")) app.requestDockReset = true;
                ImGui::EndPopup();
            }
            ImGui::PopStyleVar();

            mbDl->AddRectFilled(ImVec2(mb.x, mb.y + modeBarH - Px(2.0f)), ImVec2(rx, mb.y + modeBarH), kColBgGutter);
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);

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
        // The tab strip is laid out here: 24px high, small font, wide gaps between tab labels.
        ImGui::PushFont(nullptr, kinetik::ui::FontPx(kinetik::ui::kFontSmall));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(kinetik::ui::Px(18.0f), (kinetik::ui::Px(24.0f) - ImGui::GetFontSize()) * 0.5f));
        static ImVec2 s_lastDockSize(0.0f, 0.0f);
        if (dockH > 100.0f && (dockSize.x != s_lastDockSize.x || dockSize.y != s_lastDockSize.y)) {
            if (!firstLayout) RescaleDockLayout(dockId, s_lastDockSize, dockSize);
            s_lastDockSize = dockSize;
        }
        ImGui::DockSpace(dockId, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_NoWindowMenuButton);
        ImGui::PopStyleVar();
        ImGui::PopFont();
        if (firstLayout || app.requestDockReset) {
            BuildDefaultDockLayout(dockId, dockSize);
            firstLayout = false;
            app.requestDockReset = false;
            app.startupFocusStep = 0; // reselect the Project tab once the new layout is up
        }
        ImGui::End();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar();

        // Docked tabs follow submission order: Effects | Effect Controls | Events | Project
        kinetik::ui::DrawEffectsView(app);
        kinetik::ui::DrawEffectControlsView(app);
        DrawEventsView(app);
        kinetik::ui::DrawProjectView(app);
        kinetik::ui::DrawMonitorView(app, compositor);
        kinetik::ui::DrawSourceMonitorView(app, compositor);
        kinetik::ui::DrawToolsView(app);
        kinetik::ui::DrawTimelineView(app);
        kinetik::ui::DrawMetersView(app, dtSec);
        kinetik::ui::DrawModals(app);
        kinetik::ui::DrawExportDialog(app, compositor);

        // Start on the Project tab with the Timeline focused.
        const bool hasClips = ProjectHasAnyClips(app.project);
        if (app.startupFocusStep == 1) {
            ImGui::SetWindowFocus("###Project");
        } else if (app.startupFocusStep == 2) {
            ImGui::SetWindowFocus(hasClips ? "###Timeline" : "###Project");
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

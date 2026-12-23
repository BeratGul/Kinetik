#pragma once

#include <d3d11.h>
#include <imgui.h>
#include <wrl/client.h>

#include <array>
#include <cstddef>
#include <string>

namespace kinetik::ui {

enum class UiIcon : size_t {
    AppLogo = 0,
    Home,
    QuickExport,
    Workspaces,
    CheckCircle,
    Feedback,
    Help,
    Search,
    Speaker,
    Fullscreen,
    // Tools rail
    ToolSelect,
    ToolTrackSelect,
    ToolRipple,
    ToolRolling,
    ToolRateStretch,
    ToolRazor,
    ToolSlip,
    ToolPen,
    ToolShape,
    ToolHand,
    ToolType,
    ToolZoom,
    ToolFlyout,
    // Timeline toolbar & track headers
    Snap,
    LinkedSelection,
    AddMarker,
    Wrench,
    Insert,
    Overwrite,
    Lock,
    Unlock,
    SyncLock,
    SyncLockOff,
    EyeOn,
    EyeOff,
    Mic,
    AudioMute,
    AudioSolo,
    AudioVol,
    TabMenu,
    // Monitors
    MarkIn,
    MarkOut,
    GlobalFxMute,
    StepBack,
    Play,
    Pause,
    StepForward,
    Loop,
    Snapshot,
    Plus,
    // Project panel
    ListView,
    IconView,
    FreeformView,
    Folder,
    FolderBreadcrumb,
    SearchBin,
    SortUp,
    SortDown,
    SortOrder,
    ProjectWritable,
    AutomateToSeq,
    NewBin,
    Sequence,
    MediaAV,
    MediaVideo,
    MediaAudio,
    MediaStill,
    Trash,
    NewItem,
    // Effect Controls
    StopwatchOff,
    StopwatchOn,
    Reset,
    KeyPrev,
    KeyNext,
    KeyNav,
    KeyNavHollow,
    KeyLinear,
    KeyBezier,
    KeyAutoBezier,
    KeyHold,
    KeyEaseIn,
    KeyEaseOut,
    RangeArrow,
    FxIcon,
    FxIconOff,
    ChevronDown,
    ChevronRight,
    EcSourcePill,
    EcSeqPill,
    PlayAudio,
    OpenInPanel,
    Filter,
    SplitView,
    Count
};

struct IconTexture {
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    float width = 0.0f;
    float height = 0.0f;
};

class UiAssets {
public:
    bool Initialize(ID3D11Device* device);

    const IconTexture* GetIcon(UiIcon id) const noexcept {
        const size_t idx = static_cast<size_t>(id);
        if (idx >= icons_.size() || !icons_[idx].srv) return nullptr;
        return &icons_[idx];
    }

    const std::string& FontRegularPath() const noexcept { return fontRegularPath_; }
    const std::string& FontBoldPath() const noexcept { return fontBoldPath_; }
    int LoadedIconCount() const noexcept { return loadedCount_; }

private:
    std::array<IconTexture, static_cast<size_t>(UiIcon::Count)> icons_{};
    std::string fontRegularPath_;
    std::string fontBoldPath_;
    int loadedCount_ = 0;
};

// Draws a loaded icon texture centered at `center`, fit inside `boxSize` px.
// Returns false when no texture is loaded so callers use Kinetik's procedural vector icons.
bool DrawUiIcon(ImDrawList* dl, const UiAssets& assets, UiIcon id, ImVec2 center, float boxSize, ImU32 tint = IM_COL32_WHITE);

} // namespace kinetik::ui

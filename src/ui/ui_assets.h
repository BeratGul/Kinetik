#pragma once

#include <d3d11.h>
#include <imgui.h>
#include <wrl/client.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>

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
    Flask,
    SearchSparkle,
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
    ToolObjectMask,
    ToolGenerate,
    ToolFlyout,
    // Timeline toolbar & track headers
    NestSequence,
    Snap,
    LinkedSelection,
    CaptionTracks,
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
    MixCollapse,
    TabMenu,
    Close,
    // Monitors
    MarkIn,
    MarkOut,
    GotoIn,
    GotoOut,
    GlobalFxMute,
    StepBack,
    Play,
    Pause,
    StepForward,
    Loop,
    Snapshot,
    Plus,
    Rulers,
    Guides,
    PrevPage,
    NextPage,
    FilmStrip,
    Waveform,
    VideoAndAudio,
    SearchInSource,
    ProxyToggle,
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

class SvgRasterizer;

class UiAssets {
public:
    UiAssets();
    ~UiAssets();
    bool Initialize(ID3D11Device* device);

    // Returns the icon rasterized at exactly `px` pixels (SVGs are rendered once per size and cached).
    const IconTexture* GetIcon(UiIcon id, int px) const;

    const std::string& FontRegularPath() const noexcept { return fontRegularPath_; }
    const std::string& FontBoldPath() const noexcept { return fontBoldPath_; }
    const std::string& MenuFontPath() const noexcept { return fontMenuPath_; }

private:
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    std::unique_ptr<SvgRasterizer> svg_;
    IconTexture logo_;
    std::array<const char*, static_cast<size_t>(UiIcon::Count)> svgBodies_{};
    mutable std::unordered_map<uint32_t, IconTexture> iconCache_; // (icon << 16 | px) -> texture
    std::string fontRegularPath_;
    std::string fontBoldPath_;
    std::string fontMenuPath_;
};

// Draws a loaded icon texture centered at `center`, fit inside `boxSize` px.
// Returns false when no texture is loaded so callers use Kinetik's procedural vector icons.
bool DrawUiIcon(ImDrawList* dl, const UiAssets& assets, UiIcon id, ImVec2 center, float boxSize, ImU32 tint = IM_COL32_WHITE);

} // namespace kinetik::ui

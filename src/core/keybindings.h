#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace kinetik {

enum class ShortcutAction : uint8_t {
    // Application
    ImportMedia = 0,
    OpenProject,
    SaveProject,
    SaveProjectAs,
    ExportMedia,
    Undo,
    Redo,
    Copy,
    Paste,
    KeyboardShortcuts,
    Preferences,
    NewTextLayer,

    // Timeline / Editing
    AddEdit,
    LinkUnlink,
    SpeedDuration,
    ClearInOut,
    ToggleClipEnable,
    ConstantPowerFade,
    RippleDelete,
    DeleteSelected,
    PlayPause,
    RippleTrimPrev,
    RippleTrimNext,
    ShuttleLeft,
    ShuttleStop,
    ShuttleRight,
    MarkIn,
    MarkOut,
    AddMarker,
    ToggleSnap,
    AudioGain,
    GotoStart,
    GotoEnd,
    StepBack,
    StepForward,
    StepBack5,
    StepForward5,
    ZoomIn,
    ZoomOut,
    ZoomToFit,

    // Panel / Tools
    ToolSelect,
    ToolTrackSelectForward,
    ToolRippleEdit,
    ToolRollingEdit,
    ToolRateStretch,
    ToolRazor,
    ToolSlip,
    ToolHand,
    ToolZoom,
    ToolType,

    Count
};

struct KeyChord {
    std::string key; // canonical label: "A".."Z", "0".."9", "Space", "Del", "Left", "F1", etc.
    bool ctrl = false;
    bool shift = false;
    bool alt = false;

    bool Empty() const noexcept { return key.empty(); }
    std::string Format() const;
    bool operator==(const KeyChord& o) const noexcept;
    bool operator!=(const KeyChord& o) const noexcept { return !(*this == o); }
};

struct ShortcutCommand {
    ShortcutAction action = ShortcutAction::PlayPause;
    std::string id;
    std::string label;
    std::string scope;
    bool isApp = false;
    std::vector<KeyChord> bindings;
};

class ShortcutMap {
public:
    ShortcutMap();

    void LoadPreset(int presetIndex); // 0 = Kinetik Default, 1 = Kinetik Fast Edit
    int PresetIndex() const noexcept { return presetIndex_; }
    void SetPresetIndex(int idx) noexcept { presetIndex_ = idx; }

    const std::vector<ShortcutCommand>& Commands() const noexcept { return commands_; }
    ShortcutCommand* Find(ShortcutAction action);
    const ShortcutCommand* Find(ShortcutAction action) const;

    bool AddBinding(
        ShortcutAction action,
        const KeyChord& chord,
        bool replaceConflicts = true,
        std::vector<std::string>* outReplacedLabels = nullptr);
    bool RemoveBinding(ShortcutAction action, size_t bindingIdx);
    void ClearBindings(ShortcutAction action);

    std::string PrimaryShortcutText(ShortcutAction action) const;
    std::string AllShortcutsText(ShortcutAction action) const;

    bool SaveToFile(const std::string& path) const;
    bool LoadFromFile(const std::string& path);

    static std::string NormalizeKeyName(const std::string& raw);

private:
    void BuildBaseCatalog();

    int presetIndex_ = 0;
    std::vector<ShortcutCommand> commands_;
};

} // namespace kinetik

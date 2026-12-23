#include "core/keybindings.h"

#include <json.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <unordered_map>

namespace kinetik {

namespace {

std::string ToLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

} // namespace

std::string ShortcutMap::NormalizeKeyName(const std::string& raw) {
    if (raw.empty()) return {};
    if (raw.size() == 1) {
        const unsigned char c = static_cast<unsigned char>(raw[0]);
        if (std::isalpha(c)) return std::string(1, static_cast<char>(std::toupper(c)));
        return raw;
    }
    const std::string lo = ToLowerAscii(raw);
    if (lo == "space" || lo == "spacebar") return "Space";
    if (lo == "del" || lo == "delete") return "Del";
    if (lo == "backspace" || lo == "bs") return "Backspace";
    if (lo == "enter" || lo == "return") return "Enter";
    if (lo == "tab") return "Tab";
    if (lo == "home") return "Home";
    if (lo == "end") return "End";
    if (lo == "left" || lo == "leftarrow") return "Left";
    if (lo == "right" || lo == "rightarrow") return "Right";
    if (lo == "up" || lo == "uparrow") return "Up";
    if (lo == "down" || lo == "downarrow") return "Down";
    if (lo == "pgup" || lo == "pageup") return "PgUp";
    if (lo == "pgdn" || lo == "pagedown") return "PgDn";
    if (lo == "ins" || lo == "insert") return "Ins";
    if (lo == "esc" || lo == "escape") return "Esc";
    if (raw[0] == 'f' || raw[0] == 'F') {
        std::string up = raw;
        up[0] = 'F';
        return up;
    }
    return raw;
}

std::string KeyChord::Format() const {
    if (key.empty()) return {};
    std::string out;
    if (ctrl) out += "Ctrl+";
    if (shift) out += "Shift+";
    if (alt) out += "Alt+";
    out += key;
    return out;
}

bool KeyChord::operator==(const KeyChord& o) const noexcept {
    return ctrl == o.ctrl && shift == o.shift && alt == o.alt &&
           ShortcutMap::NormalizeKeyName(key) == ShortcutMap::NormalizeKeyName(o.key);
}

ShortcutMap::ShortcutMap() {
    BuildBaseCatalog();
    LoadPreset(0);
}

void ShortcutMap::BuildBaseCatalog() {
    commands_ = {
        // Application
        { ShortcutAction::ImportMedia,            "import_media",          "Import Media",           "Application", true,  {} },
        { ShortcutAction::OpenProject,            "open_project",          "Open Project",           "Application", true,  {} },
        { ShortcutAction::SaveProject,            "save_project",          "Save Project",           "Application", true,  {} },
        { ShortcutAction::SaveProjectAs,          "save_project_as",       "Save Project As",        "Application", true,  {} },
        { ShortcutAction::ExportMedia,            "export_media",          "Export Media",           "Application", true,  {} },
        { ShortcutAction::Undo,                   "undo",                  "Undo",                   "Application", true,  {} },
        { ShortcutAction::Redo,                   "redo",                  "Redo",                   "Application", true,  {} },
        { ShortcutAction::Copy,                   "copy",                  "Copy",                   "Application", true,  {} },
        { ShortcutAction::Paste,                  "paste",                 "Paste",                  "Application", true,  {} },
        { ShortcutAction::KeyboardShortcuts,      "keyboard_shortcuts",    "Keyboard Shortcuts",     "Application", true,  {} },
        { ShortcutAction::Preferences,            "preferences",           "Preferences",            "Application", true,  {} },
        { ShortcutAction::NewTextLayer,           "new_text_layer",        "New Text Layer",         "Application", true,  {} },

        // Timeline / Editing
        { ShortcutAction::AddEdit,                "add_edit",              "Add Edit at Playhead",   "Timeline",    false, {} },
        { ShortcutAction::LinkUnlink,             "link_unlink",           "Link / Unlink Clips",    "Timeline",    false, {} },
        { ShortcutAction::SpeedDuration,          "speed_duration",        "Clip Speed / Duration",  "Timeline",    false, {} },
        { ShortcutAction::ClearInOut,             "clear_in_out",          "Clear In and Out",       "Timeline",    false, {} },
        { ShortcutAction::ToggleClipEnable,       "toggle_clip_enable",    "Enable / Disable Clip",  "Timeline",    false, {} },
        { ShortcutAction::ConstantPowerFade,      "constant_power_fade",   "Toggle Audio Crossfade", "Timeline",    false, {} },
        { ShortcutAction::RippleDelete,           "ripple_delete",         "Ripple Delete",          "Timeline",    false, {} },
        { ShortcutAction::DeleteSelected,         "delete_selected",       "Delete Selected",        "Timeline",    false, {} },
        { ShortcutAction::PlayPause,              "play_pause",            "Play / Pause",           "Timeline",    false, {} },
        { ShortcutAction::RippleTrimPrev,         "ripple_trim_prev",      "Ripple Trim Previous",   "Timeline",    false, {} },
        { ShortcutAction::RippleTrimNext,         "ripple_trim_next",      "Ripple Trim Next",       "Timeline",    false, {} },
        { ShortcutAction::ShuttleLeft,            "shuttle_left",          "Shuttle Left",           "Timeline",    false, {} },
        { ShortcutAction::ShuttleStop,            "shuttle_stop",          "Shuttle Stop",           "Timeline",    false, {} },
        { ShortcutAction::ShuttleRight,           "shuttle_right",         "Shuttle Right",          "Timeline",    false, {} },
        { ShortcutAction::MarkIn,                 "mark_in",               "Mark In",                "Timeline",    false, {} },
        { ShortcutAction::MarkOut,                "mark_out",              "Mark Out",               "Timeline",    false, {} },
        { ShortcutAction::AddMarker,              "add_marker",            "Add Marker",             "Timeline",    false, {} },
        { ShortcutAction::ToggleSnap,             "toggle_snap",           "Toggle Snap",            "Timeline",    false, {} },
        { ShortcutAction::AudioGain,              "audio_gain",            "Audio Gain",             "Timeline",    false, {} },
        { ShortcutAction::GotoStart,              "goto_start",            "Go to Sequence Start",   "Timeline",    false, {} },
        { ShortcutAction::GotoEnd,                "goto_end",              "Go to Sequence End",     "Timeline",    false, {} },
        { ShortcutAction::StepBack,               "step_back",             "Step Back One Frame",    "Timeline",    false, {} },
        { ShortcutAction::StepForward,            "step_forward",          "Step Forward One Frame", "Timeline",    false, {} },
        { ShortcutAction::StepBack5,              "step_back_5",           "Step Back Five Frames",  "Timeline",    false, {} },
        { ShortcutAction::StepForward5,           "step_forward_5",        "Step Forward Five Frames","Timeline",   false, {} },
        { ShortcutAction::ZoomIn,                 "zoom_in",               "Zoom In Timeline",       "Timeline",    false, {} },
        { ShortcutAction::ZoomOut,                "zoom_out",              "Zoom Out Timeline",      "Timeline",    false, {} },
        { ShortcutAction::ZoomToFit,              "zoom_to_fit",           "Zoom to Sequence",       "Timeline",    false, {} },

        // Panel / Tools
        { ShortcutAction::ToolSelect,             "tool_select",           "Selection Tool",         "Panel",       false, {} },
        { ShortcutAction::ToolTrackSelectForward, "tool_track_select_fwd", "Track Select Forward",   "Panel",       false, {} },
        { ShortcutAction::ToolRippleEdit,         "tool_ripple_edit",      "Ripple Edit Tool",       "Panel",       false, {} },
        { ShortcutAction::ToolRollingEdit,        "tool_rolling_edit",     "Rolling Edit Tool",      "Panel",       false, {} },
        { ShortcutAction::ToolRateStretch,        "tool_rate_stretch",     "Rate Stretch Tool",      "Panel",       false, {} },
        { ShortcutAction::ToolRazor,              "tool_razor",            "Razor Tool",             "Panel",       false, {} },
        { ShortcutAction::ToolSlip,               "tool_slip",             "Slip Tool",              "Panel",       false, {} },
        { ShortcutAction::ToolHand,               "tool_hand",             "Hand Tool",              "Panel",       false, {} },
        { ShortcutAction::ToolZoom,               "tool_zoom",             "Zoom Tool",              "Panel",       false, {} },
        { ShortcutAction::ToolType,               "tool_type",             "Type Tool",              "Panel",       false, {} },
    };
}

void ShortcutMap::LoadPreset(int presetIndex) {
    for (auto& c : commands_) c.bindings.clear();
    auto set = [&](ShortcutAction a, std::initializer_list<KeyChord> list) {
        if (ShortcutCommand* cmd = Find(a)) cmd->bindings.assign(list.begin(), list.end());
    };

    // Shared application defaults
    set(ShortcutAction::ImportMedia,       { { "I", true, false, false } });
    set(ShortcutAction::OpenProject,       { { "O", true, false, false } });
    set(ShortcutAction::SaveProject,       { { "S", true, false, false } });
    set(ShortcutAction::SaveProjectAs,     { { "S", true, true,  false } });
    set(ShortcutAction::ExportMedia,       { { "M", true, false, false } });
    set(ShortcutAction::Undo,              { { "Z", true, false, false } });
    set(ShortcutAction::Redo,              { { "Z", true, true,  false } });
    set(ShortcutAction::Copy,              { { "C", true, false, false } });
    set(ShortcutAction::Paste,             { { "V", true, false, false } });
    set(ShortcutAction::KeyboardShortcuts, { { "K", true, false, true  } });
    set(ShortcutAction::Preferences,       { { ",", true, false, false } });
    set(ShortcutAction::NewTextLayer,      { { "T", true, false, false } });

    // Shared timeline defaults
    set(ShortcutAction::LinkUnlink,       { { "L", true, false, false } });
    set(ShortcutAction::SpeedDuration,    { { "R", true, false, false } });
    set(ShortcutAction::ClearInOut,       { { "X", false, false, true } });
    set(ShortcutAction::PlayPause,        { { "Space" } });
    set(ShortcutAction::RippleTrimPrev,   { { "Q" } });
    set(ShortcutAction::RippleTrimNext,   { { "W" } });
    set(ShortcutAction::ShuttleLeft,      { { "J" } });
    set(ShortcutAction::ShuttleStop,      { { "K" } });
    set(ShortcutAction::ShuttleRight,     { { "L" } });
    set(ShortcutAction::MarkIn,           { { "I" } });
    set(ShortcutAction::MarkOut,          { { "O" } });
    set(ShortcutAction::AddMarker,        { { "M" } });
    set(ShortcutAction::AudioGain,        { { "G" } });
    set(ShortcutAction::GotoStart,        { { "Home" } });
    set(ShortcutAction::GotoEnd,          { { "End" } });
    set(ShortcutAction::StepBack,         { { "Left" } });
    set(ShortcutAction::StepForward,      { { "Right" } });
    set(ShortcutAction::StepBack5,        { { "Left",  false, true, false } });
    set(ShortcutAction::StepForward5,     { { "Right", false, true, false } });
    set(ShortcutAction::ZoomIn,           { { "=" } });
    set(ShortcutAction::ZoomOut,          { { "-" } });
    set(ShortcutAction::ZoomToFit,        { { "\\" } });

    if (presetIndex == 1) {
        // Kinetik Fast Edit (one-hand left-keyboard rapid cutting preset)
        set(ShortcutAction::AddEdit,                { { "E" }, { "K", true, false, false } });
        set(ShortcutAction::ToggleClipEnable,       { { "E", false, true, false } });
        set(ShortcutAction::RippleDelete,           { { "D" }, { "Del", false, true, false } });
        set(ShortcutAction::DeleteSelected,         { { "Del" }, { "Backspace" } });
        set(ShortcutAction::ConstantPowerFade,      { { "F" }, { "D", false, true, false } });
        set(ShortcutAction::ToggleSnap,             { { "S", false, true, false } });
        set(ShortcutAction::ToolSelect,             { { "S" }, { "V" } });
        set(ShortcutAction::ToolTrackSelectForward, { { "A" } });
        set(ShortcutAction::ToolRippleEdit,         { { "B" } });
        set(ShortcutAction::ToolRollingEdit,        { { "N" } });
        set(ShortcutAction::ToolRateStretch,        { { "R" } });
        set(ShortcutAction::ToolRazor,              { { "C" } });
        set(ShortcutAction::ToolSlip,               { { "Y" } });
        set(ShortcutAction::ToolHand,               { { "H" } });
        set(ShortcutAction::ToolZoom,               { { "Z" } });
        set(ShortcutAction::ToolType,               { { "T" } });
        presetIndex_ = 1;
    } else {
        // Kinetik Default
        set(ShortcutAction::AddEdit,                { { "K", true, false, false } });
        set(ShortcutAction::ToggleClipEnable,       { { "E", false, true, false } });
        set(ShortcutAction::ConstantPowerFade,      { { "D", false, true, false } });
        set(ShortcutAction::RippleDelete,           { { "Del", false, true, false }, { "Backspace", false, true, false } });
        set(ShortcutAction::DeleteSelected,         { { "Del" }, { "Backspace" } });
        set(ShortcutAction::ToggleSnap,             { { "S" } });
        set(ShortcutAction::ToolSelect,             { { "V" } });
        set(ShortcutAction::ToolTrackSelectForward, { { "A" } });
        set(ShortcutAction::ToolRippleEdit,         { { "B" } });
        set(ShortcutAction::ToolRollingEdit,        { { "N" } });
        set(ShortcutAction::ToolRateStretch,        { { "R" } });
        set(ShortcutAction::ToolRazor,              { { "C" } });
        set(ShortcutAction::ToolSlip,               { { "Y" } });
        set(ShortcutAction::ToolHand,               { { "H" } });
        set(ShortcutAction::ToolZoom,               { { "Z" } });
        set(ShortcutAction::ToolType,               { { "T" } });
        presetIndex_ = 0;
    }
}

ShortcutCommand* ShortcutMap::Find(ShortcutAction action) {
    for (auto& c : commands_) {
        if (c.action == action) return &c;
    }
    return nullptr;
}

const ShortcutCommand* ShortcutMap::Find(ShortcutAction action) const {
    for (const auto& c : commands_) {
        if (c.action == action) return &c;
    }
    return nullptr;
}

bool ShortcutMap::AddBinding(
    ShortcutAction action,
    const KeyChord& rawChord,
    bool replaceConflicts,
    std::vector<std::string>* outReplacedLabels)
{
    if (outReplacedLabels) outReplacedLabels->clear();
    if (rawChord.key.empty()) return false;
    KeyChord chord = rawChord;
    chord.key = NormalizeKeyName(chord.key);

    ShortcutCommand* target = Find(action);
    if (!target) return false;

    for (const auto& b : target->bindings) {
        if (b == chord) return false; // already bound here
    }

    if (replaceConflicts) {
        for (auto& other : commands_) {
            if (other.action == action) continue;
            for (auto it = other.bindings.begin(); it != other.bindings.end();) {
                if (*it == chord) {
                    if (outReplacedLabels) outReplacedLabels->push_back(other.label);
                    it = other.bindings.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }

    target->bindings.push_back(std::move(chord));
    presetIndex_ = 2; // Custom
    return true;
}

bool ShortcutMap::RemoveBinding(ShortcutAction action, size_t bindingIdx) {
    ShortcutCommand* cmd = Find(action);
    if (!cmd || bindingIdx >= cmd->bindings.size()) return false;
    cmd->bindings.erase(cmd->bindings.begin() + static_cast<std::ptrdiff_t>(bindingIdx));
    presetIndex_ = 2; // Custom
    return true;
}

void ShortcutMap::ClearBindings(ShortcutAction action) {
    ShortcutCommand* cmd = Find(action);
    if (!cmd || cmd->bindings.empty()) return;
    cmd->bindings.clear();
    presetIndex_ = 2; // Custom
}

std::string ShortcutMap::PrimaryShortcutText(ShortcutAction action) const {
    const ShortcutCommand* cmd = Find(action);
    if (!cmd || cmd->bindings.empty()) return {};
    return cmd->bindings.front().Format();
}

std::string ShortcutMap::AllShortcutsText(ShortcutAction action) const {
    const ShortcutCommand* cmd = Find(action);
    if (!cmd || cmd->bindings.empty()) return {};
    std::string out;
    for (size_t i = 0; i < cmd->bindings.size(); ++i) {
        if (i > 0) out += ", ";
        out += cmd->bindings[i].Format();
    }
    return out;
}

bool ShortcutMap::SaveToFile(const std::string& path) const {
    if (path.empty()) return false;
    nlohmann::json j;
    j["version"] = 1;
    j["presetIndex"] = presetIndex_;
    nlohmann::json bMap = nlohmann::json::object();
    for (const auto& cmd : commands_) {
        nlohmann::json arr = nlohmann::json::array();
        for (const auto& b : cmd.bindings) {
            arr.push_back({
                { "key",   b.key },
                { "ctrl",  b.ctrl },
                { "shift", b.shift },
                { "alt",   b.alt }
            });
        }
        bMap[cmd.id] = std::move(arr);
    }
    j["bindings"] = std::move(bMap);

    std::error_code ec;
    const auto parent = std::filesystem::path(path).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);

    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;
    ofs << j.dump(2);
    return ofs.good();
}

bool ShortcutMap::LoadFromFile(const std::string& path) {
    if (path.empty() || !std::filesystem::exists(path)) return false;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return false;

    nlohmann::json j;
    try {
        ifs >> j;
    } catch (...) {
        return false;
    }
    if (!j.is_object() || !j.contains("bindings") || !j["bindings"].is_object()) return false;

    std::unordered_map<std::string, ShortcutCommand*> byId;
    for (auto& cmd : commands_) byId[cmd.id] = &cmd;

    const auto& bMap = j["bindings"];
    for (auto it = bMap.begin(); it != bMap.end(); ++it) {
        auto cit = byId.find(it.key());
        if (cit == byId.end() || !it.value().is_array()) continue;
        std::vector<KeyChord> loaded;
        for (const auto& item : it.value()) {
            if (!item.is_object() || !item.contains("key") || !item["key"].is_string()) continue;
            KeyChord kc;
            kc.key = NormalizeKeyName(item["key"].get<std::string>());
            if (kc.key.empty()) continue;
            kc.ctrl = item.value("ctrl", false);
            kc.shift = item.value("shift", false);
            kc.alt = item.value("alt", false);
            loaded.push_back(std::move(kc));
        }
        // Preserve explicitly empty arrays [] so removed shortcuts stay removed across restarts.
        cit->second->bindings = std::move(loaded);
    }

    presetIndex_ = j.value("presetIndex", 2);
    return true;
}

} // namespace kinetik

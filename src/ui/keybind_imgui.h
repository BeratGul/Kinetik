#pragma once

#include "core/keybindings.h"

#include <imgui.h>
#include <string>

namespace kinetik::ui {

struct KeyNameMapping {
    const char* name;
    ImGuiKey key;
};

inline const KeyNameMapping* GetBindableKeyTable(size_t& outCount) {
    static const KeyNameMapping kTable[] = {
        { "A", ImGuiKey_A }, { "B", ImGuiKey_B }, { "C", ImGuiKey_C }, { "D", ImGuiKey_D },
        { "E", ImGuiKey_E }, { "F", ImGuiKey_F }, { "G", ImGuiKey_G }, { "H", ImGuiKey_H },
        { "I", ImGuiKey_I }, { "J", ImGuiKey_J }, { "K", ImGuiKey_K }, { "L", ImGuiKey_L },
        { "M", ImGuiKey_M }, { "N", ImGuiKey_N }, { "O", ImGuiKey_O }, { "P", ImGuiKey_P },
        { "Q", ImGuiKey_Q }, { "R", ImGuiKey_R }, { "S", ImGuiKey_S }, { "T", ImGuiKey_T },
        { "U", ImGuiKey_U }, { "V", ImGuiKey_V }, { "W", ImGuiKey_W }, { "X", ImGuiKey_X },
        { "Y", ImGuiKey_Y }, { "Z", ImGuiKey_Z },
        { "0", ImGuiKey_0 }, { "1", ImGuiKey_1 }, { "2", ImGuiKey_2 }, { "3", ImGuiKey_3 },
        { "4", ImGuiKey_4 }, { "5", ImGuiKey_5 }, { "6", ImGuiKey_6 }, { "7", ImGuiKey_7 },
        { "8", ImGuiKey_8 }, { "9", ImGuiKey_9 },
        { "F1", ImGuiKey_F1 }, { "F2", ImGuiKey_F2 }, { "F3", ImGuiKey_F3 }, { "F4", ImGuiKey_F4 },
        { "F5", ImGuiKey_F5 }, { "F6", ImGuiKey_F6 }, { "F7", ImGuiKey_F7 }, { "F8", ImGuiKey_F8 },
        { "F9", ImGuiKey_F9 }, { "F10", ImGuiKey_F10 }, { "F11", ImGuiKey_F11 }, { "F12", ImGuiKey_F12 },
        { "Space", ImGuiKey_Space },
        { "Enter", ImGuiKey_Enter },
        { "Tab", ImGuiKey_Tab },
        { "Backspace", ImGuiKey_Backspace },
        { "Del", ImGuiKey_Delete },
        { "Ins", ImGuiKey_Insert },
        { "Home", ImGuiKey_Home },
        { "End", ImGuiKey_End },
        { "PgUp", ImGuiKey_PageUp },
        { "PgDn", ImGuiKey_PageDown },
        { "Left", ImGuiKey_LeftArrow },
        { "Right", ImGuiKey_RightArrow },
        { "Up", ImGuiKey_UpArrow },
        { "Down", ImGuiKey_DownArrow },
        { "`", ImGuiKey_GraveAccent },
        { "-", ImGuiKey_Minus },
        { "=", ImGuiKey_Equal },
        { "[", ImGuiKey_LeftBracket },
        { "]", ImGuiKey_RightBracket },
        { "\\", ImGuiKey_Backslash },
        { ";", ImGuiKey_Semicolon },
        { "'", ImGuiKey_Apostrophe },
        { ",", ImGuiKey_Comma },
        { ".", ImGuiKey_Period },
        { "/", ImGuiKey_Slash },
    };
    outCount = sizeof(kTable) / sizeof(kTable[0]);
    return kTable;
}

inline ImGuiKey KeyNameToImGuiKey(const std::string& rawName) {
    const std::string norm = ShortcutMap::NormalizeKeyName(rawName);
    size_t n = 0;
    const auto* tbl = GetBindableKeyTable(n);
    for (size_t i = 0; i < n; ++i) {
        if (norm == tbl[i].name) return tbl[i].key;
    }
    return ImGuiKey_None;
}

inline std::string ImGuiKeyToKeyName(ImGuiKey key) {
    size_t n = 0;
    const auto* tbl = GetBindableKeyTable(n);
    for (size_t i = 0; i < n; ++i) {
        if (tbl[i].key == key) return tbl[i].name;
    }
    return {};
}

inline bool IsShortcutActionPressed(const ShortcutMap& map, ShortcutAction action, bool repeat = false) {
    const ShortcutCommand* cmd = map.Find(action);
    if (!cmd || cmd->bindings.empty()) return false;
    const ImGuiIO& io = ImGui::GetIO();
    for (const auto& b : cmd->bindings) {
        if (io.KeyCtrl != b.ctrl || io.KeyShift != b.shift || io.KeyAlt != b.alt) continue;
        const ImGuiKey imKey = KeyNameToImGuiKey(b.key);
        if (imKey != ImGuiKey_None && ImGui::IsKeyPressed(imKey, repeat)) return true;
        if (b.key == "=" && ImGui::IsKeyPressed(ImGuiKey_KeypadAdd, repeat)) return true;
        if (b.key == "-" && ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract, repeat)) return true;
    }
    return false;
}

inline bool IsShortcutActionDown(const ShortcutMap& map, ShortcutAction action) {
    const ShortcutCommand* cmd = map.Find(action);
    if (!cmd || cmd->bindings.empty()) return false;
    for (const auto& b : cmd->bindings) {
        const ImGuiKey imKey = KeyNameToImGuiKey(b.key);
        if (imKey != ImGuiKey_None && ImGui::IsKeyDown(imKey)) return true;
    }
    return false;
}

inline bool CaptureNextKeyChord(KeyChord* outChord, bool* outCancelled) {
    if (outCancelled) *outCancelled = false;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        if (outCancelled) *outCancelled = true;
        return false;
    }
    const ImGuiIO& io = ImGui::GetIO();
    size_t n = 0;
    const auto* tbl = GetBindableKeyTable(n);
    for (size_t i = 0; i < n; ++i) {
        if (ImGui::IsKeyPressed(tbl[i].key, false)) {
            if (outChord) {
                outChord->key = tbl[i].name;
                outChord->ctrl = io.KeyCtrl;
                outChord->shift = io.KeyShift;
                outChord->alt = io.KeyAlt;
            }
            return true;
        }
    }
    return false;
}

} // namespace kinetik::ui

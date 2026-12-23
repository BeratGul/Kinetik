#pragma once

#include <imgui.h>
#include <cfloat>
#include <cmath>
#include <cstdint>

namespace kinetik::ui {

// Kinetik dark studio UI color palette tokens.
inline constexpr ImU32 kColBgGutter      = IM_COL32(0, 0, 0, 255);       // #000000 pure black panel separator
inline constexpr ImU32 kColBgModeBar     = IM_COL32(27, 27, 27, 255); // #1B1B1B
inline constexpr ImU32 kColBgChrome      = IM_COL32(10, 10, 10, 255);    // #0A0A0A deep frame
inline constexpr ImU32 kColBgMenuBar     = IM_COL32(23, 23, 23, 255); // #171717
inline constexpr ImU32 kColBgHeader      = IM_COL32(27, 27, 27, 255); // #1B1B1B
inline constexpr ImU32 kColBgPanel       = IM_COL32(27, 27, 27, 255); // #1B1B1B
inline constexpr ImU32 kColBgCanvas      = IM_COL32(27, 27, 27, 255); // #1B1B1B
inline constexpr ImU32 kColBgInput       = IM_COL32(12, 12, 12, 255); // #0C0C0C
inline constexpr ImU32 kColBgElevated    = IM_COL32(46, 46, 46, 255); // #2E2E2E
inline constexpr ImU32 kColBgHover       = IM_COL32(51, 51, 51, 255); // #333333
inline constexpr ImU32 kColBorder        = IM_COL32(44, 44, 44, 255); // #2C2C2C
inline constexpr ImU32 kColBorderInput   = IM_COL32(42, 42, 42, 255); // #2A2A2A
inline constexpr ImU32 kColBorderLight   = IM_COL32(74, 74, 74, 255);    // #4A4A4A emphasis divider
inline constexpr ImU32 kColFocusRing     = IM_COL32(45, 124, 209, 255); // #2D7CD1
inline constexpr ImU32 kColTextBright    = IM_COL32(228, 228, 228, 255); // #E4E4E4
inline constexpr ImU32 kColText          = IM_COL32(208, 208, 208, 255); // #D0D0D0
inline constexpr ImU32 kColTextDim       = IM_COL32(176, 176, 176, 255); // #B0B0B0
inline constexpr ImU32 kColTextMuted     = IM_COL32(138, 138, 138, 255); // #8A8A8A
inline constexpr ImU32 kColTextDisabled  = IM_COL32(108, 108, 108, 255); // #6C6C6C disabled
inline constexpr ImU32 kColAccent        = IM_COL32(5, 107, 230, 255); // #056BE6
inline constexpr ImU32 kColToolBlue      = IM_COL32(5, 107, 230, 255); // #056BE6
inline constexpr ImU32 kColTrackBlue     = IM_COL32(0, 91, 201, 255); // #005BC9
inline constexpr ImU32 kColAccentBright  = IM_COL32(61, 150, 245, 255); // #3D96F5
inline constexpr ImU32 kColAccentHover   = IM_COL32(76, 158, 245, 255);  // #4C9EF5 hover blue

// Timeline clip & waveform colors
inline constexpr ImU32 kColVideoClip     = IM_COL32(0, 66, 117, 255); // #004275
inline constexpr ImU32 kColVideoClipSel  = IM_COL32(47, 119, 176, 255); // #2F77B0
inline constexpr ImU32 kColVideoHeader   = IM_COL32(0, 66, 117, 255); // #004275
inline constexpr ImU32 kColAudioLinked   = IM_COL32(0, 65, 116, 255); // #004174
inline constexpr ImU32 kColAudioLinkedSl = IM_COL32(47, 119, 176, 255); // #2F77B0
inline constexpr ImU32 kColAudioClip     = IM_COL32(48, 92, 42, 255);    // #305C2A green SFX body
inline constexpr ImU32 kColAudioClipSel  = IM_COL32(88, 148, 80, 255);
inline constexpr ImU32 kColAudioHeader   = IM_COL32(26, 56, 24, 255);
inline constexpr ImU32 kColTextClip      = IM_COL32(132, 58, 118, 255);  // purple/magenta graphic clip
inline constexpr ImU32 kColTextClipSel   = IM_COL32(174, 88, 158, 255);
inline constexpr ImU32 kColTextHeader    = IM_COL32(102, 42, 92, 255);
inline constexpr ImU32 kColClipDisabled  = IM_COL32(46, 46, 48, 255);
inline constexpr ImU32 kColWaveBlue      = IM_COL32(140, 180, 239, 255); // #8CB4EF
inline constexpr ImU32 kColWaveGreen     = IM_COL32(168, 217, 139, 255); // #A8D98B green waveform
inline constexpr ImU32 kColWaveAxisL    = IM_COL32(106, 174, 224, 255); // #6AAEE0 left-channel zero line
inline constexpr ImU32 kColWaveAxisR    = IM_COL32(62, 128, 180, 255);  // #3E80B4 right-channel zero line
inline constexpr ImU32 kColSwatchBlue   = IM_COL32(0, 66, 117, 255);    // #004275
inline constexpr ImU32 kColSwatchGreen  = IM_COL32(10, 93, 39, 255);    // #0A5D27
inline constexpr ImU32 kColBtnActive    = IM_COL32(72, 72, 72, 255);    // #484848 toggled toolbar button
inline constexpr ImU32 kColRailThumb    = IM_COL32(73, 73, 73, 255);    // #494949
inline constexpr ImU32 kColRailGroove   = IM_COL32(46, 46, 46, 255);    // #2E2E2E
inline constexpr ImU32 kColIcon         = IM_COL32(176, 176, 176, 255); // #B0B0B0
inline constexpr ImU32 kColDisabled     = IM_COL32(138, 138, 138, 255); // #8A8A8A
inline constexpr ImU32 kColWaveSeamBlue  = IM_COL32(12, 44, 74, 255);
inline constexpr ImU32 kColWaveSeamGreen = IM_COL32(20, 53, 28, 255);
inline constexpr ImU32 kColWaveform      = IM_COL32(140, 180, 239, 255); // #8CB4EF

// Audio meter gradient colors
inline constexpr ImU32 kColMeterGreen    = IM_COL32(4, 163, 1, 255);     // rgb(4,163,1)
inline constexpr ImU32 kColMeterYellow   = IM_COL32(255, 216, 0, 255);   // rgb(255,216,0)
inline constexpr ImU32 kColMeterRed      = IM_COL32(255, 28, 28, 255);   // rgb(255,28,28)

inline constexpr ImU32 kColRenderYellow  = IM_COL32(230, 232, 60, 255); // #E6E83C
inline constexpr ImU32 kColRenderGreen   = IM_COL32(60, 184, 92, 255);
inline constexpr ImU32 kColFxActive      = IM_COL32(118, 118, 124, 235);
inline constexpr ImU32 kColFxDefault     = IM_COL32(76, 76, 82, 210);
inline constexpr ImU32 kColPlayhead      = IM_COL32(61, 150, 245, 255); // #3D96F5
inline constexpr ImU32 kColMarkerGreen   = IM_COL32(108, 214, 78, 255);
inline constexpr ImU32 kColSnapLine      = IM_COL32(250, 204, 21, 220);
inline constexpr ImU32 kColRazorLine     = IM_COL32(240, 82, 82, 230);
inline constexpr ImU32 kColRubberAmber   = IM_COL32(245, 190, 65, 235);
inline constexpr ImU32 kColSelectionBox  = IM_COL32(6, 108, 231, 48);
inline constexpr ImU32 kColSelectionEdge = IM_COL32(55, 141, 240, 230);

// ---------- Metrics ----------
// All layout metrics are in 96-DPI pixels; Px() converts them for the current monitor.
inline float g_uiScale = 1.0f;
inline float Px(float v) { return std::round(v * g_uiScale); }

// Font sizes are line heights (Source Sans: line height = 1.257 em).
inline constexpr float kFontUi    = 17.0f; // 13.5px em: lists, mode bar, footers
inline constexpr float kFontSmall = 15.0f; // 12px em: tabs, ruler, clip and track labels
inline constexpr float kFontTc    = 19.5f; // 15px em semibold: large timecodes
inline constexpr float kFontMenu  = 16.0f; // 12px em Segoe UI: menus
inline constexpr float kFontMeter = 14.0f; // meter scale

inline float FontPx(float size) { return std::round(size * g_uiScale); }

inline ImVec2 TextSize(ImFont* font, float size, const char* text) {
    if (!font) font = ImGui::GetFont();
    return font->CalcTextSizeA(FontPx(size), FLT_MAX, 0.0f, text);
}

// Draws one line of text, vertically centred on `centerY`. alignX: 0 = left, 0.5 = centre, 1 = right.
inline ImVec2 DrawTextAt(ImDrawList* dl, ImFont* font, float size, float x, float centerY, ImU32 col, const char* text, float alignX = 0.0f) {
    if (!font) font = ImGui::GetFont();
    const ImVec2 sz = TextSize(font, size, text);
    dl->AddText(font, FontPx(size), ImVec2(std::round(x - sz.x * alignX), std::round(centerY - sz.y * 0.5f - size * g_uiScale * 0.05f)), col, text);
    return sz;
}

inline void ApplyKinetikTheme(float dpiScale = 1.0f, float scrollbarSize = 13.0f, int accentPreset = 0) {
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle{};
    ImGui::StyleColorsDark(&s);
    s.Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.45f);

    ImVec4 accent = ImVec4(0.020f, 0.420f, 0.902f, 1.0f);       // #056BE6 Blue
    ImVec4 accentHover = ImVec4(0.082f, 0.451f, 0.902f, 0.92f);
    if (accentPreset == 1) {
        accent = ImVec4(0.060f, 0.580f, 0.720f, 1.0f);          // Cyan
        accentHover = ImVec4(0.100f, 0.640f, 0.780f, 0.92f);
    } else if (accentPreset == 2) {
        accent = ImVec4(0.450f, 0.300f, 0.880f, 1.0f);          // Violet
        accentHover = ImVec4(0.510f, 0.360f, 0.920f, 0.92f);
    }

    s.WindowRounding       = 0.0f;
    s.ChildRounding        = 0.0f;
    s.FrameRounding        = 4.0f;
    s.PopupRounding        = 5.0f;
    s.PopupBorderSize      = 1.0f;
    s.GrabRounding         = 3.0f;
    s.TabRounding          = 0.0f;
    s.ScrollbarRounding    = 6.0f;
    s.WindowBorderSize     = 0.0f;
    s.ChildBorderSize      = 0.0f;
    s.FrameBorderSize      = 0.0f;
    s.TabBorderSize        = 0.0f;
    s.TabBarBorderSize     = 0.0f;
    s.TabBarOverlineSize   = 0.0f;
    s.WindowPadding        = ImVec2(6.0f, 5.0f);
    s.FramePadding         = ImVec2(7.0f, 3.5f); // 24px frames and tab strips
    s.ItemSpacing          = ImVec2(6.0f, 4.0f);
    s.ScrollbarSize        = scrollbarSize;
    s.DockingSeparatorSize = 4.0f;
    s.WindowMenuButtonPosition = ImGuiDir_None;

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]                  = ImVec4(0.106f, 0.106f, 0.106f, 1.0f); // #1B1B1B
    c[ImGuiCol_ChildBg]                   = ImVec4(0.106f, 0.106f, 0.106f, 1.0f); // #1B1B1B
    c[ImGuiCol_PopupBg]                   = ImVec4(0.145f, 0.145f, 0.153f, 0.99f);// #252527
    c[ImGuiCol_Border]                    = ImVec4(0.282f, 0.282f, 0.298f, 1.0f); // #48484C
    c[ImGuiCol_FrameBg]                   = ImVec4(0.047f, 0.047f, 0.047f, 1.0f); // #0C0C0C
    c[ImGuiCol_FrameBgHovered]            = ImVec4(0.165f, 0.165f, 0.180f, 1.0f); // #2A2A2E
    c[ImGuiCol_FrameBgActive]             = ImVec4(0.220f, 0.220f, 0.240f, 1.0f); // #38383D
    c[ImGuiCol_TitleBg]                   = ImVec4(0.106f, 0.106f, 0.106f, 1.0f); // #1B1B1B
    c[ImGuiCol_TitleBgActive]             = ImVec4(0.106f, 0.106f, 0.106f, 1.0f);
    c[ImGuiCol_Tab]                       = ImVec4(0.106f, 0.106f, 0.106f, 1.0f); // #1B1B1B
    c[ImGuiCol_TabHovered]                = ImVec4(0.200f, 0.200f, 0.215f, 1.0f);
    c[ImGuiCol_TabSelected]               = ImVec4(0.106f, 0.106f, 0.106f, 1.0f); // #1B1B1B
    c[ImGuiCol_TabSelectedOverline]       = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_TabDimmed]                 = ImVec4(0.106f, 0.106f, 0.106f, 1.0f);
    c[ImGuiCol_TabDimmedSelected]         = ImVec4(0.106f, 0.106f, 0.106f, 1.0f);
    c[ImGuiCol_TabDimmedSelectedOverline] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_Button]                    = ImVec4(0.180f, 0.180f, 0.192f, 1.0f); // #2E2E31
    c[ImGuiCol_ButtonHovered]             = ImVec4(0.255f, 0.255f, 0.270f, 1.0f); // #414145
    c[ImGuiCol_ButtonActive]              = accent;
    c[ImGuiCol_Header]                    = ImVec4(0.210f, 0.210f, 0.225f, 1.0f);
    c[ImGuiCol_HeaderHovered]             = accentHover;
    c[ImGuiCol_HeaderActive]              = accent;
    c[ImGuiCol_SliderGrab]                = ImVec4(0.680f, 0.680f, 0.700f, 1.0f);
    c[ImGuiCol_SliderGrabActive]          = accentHover;
    c[ImGuiCol_CheckMark]                 = ImVec4(0.950f, 0.950f, 0.950f, 1.0f);
    c[ImGuiCol_Text]                      = ImVec4(0.816f, 0.816f, 0.816f, 1.0f); // #D0D0D0
    c[ImGuiCol_TextDisabled]              = ImVec4(0.573f, 0.573f, 0.573f, 1.0f); // #929292
    c[ImGuiCol_Separator]                 = ImVec4(0.0f, 0.0f, 0.0f, 1.0f);     // #000000
    c[ImGuiCol_SeparatorHovered]          = accentHover;
    c[ImGuiCol_DockingEmptyBg]            = ImVec4(0.0f, 0.0f, 0.0f, 1.0f);     // #000000
    c[ImGuiCol_DockingPreview]            = ImVec4(accent.x, accent.y, accent.z, 0.45f);
    c[ImGuiCol_MenuBarBg]                 = ImVec4(0.090f, 0.090f, 0.090f, 1.0f); // #171717
    c[ImGuiCol_ScrollbarBg]               = ImVec4(0.106f, 0.106f, 0.106f, 1.0f);
    c[ImGuiCol_ScrollbarGrab]             = ImVec4(0.286f, 0.286f, 0.286f, 1.0f); // #494949
    c[ImGuiCol_ScrollbarGrabHovered]      = ImVec4(0.471f, 0.471f, 0.490f, 1.0f);
    c[ImGuiCol_ScrollbarGrabActive]       = ImVec4(0.580f, 0.580f, 0.600f, 1.0f);
    c[ImGuiCol_TableHeaderBg]             = ImVec4(0.106f, 0.106f, 0.106f, 1.0f); // #1B1B1B
    c[ImGuiCol_TableBorderStrong]         = ImVec4(0.055f, 0.055f, 0.055f, 1.0f); // #0E0E0E
    c[ImGuiCol_TableBorderLight]          = ImVec4(0.055f, 0.055f, 0.055f, 1.0f); // #0E0E0E
    c[ImGuiCol_TableRowBg]                = ImVec4(0.106f, 0.106f, 0.106f, 1.0f); // #1B1B1B
    c[ImGuiCol_TableRowBgAlt]             = ImVec4(0.106f, 0.106f, 0.106f, 1.0f); // #1B1B1B

    if (dpiScale > 1.0f) {
        s.ScaleAllSizes(dpiScale);
    }
}

} // namespace kinetik::ui

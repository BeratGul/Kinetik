#pragma once

#include <imgui.h>
#include <cstdint>

namespace kinetik::ui {

// Kinetik dark studio UI color palette tokens.
inline constexpr ImU32 kColBgGutter      = IM_COL32(0, 0, 0, 255);       // #000000 pure black panel separator
inline constexpr ImU32 kColBgModeBar     = IM_COL32(29, 29, 29, 255);    // #1D1D1D top mode bar
inline constexpr ImU32 kColBgChrome      = IM_COL32(10, 10, 10, 255);    // #0A0A0A deep frame
inline constexpr ImU32 kColBgMenuBar     = IM_COL32(25, 25, 25, 255);    // #191919 menu bar
inline constexpr ImU32 kColBgHeader      = IM_COL32(26, 26, 26, 255);    // #1A1A1A tab strip / ruler
inline constexpr ImU32 kColBgPanel       = IM_COL32(29, 29, 29, 255);    // #1D1D1D panel interior
inline constexpr ImU32 kColBgCanvas      = IM_COL32(29, 29, 29, 255);    // #1D1D1D timeline track lanes
inline constexpr ImU32 kColBgInput       = IM_COL32(26, 26, 26, 255);    // #1A1A1A inputs / dropdowns
inline constexpr ImU32 kColBgElevated    = IM_COL32(43, 43, 43, 255);    // #2B2B2B pills / buttons
inline constexpr ImU32 kColBgHover       = IM_COL32(56, 56, 56, 255);    // #383838 hover state
inline constexpr ImU32 kColBorder        = IM_COL32(56, 56, 56, 255);    // #383838 border
inline constexpr ImU32 kColBorderInput   = IM_COL32(74, 74, 74, 255);    // #4A4A4A input border
inline constexpr ImU32 kColBorderLight   = IM_COL32(74, 74, 74, 255);    // #4A4A4A emphasis divider
inline constexpr ImU32 kColFocusRing     = IM_COL32(21, 115, 230, 255);  // #1573E6 focused panel ring
inline constexpr ImU32 kColTextBright    = IM_COL32(245, 245, 245, 255); // #F5F5F5 titles & durations
inline constexpr ImU32 kColText          = IM_COL32(232, 232, 232, 255); // #E8E8E8 primary text
inline constexpr ImU32 kColTextDim       = IM_COL32(188, 188, 188, 255); // #BCBCBC secondary text
inline constexpr ImU32 kColTextMuted     = IM_COL32(150, 150, 150, 255); // #969696 muted labels
inline constexpr ImU32 kColTextDisabled  = IM_COL32(108, 108, 108, 255); // #6C6C6C disabled
inline constexpr ImU32 kColAccent        = IM_COL32(6, 108, 231, 255);   // #066CE7 active blue
inline constexpr ImU32 kColToolBlue      = IM_COL32(6, 108, 231, 255);   // #066CE7 selection tool blue
inline constexpr ImU32 kColTrackBlue     = IM_COL32(0, 92, 200, 255);    // #005CC8 track target blue
inline constexpr ImU32 kColAccentBright  = IM_COL32(55, 141, 240, 255);  // #378DF0 timecodes & numbers
inline constexpr ImU32 kColAccentHover   = IM_COL32(76, 158, 245, 255);  // #4C9EF5 hover blue

// Timeline clip & waveform colors
inline constexpr ImU32 kColVideoClip     = IM_COL32(27, 79, 126, 255);   // #1B4F7E video clip body
inline constexpr ImU32 kColVideoClipSel  = IM_COL32(35, 98, 154, 255);
inline constexpr ImU32 kColVideoHeader   = IM_COL32(21, 64, 102, 255);
inline constexpr ImU32 kColAudioLinked   = IM_COL32(19, 66, 107, 255);   // #13426B linked audio body
inline constexpr ImU32 kColAudioLinkedSl = IM_COL32(28, 86, 136, 255);
inline constexpr ImU32 kColAudioClip     = IM_COL32(48, 92, 42, 255);    // #305C2A green SFX body
inline constexpr ImU32 kColAudioClipSel  = IM_COL32(62, 114, 54, 255);
inline constexpr ImU32 kColAudioHeader   = IM_COL32(26, 56, 24, 255);
inline constexpr ImU32 kColClipDisabled  = IM_COL32(46, 46, 48, 255);
inline constexpr ImU32 kColWaveBlue      = IM_COL32(110, 157, 201, 255); // #6E9DC9 blue waveform
inline constexpr ImU32 kColWaveGreen     = IM_COL32(168, 217, 139, 255); // #A8D98B green waveform
inline constexpr ImU32 kColWaveSeamBlue  = IM_COL32(12, 44, 74, 255);
inline constexpr ImU32 kColWaveSeamGreen = IM_COL32(20, 53, 28, 255);
inline constexpr ImU32 kColWaveform      = IM_COL32(110, 157, 201, 255);

// Audio meter gradient colors
inline constexpr ImU32 kColMeterGreen    = IM_COL32(4, 163, 1, 255);     // rgb(4,163,1)
inline constexpr ImU32 kColMeterYellow   = IM_COL32(255, 216, 0, 255);   // rgb(255,216,0)
inline constexpr ImU32 kColMeterRed      = IM_COL32(255, 28, 28, 255);   // rgb(255,28,28)

inline constexpr ImU32 kColRenderYellow  = IM_COL32(226, 210, 39, 255);  // #E2D227 yellow bar
inline constexpr ImU32 kColRenderGreen   = IM_COL32(60, 184, 92, 255);
inline constexpr ImU32 kColFxActive      = IM_COL32(118, 118, 124, 235);
inline constexpr ImU32 kColFxDefault     = IM_COL32(76, 76, 82, 210);
inline constexpr ImU32 kColPlayhead      = IM_COL32(55, 141, 240, 255);  // #378DF0 BLUE_600
inline constexpr ImU32 kColMarkerGreen   = IM_COL32(108, 214, 78, 255);
inline constexpr ImU32 kColSnapLine      = IM_COL32(250, 204, 21, 220);
inline constexpr ImU32 kColRazorLine     = IM_COL32(240, 82, 82, 230);
inline constexpr ImU32 kColRubberAmber   = IM_COL32(245, 190, 65, 235);
inline constexpr ImU32 kColSelectionBox  = IM_COL32(6, 108, 231, 48);
inline constexpr ImU32 kColSelectionEdge = IM_COL32(55, 141, 240, 230);

inline void ApplyKinetikTheme(float dpiScale = 1.0f) {
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle{};
    ImGui::StyleColorsDark(&s);

    s.WindowRounding       = 0.0f;
    s.ChildRounding        = 0.0f;
    s.FrameRounding        = 2.0f;
    s.PopupRounding        = 4.0f;
    s.PopupBorderSize      = 1.0f;
    s.GrabRounding         = 2.0f;
    s.TabRounding          = 0.0f;
    s.ScrollbarRounding    = 3.0f;
    s.WindowBorderSize     = 0.0f;
    s.ChildBorderSize      = 0.0f;
    s.FrameBorderSize      = 0.0f;
    s.TabBorderSize        = 0.0f;
    s.TabBarBorderSize     = 0.0f;
    s.TabBarOverlineSize   = 0.0f;
    s.WindowPadding        = ImVec2(4.0f, 4.0f);
    s.FramePadding         = ImVec2(6.0f, 4.5f);
    s.ItemSpacing          = ImVec2(5.0f, 3.0f);
    s.ScrollbarSize        = 8.0f;
    s.DockingSeparatorSize = 3.0f;
    s.WindowMenuButtonPosition = ImGuiDir_None;

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]                  = ImVec4(0.114f, 0.114f, 0.114f, 1.0f); // #1D1D1D
    c[ImGuiCol_ChildBg]                   = ImVec4(0.114f, 0.114f, 0.114f, 1.0f); // #1D1D1D
    c[ImGuiCol_PopupBg]                   = ImVec4(0.133f, 0.133f, 0.133f, 0.99f);// #222222
    c[ImGuiCol_Border]                    = ImVec4(0.220f, 0.220f, 0.220f, 1.0f); // #383838
    c[ImGuiCol_FrameBg]                   = ImVec4(0.102f, 0.102f, 0.102f, 1.0f); // #1A1A1A
    c[ImGuiCol_FrameBgHovered]            = ImVec4(0.169f, 0.169f, 0.169f, 1.0f); // #2B2B2B
    c[ImGuiCol_FrameBgActive]             = ImVec4(0.220f, 0.220f, 0.220f, 1.0f); // #383838
    c[ImGuiCol_TitleBg]                   = ImVec4(0.114f, 0.114f, 0.114f, 1.0f); // #1D1D1D
    c[ImGuiCol_TitleBgActive]             = ImVec4(0.114f, 0.114f, 0.114f, 1.0f);
    c[ImGuiCol_Tab]                       = ImVec4(0.114f, 0.114f, 0.114f, 1.0f); // #1D1D1D
    c[ImGuiCol_TabHovered]                = ImVec4(0.169f, 0.169f, 0.169f, 1.0f); // #2B2B2B
    c[ImGuiCol_TabSelected]               = ImVec4(0.114f, 0.114f, 0.114f, 1.0f); // #1D1D1D
    c[ImGuiCol_TabSelectedOverline]       = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_TabDimmed]                 = ImVec4(0.114f, 0.114f, 0.114f, 1.0f);
    c[ImGuiCol_TabDimmedSelected]         = ImVec4(0.114f, 0.114f, 0.114f, 1.0f);
    c[ImGuiCol_TabDimmedSelectedOverline] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_Button]                    = ImVec4(0.169f, 0.169f, 0.169f, 1.0f); // #2B2B2B
    c[ImGuiCol_ButtonHovered]             = ImVec4(0.220f, 0.220f, 0.220f, 1.0f); // #383838
    c[ImGuiCol_ButtonActive]              = ImVec4(0.024f, 0.424f, 0.906f, 1.0f); // #066CE7
    c[ImGuiCol_Header]                    = ImVec4(0.169f, 0.169f, 0.169f, 1.0f); // #2B2B2B
    c[ImGuiCol_HeaderHovered]             = ImVec4(0.220f, 0.220f, 0.220f, 1.0f); // #383838
    c[ImGuiCol_HeaderActive]              = ImVec4(0.024f, 0.424f, 0.906f, 0.72f);
    c[ImGuiCol_SliderGrab]                = ImVec4(0.639f, 0.639f, 0.639f, 1.0f); // #A3A3A3
    c[ImGuiCol_SliderGrabActive]          = ImVec4(0.216f, 0.553f, 0.941f, 1.0f); // #378DF0
    c[ImGuiCol_CheckMark]                 = ImVec4(0.941f, 0.941f, 0.941f, 1.0f); // #F0F0F0
    c[ImGuiCol_Text]                      = ImVec4(0.910f, 0.910f, 0.910f, 1.0f); // #E8E8E8
    c[ImGuiCol_TextDisabled]              = ImVec4(0.573f, 0.573f, 0.573f, 1.0f); // #929292
    c[ImGuiCol_Separator]                 = ImVec4(0.0f, 0.0f, 0.0f, 1.0f);     // #000000
    c[ImGuiCol_SeparatorHovered]          = ImVec4(0.082f, 0.451f, 0.902f, 0.85f);// #1573E6
    c[ImGuiCol_DockingEmptyBg]            = ImVec4(0.0f, 0.0f, 0.0f, 1.0f);     // #000000
    c[ImGuiCol_DockingPreview]            = ImVec4(0.290f, 0.380f, 0.960f, 0.45f);
    c[ImGuiCol_MenuBarBg]                 = ImVec4(0.098f, 0.098f, 0.098f, 1.0f); // #191919
    c[ImGuiCol_ScrollbarBg]               = ImVec4(0.075f, 0.075f, 0.075f, 1.0f);
    c[ImGuiCol_ScrollbarGrab]             = ImVec4(0.416f, 0.416f, 0.416f, 1.0f); // rgb(106,106,106)
    c[ImGuiCol_ScrollbarGrabHovered]      = ImVec4(0.553f, 0.553f, 0.553f, 1.0f); // rgb(141,141,141)
    c[ImGuiCol_ScrollbarGrabActive]       = ImVec4(0.639f, 0.639f, 0.639f, 1.0f);
    c[ImGuiCol_TableHeaderBg]             = ImVec4(0.114f, 0.114f, 0.114f, 1.0f); // #1D1D1D
    c[ImGuiCol_TableBorderStrong]         = ImVec4(0.055f, 0.055f, 0.055f, 1.0f); // #0E0E0E
    c[ImGuiCol_TableBorderLight]          = ImVec4(0.055f, 0.055f, 0.055f, 1.0f); // #0E0E0E
    c[ImGuiCol_TableRowBg]                = ImVec4(0.114f, 0.114f, 0.114f, 1.0f); // #1D1D1D
    c[ImGuiCol_TableRowBgAlt]             = ImVec4(0.114f, 0.114f, 0.114f, 1.0f); // #1D1D1D

    if (dpiScale > 1.0f) {
        s.ScaleAllSizes(dpiScale);
    }
}

} // namespace kinetik::ui

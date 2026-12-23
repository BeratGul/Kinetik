#include "ui/tools_view.h"
#include "ui/icons.h"
#include "ui/theme.h"

#include <imgui.h>
#include <imgui_internal.h>

namespace kinetik::ui {

void DrawToolsView(AppState& state) {
    ImGuiWindowClass wc;
    wc.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoTabBar;
    ImGui::SetNextWindowClass(&wc);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(3.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2.0f, 4.0f));
    ImGui::Begin("Tools", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    struct ToolDef {
        ToolMode mode;
        const char* tip;
        bool hasFlyout;
        UiIcon icon;
        void (*fallback)(ImDrawList*, ImVec2, float, ImU32);
    };
    static const ToolDef kTools[] = {
        { ToolMode::Select,             "Selection Tool (V)",              false, UiIcon::ToolSelect,      icons::DrawSelectArrow },
        { ToolMode::TrackSelectForward, "Track Select Forward Tool (A)",   true,  UiIcon::ToolTrackSelect, icons::DrawTrackSelectForward },
        { ToolMode::RippleEdit,         "Ripple Edit Tool (B)",            true,  UiIcon::ToolRipple,      icons::DrawRippleEdit },
        { ToolMode::Razor,              "Razor Tool (C)",                  false, UiIcon::ToolRazor,       icons::DrawRazor },
        { ToolMode::Slip,               "Slip Tool (Y)",                   true,  UiIcon::ToolSlip,        icons::DrawSlip },
        { ToolMode::RollingEdit,        "Pen / Rolling Edit Tool (N)",     true,  UiIcon::ToolPen,         icons::DrawPenTool },
        { ToolMode::RateStretch,        "Rate Stretch Tool (R)",           true,  UiIcon::ToolRateStretch, icons::DrawRateStretch },
        { ToolMode::Hand,               "Hand Tool (H)",                   true,  UiIcon::ToolHand,        icons::DrawHand },
        { ToolMode::Zoom,               "Type / Zoom Tool (Z)",            true,  UiIcon::ToolType,        icons::DrawTypeTool },
    };

    const float btnSz = 24.0f;
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const bool horizontal = (avail.x > avail.y * 1.4f);
    const int cols = horizontal ? 9 : std::max(1, static_cast<int>(avail.x / (btnSz + 3.0f)));
    int col = 0;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (const auto& t : kTools) {
        if (col > 0) ImGui::SameLine(0.0f, 3.0f);
        const bool active = (state.tool == t.mode);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImGui::PushID(static_cast<int>(t.mode));
        if (ImGui::InvisibleButton("##tool", ImVec2(btnSz, btnSz))) {
            state.tool = t.mode;
            state.SetToast(t.tip, 1.4);
        }
        const bool hovered = ImGui::IsItemHovered();
        const ImVec2 p1(p0.x + btnSz, p0.y + btnSz);
        if (active) dl->AddRectFilled(p0, p1, kColToolBlue, 3.0f);
        else if (hovered) dl->AddRectFilled(p0, p1, kColBgHover, 3.0f);
        const ImU32 iconCol = active ? IM_COL32(255, 255, 255, 255) : (hovered ? kColTextBright : kColText);
        const ImVec2 ic((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
        if (!DrawUiIcon(dl, state.assets, t.icon, ic, 16.0f, iconCol)) {
            t.fallback(dl, ic, 7.6f, iconCol);
        }
        if (t.hasFlyout) {
            if (!DrawUiIcon(dl, state.assets, UiIcon::ToolFlyout, ImVec2(p1.x - 3.5f, p1.y - 3.5f), 5.0f, active ? IM_COL32_WHITE : kColTextDim)) {
                dl->AddTriangleFilled(ImVec2(p1.x - 4.5f, p1.y - 1.0f), ImVec2(p1.x - 1.0f, p1.y - 4.5f),
                                      ImVec2(p1.x - 1.0f, p1.y - 1.0f), active ? IM_COL32(255, 255, 255, 220) : kColTextMuted);
            }
        }
        if (hovered) ImGui::SetTooltip("%s", t.tip);
        ImGui::PopID();
        col = (col + 1) % cols;
    }

    ImGui::End();
    ImGui::PopStyleVar(2);
}

} // namespace kinetik::ui

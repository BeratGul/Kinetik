#include "ui/tools_view.h"
#include "ui/theme.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <vector>

namespace kinetik::ui {

namespace {

struct ToolDef {
    ToolMode mode;
    const char* tip;
    UiIcon icon;
};

// One button on the rail. Buttons with several tools open a flyout on right-click or press-and-hold.
struct ToolSlot {
    std::vector<ToolDef> tools;
    ToolMode AppState::*groupTool = nullptr; // remembers the last tool picked from the flyout
    bool cornerMark = false;
    const char* unavailable = nullptr;       // set for tools Kinetik does not implement yet
};

const std::vector<ToolSlot>& ToolSlots() {
    static const std::vector<ToolSlot> kSlots = {
        { { { ToolMode::Select, "Selection Tool (V)", UiIcon::ToolSelect } } },
        { { { ToolMode::TrackSelectForward, "Track Select Forward Tool (A)", UiIcon::ToolTrackSelect } }, nullptr, true },
        { { { ToolMode::RippleEdit, "Ripple Edit Tool (B)", UiIcon::ToolRipple },
            { ToolMode::RollingEdit, "Rolling Edit Tool (N)", UiIcon::ToolRolling },
            { ToolMode::RateStretch, "Rate Stretch Tool (R)", UiIcon::ToolRateStretch } }, &AppState::rippleGroupTool, true },
        { { { ToolMode::Razor, "Razor Tool (C)", UiIcon::ToolRazor } } },
        { { { ToolMode::Slip, "Slip Tool (Y)", UiIcon::ToolSlip } }, nullptr, true },
        { { { ToolMode::Select, "Pen Tool", UiIcon::ToolPen } }, nullptr, false, "Pen Tool isn't available in Kinetik yet" },
        { { { ToolMode::Select, "Rectangle Tool", UiIcon::ToolShape } }, nullptr, true, "Rectangle Tool isn't available in Kinetik yet" },
        { { { ToolMode::Select, "Object Mask Tool", UiIcon::ToolObjectMask } }, nullptr, true, "Object Mask Tool isn't available in Kinetik yet" },
        { { { ToolMode::Hand, "Hand Tool (H)", UiIcon::ToolHand },
            { ToolMode::Zoom, "Zoom Tool (Z)", UiIcon::ToolZoom } }, &AppState::handGroupTool, true },
        { { { ToolMode::Type, "Type Tool (T)", UiIcon::ToolType } }, nullptr, true },
        { { { ToolMode::Select, "Generative Tool", UiIcon::ToolGenerate } }, nullptr, true, "Generative Tool isn't available in Kinetik yet" },
    };
    return kSlots;
}

} // namespace

void DrawToolsView(AppState& state) {
    ImGuiWindowClass wc;
    wc.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoTabBar;
    ImGui::SetNextWindowClass(&wc);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
    ImGui::Begin("Tools", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();
    const ImVec2 ws = ImGui::GetWindowSize();
    const bool horizontal = ws.x > ws.y * 1.4f;
    const float btn = Px(24.0f);
    const float pitch = Px(32.0f);
    ImVec2 c(horizontal ? wp.x + Px(24.0f) : wp.x + std::floor(ws.x * 0.5f), horizontal ? wp.y + std::floor(ws.y * 0.5f) : wp.y + Px(29.0f));

    // Shortcuts can select any tool in a group: keep the button showing it.
    if (state.tool == ToolMode::RippleEdit || state.tool == ToolMode::RollingEdit || state.tool == ToolMode::RateStretch) state.rippleGroupTool = state.tool;
    if (state.tool == ToolMode::Hand || state.tool == ToolMode::Zoom) state.handGroupTool = state.tool;

    int idx = 0;
    for (const ToolSlot& slot : ToolSlots()) {
        const ToolDef* shown = &slot.tools.front();
        if (slot.groupTool) {
            for (const auto& t : slot.tools) if (t.mode == state.*slot.groupTool) shown = &t;
        }
        const bool active = !slot.unavailable && state.tool == shown->mode;
        const ImVec2 p0(c.x - btn * 0.5f, c.y - btn * 0.5f);
        const ImVec2 p1(p0.x + btn, p0.y + btn);

        ImGui::PushID(idx++);
        ImGui::SetCursorScreenPos(p0);
        const bool clicked = ImGui::InvisibleButton("##tool", ImVec2(btn, btn));
        const bool hovered = ImGui::IsItemHovered();
        const bool held = ImGui::IsItemActive() && ImGui::GetIO().MouseDownDuration[0] > 0.35f;
        if (clicked && !ImGui::IsPopupOpen("##flyout")) {
            if (slot.unavailable) {
                state.SetToast(slot.unavailable, 2.0);
            } else {
                state.tool = shown->mode;
                state.SetToast(shown->tip, 1.4);
            }
        }
        if (slot.tools.size() > 1 && (held || (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)))) ImGui::OpenPopup("##flyout");

        if (active) dl->AddRectFilled(p0, p1, kColToolBlue, Px(4.0f));
        else if (hovered) dl->AddRectFilled(p0, p1, kColBgHover, Px(4.0f));
        if (shown->icon == UiIcon::ToolGenerate) dl->AddRect(p0, p1, IM_COL32(88, 58, 128, 255), Px(5.0f));
        const ImU32 col = active ? IM_COL32_WHITE : (hovered ? kColTextBright : kColIcon);
        DrawUiIcon(dl, state.assets, shown->icon, c, Px(18.0f), col);
        if (slot.cornerMark) DrawUiIcon(dl, state.assets, UiIcon::ToolFlyout, ImVec2(p1.x - Px(3.0f), p1.y - Px(3.0f)), Px(4.0f), col);
        if (hovered && state.prefs.showTooltips) ImGui::SetTooltip("%s", shown->tip);

        ImGui::SetNextWindowPos(ImVec2(p1.x + Px(6.0f), p0.y), ImGuiCond_Appearing);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
        if (ImGui::BeginPopup("##flyout")) {
            for (const auto& t : slot.tools) {
                if (ImGui::MenuItem(t.tip, nullptr, state.tool == t.mode)) {
                    state.tool = t.mode;
                    state.*slot.groupTool = t.mode;
                }
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
        ImGui::PopID();
        (horizontal ? c.x : c.y) += pitch;
    }

    ImGui::End();
    ImGui::PopStyleVar(2);
}

} // namespace kinetik::ui

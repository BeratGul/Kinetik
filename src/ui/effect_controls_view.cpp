#include "ui/effect_controls_view.h"
#include "ui/icons.h"
#include "ui/theme.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

namespace kinetik::ui {

namespace {

constexpr float kRowH        = 22.0f;
constexpr float kSectionH    = 21.0f;
constexpr float kRulerH      = 22.0f;
constexpr float kClipBarH    = 16.0f;
constexpr float kHeaderTopH  = kRulerH + kClipBarH;
constexpr float kScrollRailH = 18.0f;
constexpr float kFooterH     = 26.0f;
constexpr float kValGraphH   = 62.0f;
constexpr float kVelGraphH   = 54.0f;

// Inspector color tokens
constexpr ImU32 kEcBgPanel    = IM_COL32(27, 27, 27, 255); // #1B1B1B
constexpr ImU32 kEcBgSection  = IM_COL32(35, 35, 35, 255); // #232323
constexpr ImU32 kEcBgGroup    = IM_COL32(27, 27, 27, 255); // #1B1B1B
constexpr ImU32 kEcBgHeader   = IM_COL32(27, 27, 27, 255); // #1B1B1B
constexpr ImU32 kEcBgFooter   = IM_COL32(27, 27, 27, 255); // #1B1B1B
constexpr ImU32 kEcBgTimeline = IM_COL32(24, 24, 24, 255); // #181818
constexpr ImU32 kEcHairline   = IM_COL32(42, 42, 42, 255); // #2A2A2A
constexpr ImU32 kEcBorder     = IM_COL32(44, 44, 44, 255); // #2C2C2C
constexpr ImU32 kEcText       = IM_COL32(208, 208, 208, 255); // #D0D0D0
constexpr ImU32 kEcTextDim    = IM_COL32(176, 176, 176, 255); // #B0B0B0
constexpr ImU32 kEcTextDis    = IM_COL32(110, 110, 110, 255); // #6E6E6E
constexpr ImU32 kEcBlue       = IM_COL32(61, 150, 245, 255); // #3D96F5
constexpr ImU32 kEcIconNorm   = IM_COL32(176, 176, 176, 255); // #B0B0B0
constexpr ImU32 kEcIconBright = IM_COL32(228, 228, 228, 255); // #E4E4E4
constexpr ImU32 kEcIconDis    = IM_COL32(96, 96, 96, 255); // #606060
constexpr ImU32 kEcClipBar    = IM_COL32(0, 66, 117, 255); // #004275
constexpr ImU32 kEcClipBarTop = kColToolBlue;                 // #066CE7

struct EcRowRef {
    std::string id;
    KeyframedParam* param = nullptr; // nullptr for structural hairline-only rows
    float y0 = 0.0f;
    float y1 = 0.0f;
    bool isValGraph = false;
    bool isVelGraph = false;
    float dispScale = 1.0f;
};

float EcTickToX(TickTime tick, TickTime scrollTick, double secPerPx, float originX) {
    return originX + static_cast<float>(TicksToSeconds(tick - scrollTick) / std::max(1e-6, secPerPx));
}

TickTime EcXToTick(float x, TickTime scrollTick, double secPerPx, float originX) {
    return std::max<TickTime>(0, scrollTick + SecondsToTicks(static_cast<double>(x - originX) * secPerPx));
}

float ValColX(float leftW) {
    return std::max(142.0f, leftW * 0.44f);
}

UiIcon KeyframeIconForKey(const Keyframe& k) {
    if (k.visualPreset == TemporalPreset::Hold || k.interp == InterpType::Hold) return UiIcon::KeyHold;
    if (k.visualPreset == TemporalPreset::AutoBezier) return UiIcon::KeyAutoBezier;
    if (k.visualPreset == TemporalPreset::EaseIn) return UiIcon::KeyEaseIn;
    if (k.visualPreset == TemporalPreset::EaseOut) return UiIcon::KeyEaseOut;
    if (k.visualPreset == TemporalPreset::Bezier || k.visualPreset == TemporalPreset::ContinuousBezier ||
        k.interp == InterpType::Bezier) {
        return UiIcon::KeyBezier;
    }
    return UiIcon::KeyLinear;
}

void DrawChevron(ImDrawList* dl, const UiAssets& assets, bool open, ImVec2 center, ImU32 col) {
    const UiIcon ic = open ? UiIcon::ChevronDown : UiIcon::ChevronRight;
    if (!DrawUiIcon(dl, assets, ic, center, open ? 8.0f : 7.5f, col)) {
        if (open) dl->AddTriangleFilled(ImVec2(center.x - 3.5f, center.y - 2.0f), ImVec2(center.x + 3.5f, center.y - 2.0f), ImVec2(center.x, center.y + 3.0f), col);
        else dl->AddTriangleFilled(ImVec2(center.x - 2.0f, center.y - 3.5f), ImVec2(center.x + 3.0f, center.y), ImVec2(center.x - 2.0f, center.y + 3.5f), col);
    }
}

// 12x12 rounded checkbox (light solid fill when checked, thin border when unchecked)
bool DrawStyledCheckbox(const char* id, ImVec2 pos, bool& val, ImDrawList* dl, bool filledWhiteStyle = true) {
    ImGui::SetCursorScreenPos(pos);
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(14.0f, 14.0f));
    if (clicked) val = !val;
    const bool hov = ImGui::IsItemHovered();
    const ImVec2 b0(pos.x + 1.0f, pos.y + 1.0f);
    const ImVec2 b1(pos.x + 13.0f, pos.y + 13.0f);
    if (val && filledWhiteStyle) {
        dl->AddRectFilled(b0, b1, hov ? IM_COL32(236, 236, 240, 255) : IM_COL32(212, 212, 216, 255), 2.0f);
        dl->AddLine(ImVec2(b0.x + 2.8f, b0.y + 6.2f), ImVec2(b0.x + 5.2f, b0.y + 8.8f), IM_COL32(28, 28, 30, 255), 1.8f);
        dl->AddLine(ImVec2(b0.x + 5.2f, b0.y + 8.8f), ImVec2(b0.x + 9.6f, b0.y + 3.6f), IM_COL32(28, 28, 30, 255), 1.8f);
    } else if (val) {
        dl->AddRectFilled(b0, b1, IM_COL32(23, 23, 25, 255), 2.0f);
        dl->AddRect(b0, b1, kEcBlue, 2.0f, 0, 1.2f);
        dl->AddLine(ImVec2(b0.x + 2.8f, b0.y + 6.2f), ImVec2(b0.x + 5.2f, b0.y + 8.8f), IM_COL32(240, 240, 244, 255), 1.7f);
        dl->AddLine(ImVec2(b0.x + 5.2f, b0.y + 8.8f), ImVec2(b0.x + 9.6f, b0.y + 3.6f), IM_COL32(240, 240, 244, 255), 1.7f);
    } else {
        dl->AddRectFilled(b0, b1, IM_COL32(23, 23, 25, 255), 2.0f);
        dl->AddRect(b0, b1, hov ? IM_COL32(190, 190, 196, 255) : IM_COL32(142, 142, 148, 255), 2.0f, 0, 1.1f);
    }
    return clicked;
}

bool DrawBorderlessValue(const char* id, float width, float& val, float speed, float mn, float mx, const char* fmt, bool disabled = false) {
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    char buf[48];
    std::snprintf(buf, sizeof(buf), fmt, val);
    if (disabled) {
        dl->AddText(ImVec2(p0.x, p0.y + 2.0f), kEcTextDis, buf);
        ImGui::Dummy(ImVec2(width, 18.0f));
        return false;
    }
    const ImGuiID wid = ImGui::GetID(id);
    const bool isTyping = (ImGui::GetActiveID() == wid && ImGui::GetIO().WantTextInput);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 2.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, isTyping ? ImVec4(0.95f, 0.95f, 0.98f, 1.0f) : ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.18f, 0.18f, 0.21f, 0.65f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.14f, 0.24f, 0.36f, 0.85f));
    ImGui::SetNextItemWidth(width);
    const bool ch = ImGui::DragFloat(id, &val, speed, mn, mx, fmt);
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(2);
    if (!isTyping) {
        std::snprintf(buf, sizeof(buf), fmt, val);
        dl->AddText(ImVec2(p0.x, p0.y + 2.0f), kEcBlue, buf);
    }
    return ch;
}

bool DrawResetButton(const UiAssets& assets, ImDrawList* dl, const char* id, float xCenter, float yCenter, const char* tip = "Reset Parameter") {
    const ImVec2 p0(xCenter - 9.0f, yCenter - 9.0f);
    ImGui::SetCursorScreenPos(p0);
    const bool clk = ImGui::InvisibleButton(id, ImVec2(18.0f, 18.0f));
    const bool hov = ImGui::IsItemHovered();
    const ImU32 col = hov ? kEcIconBright : kEcIconNorm;
    if (!DrawUiIcon(dl, assets, UiIcon::Reset, ImVec2(xCenter, yCenter), 15.0f, col)) {
        icons::DrawResetArrow(dl, ImVec2(xCenter, yCenter), 5.6f, col);
    }
    if (hov && tip) ImGui::SetTooltip("%s", tip);
    return clk;
}

void DrawKeyNavCluster(AppState& state, Clip& clip, KeyframedParam& param, TickTime localT,
                       float rightEdgeX, float yCenter, bool showReset, double defaultVal, ImDrawList* dl, bool alwaysShowNav = false)
{
    const float resetX = rightEdgeX - 14.0f;
    const float navRightX = resetX - 24.0f;

    if (param.animated || alwaysShowNav) {
        // Previous Keyframe
        const ImVec2 pPrev(navRightX - 30.0f, yCenter - 9.0f);
        ImGui::SetCursorScreenPos(pPrev);
        if (ImGui::InvisibleButton("##pk", ImVec2(13.0f, 18.0f))) {
            const TickTime prev = param.PrevKeyTime(localT);
            if (prev >= 0) state.SeekTo(clip.timelineStart + prev);
        }
        const bool hovP = ImGui::IsItemHovered();
        const ImU32 pc = hovP ? kEcIconBright : kEcIconNorm;
        if (!DrawUiIcon(dl, state.assets, UiIcon::KeyPrev, ImVec2(pPrev.x + 6.5f, yCenter), 11.5f, pc)) {
            dl->AddTriangleFilled(ImVec2(pPrev.x + 8.5f, yCenter - 4.2f), ImVec2(pPrev.x + 3.0f, yCenter), ImVec2(pPrev.x + 8.5f, yCenter + 4.2f), pc);
        }
        if (hovP) ImGui::SetTooltip("Go to Previous Keyframe");

        // Add / Remove Keyframe (hollow translucent diamond when off-key, solid blue when on-key)
        const ImVec2 pDia(navRightX - 15.0f, yCenter - 9.0f);
        const bool onKey = (param.FindKeyIndex(localT) >= 0);
        ImGui::SetCursorScreenPos(pDia);
        if (ImGui::InvisibleButton("##ak", ImVec2(15.0f, 18.0f))) {
            state.history.PushSnapshot(state.project);
            if (onKey) param.RemoveKeyAt(localT);
            else param.AddOrSetKey(localT, param.Evaluate(localT), InterpType::Linear);
            state.MarkAudioDirty();
        }
        const bool hovD = ImGui::IsItemHovered();
        const UiIcon dIc = onKey ? UiIcon::KeyLinear : UiIcon::KeyNavHollow;
        const ImU32 dCol = onKey ? kEcBlue : (hovD ? kEcIconBright : kEcIconNorm);
        if (!DrawUiIcon(dl, state.assets, dIc, ImVec2(pDia.x + 7.5f, yCenter), 12.5f, dCol)) {
            icons::DrawDiamond(dl, ImVec2(pDia.x + 7.5f, yCenter), 4.2f, dCol, onKey);
        }
        if (hovD) ImGui::SetTooltip(onKey ? "Remove Keyframe" : "Add Keyframe");

        // Next Keyframe
        const ImVec2 pNxt(navRightX + 1.0f, yCenter - 9.0f);
        ImGui::SetCursorScreenPos(pNxt);
        if (ImGui::InvisibleButton("##nk", ImVec2(13.0f, 18.0f))) {
            const TickTime next = param.NextKeyTime(localT);
            if (next >= 0) state.SeekTo(clip.timelineStart + next);
        }
        const bool hovN = ImGui::IsItemHovered();
        const ImU32 nc = hovN ? kEcIconBright : kEcIconNorm;
        if (!DrawUiIcon(dl, state.assets, UiIcon::KeyNext, ImVec2(pNxt.x + 6.5f, yCenter), 11.5f, nc)) {
            dl->AddTriangleFilled(ImVec2(pNxt.x + 3.0f, yCenter - 4.2f), ImVec2(pNxt.x + 8.5f, yCenter), ImVec2(pNxt.x + 3.0f, yCenter + 4.2f), nc);
        }
        if (hovN) ImGui::SetTooltip("Go to Next Keyframe");
    }

    if (showReset) {
        if (DrawResetButton(state.assets, dl, "##rs", resetX, yCenter)) {
            state.history.PushSnapshot(state.project);
            if (param.animated) param.AddOrSetKey(localT, defaultVal);
            else param.defaultValue = defaultVal;
            state.MarkAudioDirty();
        }
    }
}

bool DrawSectionBar(const UiAssets& assets, const char* title, bool* isOpen, bool isAudio, float leftW, std::vector<EcRowRef>& rows) {
    ImGui::PushID(title);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float w = leftW;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, ImVec2(p0.x + w, p0.y + kSectionH), kEcBgSection);
    dl->AddLine(ImVec2(p0.x, p0.y), ImVec2(p0.x + w, p0.y), kEcBorder);
    dl->AddLine(ImVec2(p0.x, p0.y + kSectionH), ImVec2(p0.x + w, p0.y + kSectionH), kEcHairline);
    dl->AddText(ImVec2(p0.x + 8.0f, p0.y + 3.5f), kEcText, title);

    if (isAudio) {
        const ImVec2 paC(p0.x + w - 34.0f, p0.y + kSectionH * 0.5f);
        if (!DrawUiIcon(dl, assets, UiIcon::PlayAudio, paC, 18.0f, kEcIconNorm)) {
            dl->AddTriangleFilled(ImVec2(paC.x - 5.0f, paC.y - 3.5f), ImVec2(paC.x, paC.y), ImVec2(paC.x - 5.0f, paC.y + 3.5f), kEcIconNorm);
        }
    }
    const ImVec2 caretC(p0.x + w - 12.0f, p0.y + kSectionH * 0.5f);
    if (*isOpen) dl->AddTriangleFilled(ImVec2(caretC.x - 3.5f, caretC.y + 2.0f), ImVec2(caretC.x + 3.5f, caretC.y + 2.0f), ImVec2(caretC.x, caretC.y - 2.5f), kEcIconNorm);
    else dl->AddTriangleFilled(ImVec2(caretC.x - 3.5f, caretC.y - 2.0f), ImVec2(caretC.x + 3.5f, caretC.y - 2.0f), ImVec2(caretC.x, caretC.y + 2.5f), kEcIconNorm);

    ImGui::SetCursorScreenPos(p0);
    if (ImGui::InvisibleButton("##secBtn", ImVec2(w, kSectionH))) {
        *isOpen = !(*isOpen);
    }
    rows.push_back({ title, nullptr, p0.y, p0.y + kSectionH, false, false, 1.0f });
    ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + kSectionH));
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
    ImGui::PopID();
    return *isOpen;
}

bool DrawGroupHeader(
    const UiAssets& assets,
    const char* label,
    bool* isOpen,
    float leftW,
    std::vector<EcRowRef>& rows,
    bool* fxToggle = nullptr,
    std::function<void()> onReset = nullptr,
    bool highlight = false)
{
    ImGui::PushID(label);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float w = leftW;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, ImVec2(p0.x + w, p0.y + kRowH), highlight ? IM_COL32(34, 38, 44, 255) : kEcBgGroup);
    dl->AddLine(ImVec2(p0.x, p0.y + kRowH), ImVec2(p0.x + w, p0.y + kRowH), kEcHairline);

    const float cy = p0.y + kRowH * 0.5f;
    DrawChevron(dl, assets, *isOpen, ImVec2(p0.x + 10.0f, cy), kEcIconNorm);

    // Borderless italic fx icon
    const bool fxOn = fxToggle ? *fxToggle : true;
    const ImVec2 fxC(p0.x + 26.0f, cy);
    if (!DrawUiIcon(dl, assets, fxOn ? UiIcon::FxIcon : UiIcon::FxIconOff, fxC, 13.5f, fxOn ? kEcIconNorm : kEcIconDis)) {
        dl->AddText(ImVec2(p0.x + 20.0f, p0.y + 4.0f), fxOn ? kEcText : kEcTextDis, "fx");
    }
    dl->AddText(ImVec2(p0.x + 39.0f, p0.y + 4.0f), kEcText, label);

    bool clicked = false;
    if (fxToggle) {
        ImGui::SetCursorScreenPos(ImVec2(p0.x + 18.0f, p0.y + 1.0f));
        if (ImGui::InvisibleButton("##fxt", ImVec2(17.0f, kRowH - 2.0f))) *fxToggle = !(*fxToggle);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Toggle the %s effect", label);
    }
    if (onReset) {
        if (DrawResetButton(assets, dl, "##grst", p0.x + w - 14.0f, cy, "Reset Effect")) {
            onReset();
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y));
    if (ImGui::InvisibleButton("##hdr", ImVec2(std::max(10.0f, w - (onReset ? 30.0f : 4.0f) - 18.0f), kRowH))) {
        *isOpen = !(*isOpen);
        clicked = true;
    }
    rows.push_back({ label, nullptr, p0.y, p0.y + kRowH, false, false, 1.0f });
    ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + kRowH));
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
    ImGui::PopID();
    return clicked;
}

void DrawPairedParamRow(
    AppState& state,
    Clip& clip,
    const char* label,
    const char* id,
    KeyframedParam& pX,
    KeyframedParam& pY,
    float scaleX,
    float scaleY,
    double defX,
    double defY,
    float leftW,
    std::vector<EcRowRef>& rows)
{
    if (state.ecFilterKeyframedOnly && !pX.animated && !pY.animated) return;
    const TickTime localT = std::clamp<TickTime>(clip.SeqToLinearClipTime(state.playhead), 0, clip.duration);
    ImGui::PushID(id);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float cy = p0.y + kRowH * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(p0.x, p0.y + kRowH), ImVec2(p0.x + leftW, p0.y + kRowH), kEcHairline);

    const bool anim = pX.animated || pY.animated;
    ImGui::SetCursorScreenPos(ImVec2(p0.x + 26.0f, p0.y + 2.0f));
    if (ImGui::InvisibleButton("##sw", ImVec2(16.0f, kRowH - 4.0f))) {
        state.history.PushSnapshot(state.project);
        if (anim) {
            pX.defaultValue = pX.Evaluate(localT); pX.animated = false; pX.keys.clear();
            pY.defaultValue = pY.Evaluate(localT); pY.animated = false; pY.keys.clear();
        } else {
            pX.AddOrSetKey(localT, pX.defaultValue, InterpType::Linear);
            pY.AddOrSetKey(localT, pY.defaultValue, InterpType::Linear);
        }
    }
    const ImU32 swCol = anim ? kEcBlue : (ImGui::IsItemHovered() ? kEcIconBright : kEcIconNorm);
    if (!DrawUiIcon(dl, state.assets, anim ? UiIcon::StopwatchOn : UiIcon::StopwatchOff, ImVec2(p0.x + 34.0f, cy), 13.0f, swCol)) {
        icons::DrawStopwatch(dl, ImVec2(p0.x + 34.0f, cy), 5.6f, swCol, anim);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Toggle animation");

    dl->AddText(ImVec2(p0.x + 47.0f, p0.y + 4.0f), kEcText, label);

    const float vx0 = p0.x + ValColX(leftW);
    float vx = static_cast<float>(pX.Evaluate(localT)) * scaleX;
    float vy = static_cast<float>(pY.Evaluate(localT)) * scaleY;
    ImGui::SetCursorScreenPos(ImVec2(vx0, p0.y + 2.0f));
    if (DrawBorderlessValue("##vx", 46.0f, vx, 1.0f, -5000.0f, 5000.0f, "%.1f")) {
        if (ImGui::IsItemActivated()) state.history.PushSnapshot(state.project);
        if (pX.animated) pX.AddOrSetKey(localT, vx / scaleX, InterpType::Linear);
        else pX.defaultValue = vx / scaleX;
    }
    ImGui::SetCursorScreenPos(ImVec2(vx0 + 50.0f, p0.y + 2.0f));
    if (DrawBorderlessValue("##vy", 46.0f, vy, 1.0f, -5000.0f, 5000.0f, "%.1f")) {
        if (ImGui::IsItemActivated()) state.history.PushSnapshot(state.project);
        if (pY.animated) pY.AddOrSetKey(localT, vy / scaleY, InterpType::Linear);
        else pY.defaultValue = vy / scaleY;
    }

    DrawKeyNavCluster(state, clip, pX, localT, p0.x + leftW, cy, true, defX, dl);
    (void)defY;
    rows.push_back({ id, &pX, p0.y, p0.y + kRowH, false, false, scaleX });
    ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + kRowH));
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
    ImGui::PopID();
}

void DrawSingleParamRow(
    AppState& state,
    Clip& clip,
    const char* label,
    const char* id,
    KeyframedParam& param,
    double defaultVal,
    double minVal,
    double maxVal,
    float speed,
    const char* fmt,
    float leftW,
    std::vector<EcRowRef>& rows,
    float dispScale = 1.0f,
    bool showReset = true,
    bool disabled = false,
    bool forceShowStopwatchBlue = false)
{
    if (state.ecFilterKeyframedOnly && !param.animated) return;
    const TickTime localT = std::clamp<TickTime>(clip.SeqToLinearClipTime(state.playhead), 0, clip.duration);
    ImGui::PushID(id);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float cy = p0.y + kRowH * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(p0.x, p0.y + kRowH), ImVec2(p0.x + leftW, p0.y + kRowH), kEcHairline);

    const bool expanded = (state.expandedGraphParam == id);
    ImGui::SetCursorScreenPos(ImVec2(p0.x + 11.0f, p0.y + 1.0f));
    if (ImGui::InvisibleButton("##exp", ImVec2(14.0f, kRowH - 2.0f)) && !disabled) {
        state.expandedGraphParam = expanded ? "" : id;
        state.graphState.clipId = clip.id;
        state.graphState.paramName = id;
        state.graphState.valueFreeze.EndDrag();
        state.graphState.velocityFreeze.EndDrag();
    }
    DrawChevron(dl, state.assets, expanded, ImVec2(p0.x + 18.0f, cy), disabled ? kEcIconDis : kEcIconNorm);

    const bool swBlue = param.animated || forceShowStopwatchBlue;
    ImGui::SetCursorScreenPos(ImVec2(p0.x + 26.0f, p0.y + 2.0f));
    if (ImGui::InvisibleButton("##sw", ImVec2(16.0f, kRowH - 4.0f)) && !disabled) {
        state.history.PushSnapshot(state.project);
        if (param.animated) {
            param.defaultValue = param.Evaluate(localT);
            param.animated = false;
            param.keys.clear();
        } else {
            param.AddOrSetKey(localT, param.defaultValue, InterpType::Linear);
        }
        state.MarkAudioDirty();
    }
    const ImU32 swCol = disabled ? kEcIconDis : (swBlue ? kEcBlue : (ImGui::IsItemHovered() ? kEcIconBright : kEcIconNorm));
    if (!DrawUiIcon(dl, state.assets, swBlue ? UiIcon::StopwatchOn : UiIcon::StopwatchOff, ImVec2(p0.x + 34.0f, cy), 13.0f, swCol)) {
        icons::DrawStopwatch(dl, ImVec2(p0.x + 34.0f, cy), 5.6f, swCol, swBlue);
    }
    if (ImGui::IsItemHovered() && !disabled) ImGui::SetTooltip("Toggle animation");

    dl->AddText(ImVec2(p0.x + 47.0f, p0.y + (kRowH - ImGui::GetFontSize()) * 0.5f), disabled ? kEcTextDis : kEcText, label);

    float cur = static_cast<float>(param.Evaluate(localT)) * dispScale;
    ImGui::SetCursorScreenPos(ImVec2(p0.x + ValColX(leftW), p0.y + 2.0f));
    if (DrawBorderlessValue("##val", 68.0f, cur, speed * dispScale,
                            static_cast<float>(minVal) * dispScale, static_cast<float>(maxVal) * dispScale,
                            fmt, disabled)) {
        if (ImGui::IsItemActivated()) state.history.PushSnapshot(state.project);
        const double rawVal = static_cast<double>(cur) / static_cast<double>(dispScale);
        if (param.animated) param.AddOrSetKey(localT, rawVal, InterpType::Linear);
        else param.defaultValue = rawVal;
        state.MarkAudioDirty();
    }

    if (!disabled) {
        DrawKeyNavCluster(state, clip, param, localT, p0.x + leftW, cy, showReset, defaultVal, dl, forceShowStopwatchBlue);
    }
    rows.push_back({ id, &param, p0.y, p0.y + kRowH, false, false, dispScale });
    ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + kRowH));
    ImGui::Dummy(ImVec2(0.0f, 0.0f));

    // Stacked Value & Velocity Graph sub-rows
    if (expanded) {
        auto [vMinAuto, vMaxAuto] = param.ValueBounds();
        auto [velMinAuto, velMaxAuto] = param.VelocityBounds();
        auto [vMin, vMax] = state.graphState.valueFreeze.ResolveRange(vMinAuto, vMaxAuto);
        auto [velMin, velMax] = state.graphState.velocityFreeze.ResolveRange(velMinAuto, velMaxAuto);

        auto drawVertRangeBadge = [&](float topY, float h) {
            const float bx0 = leftW - 13.0f, bx1 = leftW - 3.0f;
            const float bcy = topY + h * 0.5f;
            const float bcx = (bx0 + bx1) * 0.5f;
            dl->AddRect(ImVec2(bx0, bcy - 7.0f), ImVec2(bx1, bcy + 7.0f), IM_COL32(115, 115, 122, 255), 1.5f);
            dl->AddTriangleFilled(ImVec2(bcx, bcy - 5.0f), ImVec2(bcx - 2.5f, bcy - 1.5f), ImVec2(bcx + 2.5f, bcy - 1.5f), IM_COL32(180, 180, 188, 255));
            dl->AddTriangleFilled(ImVec2(bcx, bcy + 5.0f), ImVec2(bcx - 2.5f, bcy + 1.5f), ImVec2(bcx + 2.5f, bcy + 1.5f), IM_COL32(180, 180, 188, 255));
        };

        const ImVec2 vg0 = ImGui::GetCursorScreenPos();
        dl->AddLine(ImVec2(vg0.x, vg0.y + kValGraphH), ImVec2(vg0.x + leftW, vg0.y + kValGraphH), kEcHairline);
        char sMax[24], sMin[24];
        std::snprintf(sMax, sizeof(sMax), "%.1f", vMax * dispScale);
        std::snprintf(sMin, sizeof(sMin), "%.1f", vMin * dispScale);
        dl->AddText(ImVec2(vg0.x + leftW - 44.0f, vg0.y + 2.0f), kEcBlue, sMax);
        dl->AddText(ImVec2(vg0.x + leftW - 44.0f, vg0.y + kValGraphH - 16.0f), kEcBlue, sMin);
        drawVertRangeBadge(vg0.y, kValGraphH);

        const float slX0 = vg0.x + 14.0f;
        const float slX1 = vg0.x + std::max(60.0f, leftW - 58.0f);
        const float slY = vg0.y + kValGraphH * 0.52f;
        const float slMin = (std::fabs(maxVal - minVal) > 500.0) ? static_cast<float>(minVal * dispScale) : 0.0f;
        const float slMax = (std::fabs(maxVal - minVal) > 500.0) ? static_cast<float>(maxVal * dispScale) : std::max(200.0f, static_cast<float>(vMax * dispScale));
        float slv = static_cast<float>(param.Evaluate(localT)) * dispScale;
        const float slFrac = std::clamp((slv - slMin) / std::max(1e-4f, slMax - slMin), 0.0f, 1.0f);
        const float knobX = slX0 + (slX1 - slX0) * slFrac;
        char lblLo[16], lblHi[16];
        std::snprintf(lblLo, sizeof(lblLo), "%.1f", slMin);
        std::snprintf(lblHi, sizeof(lblHi), "%.1f", slMax);
        dl->AddText(ImVec2(slX0, slY - 17.0f), kEcTextDim, lblLo);
        dl->AddText(ImVec2(slX1 - 30.0f, slY - 17.0f), kEcTextDim, lblHi);
        dl->AddLine(ImVec2(slX0, slY), ImVec2(slX1, slY), IM_COL32(92, 92, 96, 255), 1.2f);
        dl->AddCircleFilled(ImVec2(knobX, slY), 4.2f, IM_COL32(30, 30, 32, 255), 14);
        dl->AddCircle(ImVec2(knobX, slY), 4.2f, IM_COL32(226, 226, 232, 255), 14, 1.4f);

        ImGui::SetCursorScreenPos(ImVec2(slX0, slY - 8.0f));
        ImGui::InvisibleButton("##inlSl", ImVec2(std::max(20.0f, slX1 - slX0), 16.0f));
        if (ImGui::IsItemActivated()) state.history.PushSnapshot(state.project);
        if (ImGui::IsItemActive()) {
            const float nf = std::clamp((ImGui::GetIO().MousePos.x - slX0) / std::max(1.0f, slX1 - slX0), 0.0f, 1.0f);
            const double raw = static_cast<double>(slMin + nf * (slMax - slMin)) / static_cast<double>(dispScale);
            if (param.animated) param.AddOrSetKey(localT, raw, InterpType::Linear);
            else param.defaultValue = raw;
            state.MarkAudioDirty();
        }
        rows.push_back({ id, &param, vg0.y, vg0.y + kValGraphH, true, false, dispScale });
        ImGui::SetCursorScreenPos(ImVec2(vg0.x, vg0.y + kValGraphH));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));

        const ImVec2 lg0 = ImGui::GetCursorScreenPos();
        dl->AddLine(ImVec2(lg0.x, lg0.y + kVelGraphH), ImVec2(lg0.x + leftW, lg0.y + kVelGraphH), kEcHairline);
        const double curVel = param.EvaluateVelocity(localT) * dispScale;
        char velTxt[64];
        std::snprintf(velTxt, sizeof(velTxt), "Velocity: %.1f / second", curVel);
        dl->AddText(ImVec2(lg0.x + std::max(20.0f, leftW * 0.25f), lg0.y + kVelGraphH * 0.36f), kEcTextDim, velTxt);
        char lvMax[24], lvMin[24];
        std::snprintf(lvMax, sizeof(lvMax), "%.1f", velMax * dispScale);
        std::snprintf(lvMin, sizeof(lvMin), "%.1f", velMin * dispScale);
        dl->AddText(ImVec2(lg0.x + leftW - 44.0f, lg0.y + 2.0f), kEcBlue, lvMax);
        dl->AddText(ImVec2(lg0.x + leftW - 44.0f, lg0.y + kVelGraphH - 16.0f), kEcBlue, lvMin);
        drawVertRangeBadge(lg0.y, kVelGraphH);
        rows.push_back({ id, &param, lg0.y, lg0.y + kVelGraphH, false, true, dispScale });
        ImGui::SetCursorScreenPos(ImVec2(lg0.x, lg0.y + kVelGraphH));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }

    ImGui::PopID();
}

} // namespace

void DrawEffectControlsView(AppState& state) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    static bool s_ecVisible = true;
    s_ecVisible = ImGui::Begin("Effect Controls###Inspector", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    if (!s_ecVisible) {
        ImGui::End();
        ImGui::PopStyleVar();
        return;
    }

    const ImVec2 h0 = ImGui::GetCursorScreenPos();
    const float fullW = ImGui::GetContentRegionAvail().x;
    const float fullH = ImGui::GetContentRegionAvail().y;
    ImDrawList* topDl = ImGui::GetWindowDrawList();
    topDl->AddRectFilled(h0, ImVec2(h0.x + fullW, h0.y + fullH), kEcBgPanel);

    Clip* clip = (state.primarySelectedClipId != 0)
                     ? state.project.sequence.FindClipById(state.primarySelectedClipId)
                     : nullptr;

    auto drawFooter = [&]() {
        const ImVec2 b0(h0.x, h0.y + fullH - kFooterH);
        topDl->AddRectFilled(b0, ImVec2(h0.x + fullW, b0.y + kFooterH), kEcBgFooter);
        topDl->AddLine(b0, ImVec2(h0.x + fullW, b0.y), kEcBorder);
        topDl->AddText(ImVec2(b0.x + 12.0f, b0.y + 6.0f), clip ? kEcBlue : kEcTextDis,
                       FormatTimecode(state.playhead, state.project.sequence.fps).c_str());

        auto footBtn = [&](const char* id, float offRight, UiIcon ic, bool active, const char* tip) -> bool {
            const ImVec2 fp(h0.x + fullW - offRight, b0.y + 3.0f);
            ImGui::SetCursorScreenPos(fp);
            const bool clk = ImGui::InvisibleButton(id, ImVec2(20.0f, 20.0f));
            const bool hov = ImGui::IsItemHovered();
            if (active) topDl->AddRectFilled(fp, ImVec2(fp.x + 20.0f, fp.y + 20.0f), IM_COL32(6, 108, 231, 80), 3.0f);
            else if (hov) topDl->AddRectFilled(fp, ImVec2(fp.x + 20.0f, fp.y + 20.0f), kColBgHover, 3.0f);
            if (!DrawUiIcon(topDl, state.assets, ic, ImVec2(fp.x + 10.0f, fp.y + 10.0f), 14.5f, active ? kEcBlue : (hov ? kEcIconBright : kEcIconNorm))) {
                const ImVec2 fc(fp.x + 10.0f, fp.y + 10.0f);
                const ImU32 fcol = active ? kEcBlue : (hov ? kEcIconBright : kEcIconNorm);
                if (ic == UiIcon::Filter) icons::DrawFilterIcon(topDl, fc, 5.5f, fcol);
                else if (ic == UiIcon::PlayAudio) icons::DrawPlayAudioIcon(topDl, fc, 5.5f, fcol);
                else icons::DrawOpenInPanelIcon(topDl, fc, 5.5f, fcol);
            }
            if (hov) ImGui::SetTooltip("%s", tip);
            return clk;
        };
        if (footBtn("##ecFlt", 74.0f, UiIcon::Filter, state.ecFilterKeyframedOnly, "Filter Keyframed Properties Only")) {
            state.ecFilterKeyframedOnly = !state.ecFilterKeyframedOnly;
        }
        if (footBtn("##ecPa", 48.0f, UiIcon::PlayAudio, false, "Play Audio Preview")) {
            if (clip) state.TogglePlay();
        }
        if (footBtn("##ecPin", 24.0f, UiIcon::OpenInPanel, false, "Open in Timeline")) {
            if (clip) {
                state.SeekTo(clip->timelineStart);
                state.SetToast("Jumped to clip start");
            }
        }
    };

    if (!clip) {
        const float leftW = std::max(180.0f, fullW * 0.57f);
        topDl->AddLine(ImVec2(h0.x + leftW, h0.y), ImVec2(h0.x + leftW, h0.y + fullH - kFooterH), kEcBorder);
        topDl->AddText(ImVec2(h0.x + 12.0f, h0.y + 10.0f), kEcTextDis, "(no clip selected)");
        if (!DrawUiIcon(topDl, state.assets, UiIcon::SplitView, ImVec2(h0.x + leftW - 14.0f, h0.y + 18.0f), 14.0f, kEcIconNorm)) {
            icons::DrawSplitViewIcon(topDl, ImVec2(h0.x + leftW - 14.0f, h0.y + 18.0f), 5.6f, kEcIconNorm);
        }
        drawFooter();
        ImGui::End();
        ImGui::PopStyleVar();
        return;
    }

    const MediaAsset* asset = state.project.FindAsset(clip->assetId);
    const bool showVideo = !asset || asset->hasVideo;
    const bool showAudio = !asset || asset->hasAudio;
    const float seqW = static_cast<float>(std::max(1, state.project.sequence.width));
    const float seqH = static_cast<float>(std::max(1, state.project.sequence.height));

    const float leftW = state.ecShowTimeline ? std::max(320.0f, fullW * 0.58f) : fullW;
    const float rightW = state.ecShowTimeline ? std::max(120.0f, fullW - leftW - 1.0f) : 0.0f;
    const float bodyH = std::max(60.0f, fullH - kHeaderTopH - kFooterH);
    const float rightBodyH = std::max(40.0f, bodyH - kScrollRailH);
    const float topRelY = ImGui::GetCursorPosY();
    const float ecPadX = 10.0f;

    // ---------- Top Left Source · <clip> / <seq> · <clip> Pill Header ----------
    topDl->AddRectFilled(h0, ImVec2(h0.x + leftW, h0.y + kHeaderTopH), kEcBgHeader);
    topDl->AddLine(ImVec2(h0.x, h0.y + kHeaderTopH), ImVec2(h0.x + leftW, h0.y + kHeaderTopH), kEcBorder);

    const float pillAvail = std::max(140.0f, leftW - 44.0f);
    const float pillW = pillAvail * 0.49f;
    const ImVec2 sp0(h0.x + 8.0f, h0.y + 8.0f);
    const ImVec2 sp1(sp0.x + pillW, h0.y + 30.0f);
    const float pillTextY = sp0.y + std::max(1.0f, (22.0f - ImGui::GetFontSize()) * 0.5f);
    topDl->AddRectFilled(sp0, sp1, IM_COL32(22, 22, 24, 255), 3.0f);
    topDl->AddRect(sp0, sp1, IM_COL32(58, 58, 62, 255), 3.0f);
    if (!DrawUiIcon(topDl, state.assets, UiIcon::EcSourcePill, ImVec2(sp0.x + 12.0f, sp0.y + 11.0f), 13.5f, kEcTextDim)) {
        icons::DrawFilmIcon(topDl, ImVec2(sp0.x + 12.0f, sp0.y + 11.0f), 5.2f, kEcTextDim);
    }
    topDl->PushClipRect(ImVec2(sp0.x + 22.0f, sp0.y), ImVec2(sp1.x - 6.0f, sp1.y), true);
    topDl->AddText(ImVec2(sp0.x + 23.0f, pillTextY), kEcTextDim, ("Source \xc2\xb7 " + clip->name).c_str());
    topDl->PopClipRect();

    const ImVec2 qp0(sp1.x + 4.0f, h0.y + 8.0f);
    const ImVec2 qp1(qp0.x + pillW, h0.y + 30.0f);
    topDl->AddRectFilled(qp0, qp1, IM_COL32(61, 61, 64, 255), 3.0f);
    if (!DrawUiIcon(topDl, state.assets, UiIcon::EcSeqPill, ImVec2(qp0.x + 12.0f, qp0.y + 11.0f), 13.5f, kEcText)) {
        icons::DrawNewSequenceIcon(topDl, ImVec2(qp0.x + 12.0f, qp0.y + 11.0f), 5.2f, kEcText);
    }
    topDl->PushClipRect(ImVec2(qp0.x + 22.0f, qp0.y), ImVec2(qp1.x - 10.0f, qp1.y), true);
    topDl->AddText(ImVec2(qp0.x + 23.0f, pillTextY), kEcText, (state.project.sequence.name + " \xc2\xb7 " + clip->name).c_str());
    topDl->PopClipRect();
    topDl->AddTriangleFilled(ImVec2(qp1.x - 6.0f, qp1.y - 3.0f), ImVec2(qp1.x - 3.0f, qp1.y - 3.0f), ImVec2(qp1.x - 3.0f, qp1.y - 6.0f), kEcText);

    // Split View toggle button (◧)
    const ImVec2 svP0(h0.x + leftW - 24.0f, h0.y + 9.0f);
    ImGui::SetCursorScreenPos(svP0);
    if (ImGui::InvisibleButton("##ecSplit", ImVec2(20.0f, 20.0f))) state.ecShowTimeline = !state.ecShowTimeline;
    const bool svHov = ImGui::IsItemHovered();
    if (svHov) topDl->AddRectFilled(svP0, ImVec2(svP0.x + 20.0f, svP0.y + 20.0f), kColBgHover, 2.5f);
    if (!DrawUiIcon(topDl, state.assets, UiIcon::SplitView, ImVec2(svP0.x + 10.0f, svP0.y + 10.0f), 14.0f,
                    state.ecShowTimeline ? kEcIconBright : kEcTextDim)) {
        icons::DrawSplitViewIcon(topDl, ImVec2(svP0.x + 10.0f, svP0.y + 10.0f), 5.6f, state.ecShowTimeline ? kEcIconBright : kEcTextDim);
    }
    if (svHov) ImGui::SetTooltip("Show / Hide Keyframe Timeline");

    // ---------- Top Right Ruler + Solid Blue Clip Span Bar ----------
    const ImVec2 rh0(h0.x + leftW + 1.0f, h0.y);
    const float rOriginX = rh0.x + ecPadX;
    float cbX0 = rh0.x, cbX1 = rh0.x;
    if (state.ecShowTimeline) {
        topDl->AddRectFilled(rh0, ImVec2(rh0.x + rightW, rh0.y + kRulerH), kEcBgHeader);
        topDl->AddRectFilled(ImVec2(rh0.x, rh0.y + kRulerH), ImVec2(rh0.x + rightW, rh0.y + kHeaderTopH), IM_COL32(30, 30, 32, 255));
        cbX0 = std::max(rh0.x, EcTickToX(clip->timelineStart, state.ecScrollTick, state.ecSecPerPx, rOriginX));
        cbX1 = std::min(rh0.x + rightW - 6.0f, EcTickToX(clip->TimelineEnd(), state.ecScrollTick, state.ecSecPerPx, rOriginX));
        if (cbX1 > cbX0) {
            topDl->AddRectFilled(ImVec2(cbX0, rh0.y + kRulerH), ImVec2(cbX1, rh0.y + kHeaderTopH), kEcClipBar);
            topDl->AddLine(ImVec2(cbX0, rh0.y + kRulerH), ImVec2(cbX1, rh0.y + kRulerH), kEcClipBarTop, 1.0f);
        }
        topDl->AddLine(ImVec2(rh0.x, rh0.y + kHeaderTopH), ImVec2(rh0.x + rightW, rh0.y + kHeaderTopH), kEcBorder);

        const double rawStep = std::max(0.1, state.ecSecPerPx * 96.0);
        const double steps[] = { 0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 30.0, 60.0 };
        double majSec = 60.0;
        for (double cs : steps) { if (cs >= rawStep) { majSec = cs; break; } }
        while (majSec < rawStep && majSec < 86400.0) majSec *= 2.0;
        const double sStart = std::floor(TicksToSeconds(state.ecScrollTick) / majSec) * majSec;
        const double sEnd = TicksToSeconds(EcXToTick(rh0.x + rightW, state.ecScrollTick, state.ecSecPerPx, rOriginX)) + majSec;
        topDl->PushClipRect(rh0, ImVec2(rh0.x + rightW - 4.0f, rh0.y + kRulerH), true);
        int ecRulerGuard = 0;
        for (double s = sStart; s <= sEnd && ecRulerGuard < 2000; s += majSec, ++ecRulerGuard) {
            const float tx = EcTickToX(SecondsToTicks(s), state.ecScrollTick, state.ecSecPerPx, rOriginX);
            if (tx >= rh0.x + 2.0f && tx <= rh0.x + rightW - 8.0f) {
                topDl->AddLine(ImVec2(tx, rh0.y + kRulerH - 6.0f), ImVec2(tx, rh0.y + kRulerH), kEcTextDim);
                const std::string tc = FormatTimecode(SecondsToTicks(s), state.project.sequence.fps);
                const ImVec2 tsz = ImGui::CalcTextSize(tc.c_str());
                const float lx = (s <= 1e-6) ? std::max(rh0.x + 4.0f, tx - tsz.x * 0.5f) : (tx - tsz.x * 0.5f);
                if (lx >= rh0.x + 2.0f && lx + tsz.x <= rh0.x + rightW - 4.0f) {
                    topDl->AddText(ImVec2(lx, rh0.y + (kRulerH - ImGui::GetFontSize()) * 0.5f), kEcTextDim, tc.c_str());
                }
            }
            for (int m = 1; m < 6; ++m) {
                const float mx = EcTickToX(SecondsToTicks(s + majSec * m / 6.0), state.ecScrollTick, state.ecSecPerPx, rOriginX);
                if (mx >= rh0.x && mx <= rh0.x + rightW - 6.0f) {
                    topDl->AddLine(ImVec2(mx, rh0.y + kRulerH - 3.0f), ImVec2(mx, rh0.y + kRulerH), kEcTextDis);
                }
            }
        }
        topDl->PopClipRect();
    }

    // ---------- LEFT PANE: Pixel-Perfect Parameter Tree ----------
    std::vector<EcRowRef> rows;
    ImGui::SetCursorPos(ImVec2(0.0f, topRelY + kHeaderTopH));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.110f, 0.110f, 0.118f, 1.0f));
    ImGui::BeginChild("##EcLeft", ImVec2(leftW, bodyH), false, ImGuiWindowFlags_NoScrollbar);
    ImDrawList* ldl = ImGui::GetWindowDrawList();

    if (showVideo) {
        if (DrawSectionBar(state.assets, "Video", &state.ecVideoSectionOpen, false, leftW, rows)) {
            if (clip->IsTextClip()) {
                static bool s_ecTextOpen = true;
                DrawGroupHeader(state.assets, "Text", &s_ecTextOpen, leftW, rows, nullptr, [&]() {
                    state.history.PushSnapshot(state.project);
                    clip->text = TextParams{};
                    clip->text.enabled = true;
                });
                if (s_ecTextOpen) {
                    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f, 3.0f));
                    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 4.0f));
                    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.086f, 0.086f, 0.090f, 1.0f));
                    ImGui::Indent(10.0f);

                    char textBuf[1024]{};
                    std::snprintf(textBuf, sizeof(textBuf), "%s", clip->text.text.c_str());
                    ImGui::SetNextItemWidth(leftW - 24.0f);
                    if (ImGui::InputTextMultiline("##txtContent", textBuf, sizeof(textBuf), ImVec2(leftW - 24.0f, 54.0f))) {
                        clip->text.text = textBuf;
                        clip->name = clip->text.text.empty() ? "Text" : clip->text.text;
                    }

                    static const char* kFonts[] = { "Segoe UI", "Arial", "Bahnschrift", "Calibri", "Consolas", "Georgia", "Impact", "Trebuchet MS", "Verdana" };
                    int fontIdx = 0;
                    for (int fi = 0; fi < 9; ++fi) {
                        if (clip->text.fontFamily == kFonts[fi]) { fontIdx = fi; break; }
                    }
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextDisabled("Font"); ImGui::SameLine(58.0f);
                    if (icons::DrawStudioCombo("##txtFont", &fontIdx, kFonts, 9, leftW - 76.0f)) {
                        state.history.PushSnapshot(state.project);
                        clip->text.fontFamily = kFonts[fontIdx];
                    }

                    ImGui::AlignTextToFramePadding();
                    ImGui::TextDisabled("Size"); ImGui::SameLine(58.0f);
                    ImGui::SetNextItemWidth(leftW - 76.0f);
                    ImGui::DragFloat("##txtSize", &clip->text.fontSize, 1.0f, 12.0f, 320.0f, "%.0f px");

                    ImGui::Checkbox("Bold", &clip->text.bold);
                    ImGui::SameLine();
                    ImGui::Checkbox("Italic", &clip->text.italic);

                    static const char* kAligns[] = { "Left", "Center", "Right" };
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextDisabled("Align"); ImGui::SameLine(58.0f);
                    icons::DrawStudioCombo("##txtAlign", &clip->text.alignment, kAligns, 3, leftW - 76.0f);

                    ImGui::AlignTextToFramePadding();
                    ImGui::TextDisabled("Fill"); ImGui::SameLine(58.0f);
                    ImGui::ColorEdit4("##txtFill", clip->text.color, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaPreviewHalf);

                    ImGui::Checkbox("Stroke", &clip->text.strokeEnabled);
                    if (clip->text.strokeEnabled) {
                        ImGui::SameLine();
                        ImGui::ColorEdit4("##txtStrCol", clip->text.strokeColor, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaPreviewHalf);
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(leftW - 150.0f);
                        ImGui::DragFloat("##txtStrW", &clip->text.strokeWidth, 0.25f, 0.5f, 32.0f, "%.1f");
                    }

                    ImGui::Checkbox("Shadow", &clip->text.shadowEnabled);
                    if (clip->text.shadowEnabled) {
                        ImGui::SameLine();
                        ImGui::ColorEdit4("##txtShCol", clip->text.shadowColor, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaPreviewHalf);
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(52.0f);
                        ImGui::DragFloat("##txtShX", &clip->text.shadowOffsetX, 0.5f, -40.0f, 40.0f, "X:%.0f");
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(52.0f);
                        ImGui::DragFloat("##txtShY", &clip->text.shadowOffsetY, 0.5f, -40.0f, 40.0f, "Y:%.0f");
                    }

                    ImGui::Checkbox("Background", &clip->text.bgEnabled);
                    if (clip->text.bgEnabled) {
                        ImGui::SameLine();
                        ImGui::ColorEdit4("##txtBgCol", clip->text.bgColor, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaPreviewHalf);
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(leftW - 170.0f);
                        ImGui::DragFloat("##txtBgPad", &clip->text.bgPadding, 0.5f, 0.0f, 80.0f, "Pad:%.0f");
                    }

                    ImGui::Unindent(10.0f);
                    ImGui::PopStyleColor();
                    ImGui::PopStyleVar(2);
                    ImGui::Spacing();
                }
            }

            // Unassigned Masks row
            {
                const ImVec2 um0 = ImGui::GetCursorScreenPos();
                const float cy = um0.y + kRowH * 0.5f;
                ldl->AddLine(ImVec2(um0.x, um0.y + kRowH), ImVec2(um0.x + leftW, um0.y + kRowH), kEcHairline);
                DrawChevron(ldl, state.assets, state.ecUnassignedMasksOpen, ImVec2(um0.x + 10.0f, cy), kEcIconNorm);
                ldl->AddText(ImVec2(um0.x + 22.0f, um0.y + 4.0f), kEcText, "Unassigned Masks");
                const ImVec2 cb0(um0.x + leftW - 58.0f, um0.y + 2.5f);
                const ImVec2 cb1(um0.x + leftW - 6.0f, um0.y + kRowH - 2.5f);
                ldl->AddRectFilled(cb0, cb1, kEcBgPanel, 4.0f);
                ldl->AddRect(cb0, cb1, IM_COL32(58, 58, 62, 255), 4.0f);
                ldl->AddText(ImVec2(cb0.x + 8.0f, cb0.y + 1.5f), IM_COL32(110, 110, 115, 255), "Clear all");
                rows.push_back({ "umasks", nullptr, um0.y, um0.y + kRowH, false, false, 1.0f });
                ImGui::SetCursorScreenPos(ImVec2(um0.x, um0.y + kRowH));
                ImGui::Dummy(ImVec2(0.0f, 0.0f));
            }

            if (DrawGroupHeader(state.assets, "Motion", &state.ecMotionOpen, leftW, rows, nullptr, [&]() {
                state.history.PushSnapshot(state.project);
                clip->transform.posX.defaultValue = 0.5; clip->transform.posY.defaultValue = 0.5;
                clip->transform.scaleX.defaultValue = 100.0; clip->transform.scaleY.defaultValue = 100.0;
                clip->transform.uniformScale = true; clip->transform.rotation.defaultValue = 0.0;
                clip->transform.anchorX.defaultValue = 0.5; clip->transform.anchorY.defaultValue = 0.5;
                clip->transform.antiFlicker.defaultValue = 0.0; clip->transform.shutterAngle = 0.0;
                clip->crop.left.defaultValue = clip->crop.top.defaultValue = clip->crop.right.defaultValue = clip->crop.bottom.defaultValue = 0.0;
            })) {
                state.showMotionOverlay = true;
            }
            if (state.ecMotionOpen) {
                DrawPairedParamRow(state, *clip, "Position", "pos", clip->transform.posX, clip->transform.posY, seqW, seqH, 0.5, 0.5, leftW, rows);
                DrawSingleParamRow(state, *clip, "Scale", "scaleX", clip->transform.scaleX, 100.0, 1.0, 1000.0, 0.5f, "%.1f", leftW, rows);
                DrawSingleParamRow(state, *clip, "Scale Width", "scaleY", clip->transform.scaleY, 100.0, 1.0, 1000.0, 0.5f, "%.1f", leftW, rows, 1.0f, true, clip->transform.uniformScale);

                // Uniform Scale row with checkbox + right Reset
                {
                    const ImVec2 u0 = ImGui::GetCursorScreenPos();
                    const float cy = u0.y + kRowH * 0.5f;
                    ldl->AddLine(ImVec2(u0.x, u0.y + kRowH), ImVec2(u0.x + leftW, u0.y + kRowH), kEcHairline);
                    const float cx0 = u0.x + ValColX(leftW);
                    DrawStyledCheckbox("##uniSc", ImVec2(cx0, u0.y + 4.0f), clip->transform.uniformScale, ldl, true);
                    ldl->AddText(ImVec2(cx0 + 20.0f, u0.y + 4.0f), kEcText, "Uniform Scale");
                    if (DrawResetButton(state.assets, ldl, "##ur", u0.x + leftW - 14.0f, cy)) {
                        clip->transform.uniformScale = true;
                    }
                    rows.push_back({ "uni", nullptr, u0.y, u0.y + kRowH, false, false, 1.0f });
                    ImGui::SetCursorScreenPos(ImVec2(u0.x, u0.y + kRowH));
                    ImGui::Dummy(ImVec2(0.0f, 0.0f));
                }

                DrawSingleParamRow(state, *clip, "Rotation", "rot", clip->transform.rotation, 0.0, -3600.0, 3600.0, 0.5f, "%.1f", leftW, rows);
                DrawPairedParamRow(state, *clip, "Anchor Point", "anchor", clip->transform.anchorX, clip->transform.anchorY, seqW, seqH, 0.5, 0.5, leftW, rows);
                DrawSingleParamRow(state, *clip, "Anti-flicker Filter", "aflick", clip->transform.antiFlicker, 0.0, 0.0, 1.0, 0.01f, "%.2f", leftW, rows);
                DrawSingleParamRow(state, *clip, "Crop Left", "cropL", clip->crop.left, 0.0, 0.0, 99.0, 0.3f, "%.1f %%", leftW, rows);
                DrawSingleParamRow(state, *clip, "Crop Top", "cropT", clip->crop.top, 0.0, 0.0, 99.0, 0.3f, "%.1f %%", leftW, rows);
                DrawSingleParamRow(state, *clip, "Crop Right", "cropR", clip->crop.right, 0.0, 0.0, 99.0, 0.3f, "%.1f %%", leftW, rows);
                DrawSingleParamRow(state, *clip, "Crop Bottom", "cropB", clip->crop.bottom, 0.0, 0.0, 99.0, 0.3f, "%.1f %%", leftW, rows);

                // Shutter Angle row (static double, matches screenshot!)
                {
                    const ImVec2 s0 = ImGui::GetCursorScreenPos();
                    const float cy = s0.y + kRowH * 0.5f;
                    ldl->AddLine(ImVec2(s0.x, s0.y + kRowH), ImVec2(s0.x + leftW, s0.y + kRowH), kEcHairline);
                    DrawChevron(ldl, state.assets, false, ImVec2(s0.x + 18.0f, cy), kEcIconNorm);
                    if (!DrawUiIcon(ldl, state.assets, UiIcon::StopwatchOff, ImVec2(s0.x + 34.0f, cy), 13.0f, kEcIconNorm)) {
                        icons::DrawStopwatch(ldl, ImVec2(s0.x + 34.0f, cy), 5.2f, kEcIconNorm, false);
                    }
                    ldl->AddText(ImVec2(s0.x + 47.0f, s0.y + 4.0f), kEcText, "Shutter Angle");
                    float sh = static_cast<float>(clip->transform.shutterAngle);
                    ImGui::SetCursorScreenPos(ImVec2(s0.x + ValColX(leftW), s0.y + 2.0f));
                    if (DrawBorderlessValue("##sh", 56.0f, sh, 1.0f, 0.0f, 360.0f, "%.1f")) clip->transform.shutterAngle = sh;
                    if (DrawResetButton(state.assets, ldl, "##shr", s0.x + leftW - 14.0f, cy)) clip->transform.shutterAngle = 0.0;
                    rows.push_back({ "shutter", nullptr, s0.y, s0.y + kRowH, false, false, 1.0f });
                    ImGui::SetCursorScreenPos(ImVec2(s0.x, s0.y + kRowH));
                    ImGui::Dummy(ImVec2(0.0f, 0.0f));
                }
            }

            DrawGroupHeader(state.assets, "Opacity", &state.ecOpacityOpen, leftW, rows, nullptr, [&]() {
                state.history.PushSnapshot(state.project);
                clip->transform.opacity.defaultValue = 100.0;
                clip->blendMode = BlendMode::Normal;
            });
            if (state.ecOpacityOpen) {
                DrawSingleParamRow(state, *clip, "Opacity", "opacity", clip->transform.opacity, 100.0, 0.0, 100.0, 0.5f, "%.1f %%", leftW, rows);
                const ImVec2 b0 = ImGui::GetCursorScreenPos();
                const float cy = b0.y + kRowH * 0.5f;
                ldl->AddLine(ImVec2(b0.x, b0.y + kRowH), ImVec2(b0.x + leftW, b0.y + kRowH), kEcHairline);
                ldl->AddText(ImVec2(b0.x + 47.0f, b0.y + 4.0f), kEcText, "Blend Mode");
                ImGui::SetCursorScreenPos(ImVec2(b0.x + ValColX(leftW), b0.y + 2.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5.0f, 1.5f));
                ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.086f, 0.086f, 0.094f, 1.0f));
                ImGui::SetNextItemWidth(std::max(84.0f, leftW - ValColX(leftW) - 42.0f));
                const char* blendNames[] = { "Normal", "Add", "Multiply", "Screen", "Overlay" };
                int bm = static_cast<int>(clip->blendMode);
                if (ImGui::Combo("##blend", &bm, blendNames, 5)) {
                    state.history.PushSnapshot(state.project);
                    clip->blendMode = static_cast<BlendMode>(bm);
                }
                ImGui::PopStyleColor();
                ImGui::PopStyleVar(2);
                if (DrawResetButton(state.assets, ldl, "##bmr", b0.x + leftW - 14.0f, cy)) clip->blendMode = BlendMode::Normal;
                rows.push_back({ "blend", nullptr, b0.y, b0.y + kRowH, false, false, 1.0f });
                ImGui::SetCursorScreenPos(ImVec2(b0.x, b0.y + kRowH));
                ImGui::Dummy(ImVec2(0.0f, 0.0f));
            }

            DrawGroupHeader(state.assets, "Time Remapping", &state.ecVideoTrOpen, leftW, rows, &clip->transform.timeRemapEnabled);
            if (state.ecVideoTrOpen) {
                DrawSingleParamRow(state, *clip, "Speed", "vidSpeed", clip->transform.speedPercent, 100.0, 5.0, 800.0, 1.0f, "%.2f%%",
                                   leftW, rows, 1.0f, false, false, true);
            }

            if (clip->colorGrade.enabled || state.ecColorOpen) {
                DrawGroupHeader(state.assets, "Color Grading", &state.ecColorOpen, leftW, rows, &clip->colorGrade.enabled);
                if (state.ecColorOpen) {
                    DrawSingleParamRow(state, *clip, "Exposure", "colExp", clip->colorGrade.exposure, 0.0, -4.0, 4.0, 0.02f, "%.2f", leftW, rows);
                    DrawSingleParamRow(state, *clip, "Contrast", "colCon", clip->colorGrade.contrast, 0.0, -100.0, 100.0, 0.5f, "%.1f", leftW, rows);
                    DrawSingleParamRow(state, *clip, "Saturation", "colSat", clip->colorGrade.saturation, 100.0, 0.0, 200.0, 0.5f, "%.1f%%", leftW, rows);
                    DrawSingleParamRow(state, *clip, "Temperature", "colTemp", clip->colorGrade.temperature, 0.0, -100.0, 100.0, 0.5f, "%.1f", leftW, rows);
                    DrawSingleParamRow(state, *clip, "Tint", "colTint", clip->colorGrade.tint, 0.0, -100.0, 100.0, 0.5f, "%.1f", leftW, rows);
                }
            }
            if (clip->blur.enabled || state.ecBlurOpen) {
                DrawGroupHeader(state.assets, "Gaussian Blur", &state.ecBlurOpen, leftW, rows, &clip->blur.enabled);
                if (state.ecBlurOpen) {
                    DrawSingleParamRow(state, *clip, "Blurriness", "blurRad", clip->blur.radius, 0.0, 0.0, 60.0, 0.25f, "%.1f", leftW, rows);
                }
            }
        }
    }

    if (showAudio) {
        if (DrawSectionBar(state.assets, "Audio 1", &state.ecAudioSectionOpen, true, leftW, rows)) {
            DrawGroupHeader(state.assets, "Time Remapping", &state.ecAudioTrOpen, leftW, rows, &clip->audio.timeRemapEnabled);
            if (state.ecAudioTrOpen) {
                DrawSingleParamRow(state, *clip, "Speed", "speedPct", clip->audio.speedPercent, 100.0, -400.0, 400.0, 1.0f, "%.2f%%",
                                   leftW, rows, 1.0f, false, false, true);
                if (clip->audio.timeRemapEnabled) {
                    const ImVec2 m0 = ImGui::GetCursorScreenPos();
                    ldl->AddLine(ImVec2(m0.x, m0.y + kRowH), ImVec2(m0.x + leftW, m0.y + kRowH), kEcHairline);
                    if (DrawStyledCheckbox("##apitch", ImVec2(m0.x + ValColX(leftW), m0.y + 4.0f), clip->audio.maintainPitch, ldl, true)) {
                        state.history.PushSnapshot(state.project);
                        state.MarkAudioDirty();
                    }
                    ldl->AddText(ImVec2(m0.x + 47.0f, m0.y + 4.0f), kEcText, "Maintain Pitch");
                    rows.push_back({ "apitch", nullptr, m0.y, m0.y + kRowH, false, false, 1.0f });
                    ImGui::SetCursorScreenPos(ImVec2(m0.x, m0.y + kRowH));
                    ImGui::Dummy(ImVec2(0.0f, 0.0f));
                }
            }
            DrawGroupHeader(state.assets, "Volume", &state.ecVolumeOpen, leftW, rows, nullptr, [&]() {
                state.history.PushSnapshot(state.project);
                clip->audio.muted = false;
                clip->audio.volumeDb.defaultValue = 0.0;
                state.MarkAudioDirty();
            });
            if (state.ecVolumeOpen) {
                const ImVec2 m0 = ImGui::GetCursorScreenPos();
                const float cy = m0.y + kRowH * 0.5f;
                ldl->AddLine(ImVec2(m0.x, m0.y + kRowH), ImVec2(m0.x + leftW, m0.y + kRowH), kEcHairline);
                if (!DrawUiIcon(ldl, state.assets, UiIcon::StopwatchOff, ImVec2(m0.x + 34.0f, cy), 13.0f, kEcIconNorm)) {
                    icons::DrawStopwatch(ldl, ImVec2(m0.x + 34.0f, cy), 5.2f, kEcIconNorm, false);
                }
                ldl->AddText(ImVec2(m0.x + 47.0f, m0.y + 4.0f), kEcText, "Mute");
                if (DrawStyledCheckbox("##amute", ImVec2(m0.x + ValColX(leftW), m0.y + 4.0f), clip->audio.muted, ldl, false)) {
                    state.MarkAudioDirty();
                }
                rows.push_back({ "amute", nullptr, m0.y, m0.y + kRowH, false, false, 1.0f });
                ImGui::SetCursorScreenPos(ImVec2(m0.x, m0.y + kRowH));
                ImGui::Dummy(ImVec2(0.0f, 0.0f));

                DrawSingleParamRow(state, *clip, "Level", "volDb", clip->audio.volumeDb, 0.0, -60.0, 12.0, 0.25f, "%.1f dB", leftW, rows);
            }
            DrawGroupHeader(state.assets, "Channel Volume", &state.ecChannelVolOpen, leftW, rows, nullptr, [&]() {});
            DrawGroupHeader(state.assets, "Panner", &state.ecPanOpen, leftW, rows);
            if (state.ecPanOpen) {
                DrawSingleParamRow(state, *clip, "Balance", "pan", clip->audio.pan, 0.0, -1.0, 1.0, 0.01f, "%.0f", leftW, rows, 100.0f);
            }
            if (clip->audio.lowpassEnabled || state.ecLowpassOpen) {
                DrawGroupHeader(state.assets, "Lowpass", &state.ecLowpassOpen, leftW, rows, &clip->audio.lowpassEnabled);
                if (state.ecLowpassOpen) {
                    DrawSingleParamRow(state, *clip, "Cutoff", "lpCut", clip->audio.lowpassCutoffHz, 20000.0, 40.0, 20000.0, 20.0f, "%.0f Hz", leftW, rows);
                }
            }
            if (clip->audio.highpassEnabled || state.ecHighpassOpen) {
                DrawGroupHeader(state.assets, "Highpass", &state.ecHighpassOpen, leftW, rows, &clip->audio.highpassEnabled);
                if (state.ecHighpassOpen) {
                    DrawSingleParamRow(state, *clip, "Cutoff", "hpCut", clip->audio.highpassCutoffHz, 20.0, 20.0, 12000.0, 10.0f, "%.0f Hz", leftW, rows);
                }
            }
        }
    }
    state.ecScrollY = ImGui::GetScrollY();
    ImGui::EndChild();
    ImGui::PopStyleColor();

    if (state.ecShowTimeline) {
        topDl->AddLine(ImVec2(h0.x + leftW, h0.y), ImVec2(h0.x + leftW, h0.y + fullH - kFooterH), kEcBorder);

        // ---------- RIGHT PANE: Row Hairlines + Keyframe Timeline ----------
        ImGui::SetCursorPos(ImVec2(leftW + 1.0f, topRelY + kHeaderTopH));
        ImGui::BeginChild("##EcRight", ImVec2(rightW, rightBodyH), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        const ImVec2 r0 = ImGui::GetCursorScreenPos();
        ImDrawList* rdl = ImGui::GetWindowDrawList();
        rdl->AddRectFilled(r0, ImVec2(r0.x + rightW, r0.y + rightBodyH), kEcBgTimeline);

        ImGui::InvisibleButton("##EcCanvas", ImVec2(rightW, rightBodyH),
                               ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight);
        const bool rHovered = ImGui::IsItemHovered();
        const ImGuiIO& io = ImGui::GetIO();
        const ImVec2 mouse = io.MousePos;

        const double ecClipEndSec = std::max(10.0, TicksToSeconds(clip->TimelineEnd()));
        const double ecMaxSecPerPx = std::clamp(
            std::max(1.0, (ecClipEndSec * 1.2) / std::max(80.0, static_cast<double>(rightW - ecPadX))), 1.0, 300.0);

        // Alt+Wheel zoom, Shift/Ctrl/plain Wheel horizontal scroll
        if (rHovered && std::fabs(io.MouseWheel) > 1e-4f) {
            if (io.KeyAlt) {
                const TickTime anchor = EcXToTick(mouse.x, state.ecScrollTick, state.ecSecPerPx, rOriginX);
                state.ecSecPerPx = std::clamp(state.ecSecPerPx * (io.MouseWheel > 0.0f ? 0.80 : 1.25), 0.0005, ecMaxSecPerPx);
                const double offSec = static_cast<double>(std::max(0.0f, mouse.x - rOriginX)) * state.ecSecPerPx;
                state.ecScrollTick = std::max<TickTime>(0, anchor - SecondsToTicks(offSec));
            } else {
                const double mult = (io.KeyShift || io.KeyCtrl) ? 110.0 : 75.0;
                state.ecScrollTick = std::max<TickTime>(
                    0, state.ecScrollTick - SecondsToTicks(static_cast<double>(io.MouseWheel) * mult * state.ecSecPerPx));
            }
        }

        // Middle-click seek+center, middle-drag pan
        if (rHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
            state.ecMidPending = true; state.ecMidDragging = false;
            state.ecMidDownX = state.ecMidLastX = mouse.x;
        }
        if (state.ecMidPending || state.ecMidDragging) {
            if (ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
                if (state.ecMidPending && std::fabs(mouse.x - state.ecMidDownX) >= 4.0f) {
                    state.ecMidPending = false; state.ecMidDragging = true;
                }
                if (state.ecMidDragging) {
                    state.ecScrollTick = std::max<TickTime>(0, state.ecScrollTick - SecondsToTicks(static_cast<double>(mouse.x - state.ecMidLastX) * state.ecSecPerPx));
                    state.ecMidLastX = mouse.x;
                }
            } else {
                if (state.ecMidPending) {
                    const TickTime clicked = SnapToFrame(EcXToTick(state.ecMidDownX, state.ecScrollTick, state.ecSecPerPx, rOriginX), state.project.sequence.fps);
                    state.SeekTo(clicked);
                    state.ecScrollTick = std::max<TickTime>(0, clicked - SecondsToTicks(static_cast<double>(rightW) * 0.5 * state.ecSecPerPx));
                }
                state.ecMidPending = false; state.ecMidDragging = false;
            }
        }

        // Draw synchronized horizontal row hairlines, curves, and keyframe icons
        for (const auto& row : rows) {
            if (row.y1 < r0.y || row.y0 > r0.y + rightBodyH) continue;
            rdl->AddLine(ImVec2(r0.x, row.y1), ImVec2(r0.x + rightW, row.y1), kEcHairline);
            if (!row.param) continue;

            if (row.isValGraph || row.isVelGraph) {
                KeyframedParam& p = *row.param;
                const bool isVel = row.isVelGraph;
                GraphDragRangeFreeze& freeze = isVel ? state.graphState.velocityFreeze : state.graphState.valueFreeze;
                auto [aMin, aMax] = isVel ? p.VelocityBounds() : p.ValueBounds();
                auto [gMin, gMax] = freeze.ResolveRange(aMin, aMax);
                const double spanY = std::max(1e-4, gMax - gMin);
                const float gH = row.y1 - row.y0;

                rdl->AddRectFilled(ImVec2(r0.x, row.y0 + 1.0f), ImVec2(r0.x + rightW - 6.0f, row.y1 - 1.0f), IM_COL32(20, 20, 22, 235));
                const float midY = row.y0 + gH * 0.5f;
                rdl->AddLine(ImVec2(r0.x, midY), ImVec2(r0.x + rightW - 6.0f, midY), IM_COL32(42, 42, 46, 180));

                auto toSc = [&](TickTime tLocal, double v) -> ImVec2 {
                    const float x = EcTickToX(clip->timelineStart + tLocal, state.ecScrollTick, state.ecSecPerPx, rOriginX);
                    const float y = row.y1 - 4.0f - static_cast<float>((v - gMin) / spanY) * (gH - 8.0f);
                    return ImVec2(x, std::clamp(y, row.y0 + 3.0f, row.y1 - 3.0f));
                };

                const int segs = 120;
                ImVec2 prev;
                for (int s = 0; s <= segs; ++s) {
                    const float sx = r0.x + ((rightW - 6.0f) * s) / segs;
                    const TickTime seqT = EcXToTick(sx, state.ecScrollTick, state.ecSecPerPx, rOriginX);
                    const TickTime lt = std::clamp<TickTime>(seqT - clip->timelineStart, 0, clip->duration);
                    const double val = isVel ? p.EvaluateVelocity(lt) : p.Evaluate(lt);
                    const ImVec2 pt(sx, toSc(lt, val).y);
                    if (s > 0) rdl->AddLine(prev, pt, isVel ? IM_COL32(150, 150, 156, 255) : IM_COL32(182, 182, 190, 255), 1.35f);
                    prev = pt;
                }

                const bool shiftHeld = io.KeyShift;
                auto velHandlePos = [&](size_t idx, bool isOut) -> ImVec2 {
                    const auto& k = p.keys[idx];
                    const ImVec2 kp = toSc(k.time, k.outVelocity);
                    const float dir = isOut ? 1.0f : -1.0f;
                    const float inf = static_cast<float>(std::clamp(isOut ? k.outInfluence : k.inInfluence, 0.05, 0.95));
                    float segPx = 36.0f;
                    if (isOut && idx + 1 < p.keys.size()) {
                        segPx = std::max(14.0f, EcTickToX(clip->timelineStart + p.keys[idx + 1].time, state.ecScrollTick, state.ecSecPerPx, rOriginX) - kp.x);
                    } else if (!isOut && idx > 0) {
                        segPx = std::max(14.0f, kp.x - EcTickToX(clip->timelineStart + p.keys[idx - 1].time, state.ecScrollTick, state.ecSecPerPx, rOriginX));
                    }
                    return ImVec2(kp.x + dir * inf * segPx * 0.55f, kp.y);
                };

                for (size_t i = 0; i < p.keys.size(); ++i) {
                    const auto& k = p.keys[i];
                    const ImVec2 kp = toSc(k.time, isVel ? k.outVelocity : k.value);
                    if (kp.x >= r0.x - 10.0f && kp.x <= r0.x + rightW + 10.0f) {
                        if (k.interp == InterpType::Bezier && !isVel && i + 1 < p.keys.size()) {
                            const TickTime dt = static_cast<TickTime>(std::llround(
                                static_cast<double>(p.keys[i + 1].time - k.time) * std::clamp(k.outInfluence, 0.05, 0.9)));
                            const ImVec2 hp = toSc(k.time + dt, k.value + k.outVelocity * TicksToSeconds(dt));
                            rdl->AddLine(kp, hp, IM_COL32(140, 140, 148, 220), 1.0f);
                            rdl->AddCircleFilled(hp, 3.0f, IM_COL32(215, 215, 220, 255));
                        } else if (k.interp == InterpType::Bezier && isVel) {
                            if (i > 0) {
                                const ImVec2 hin = velHandlePos(i, false);
                                rdl->AddLine(kp, hin, IM_COL32(150, 185, 235, 220), 1.2f);
                                rdl->AddCircleFilled(hin, 3.2f, IM_COL32(220, 235, 255, 255));
                            }
                            if (i + 1 < p.keys.size()) {
                                const ImVec2 hout = velHandlePos(i, true);
                                rdl->AddLine(kp, hout, IM_COL32(150, 185, 235, 220), 1.2f);
                                rdl->AddCircleFilled(hout, 3.2f, IM_COL32(220, 235, 255, 255));
                            }
                        }
                        rdl->AddRectFilled(ImVec2(kp.x - 3.0f, kp.y - 3.0f), ImVec2(kp.x + 3.0f, kp.y + 3.0f), IM_COL32(210, 210, 215, 255));
                    }
                }

                if (rHovered && ImGui::IsMouseClicked(1) && mouse.y >= row.y0 && mouse.y <= row.y1 && !p.keys.empty()) {
                    float bestD = 12.0f; int hitI = -1;
                    for (size_t i = 0; i < p.keys.size(); ++i) {
                        const ImVec2 kp = toSc(p.keys[i].time, isVel ? p.keys[i].outVelocity : p.keys[i].value);
                        const float d = std::hypot(mouse.x - kp.x, mouse.y - kp.y);
                        if (d < bestD) { bestD = d; hitI = static_cast<int>(i); }
                    }
                    if (hitI >= 0) {
                        state.ecSelectedKeyClip = clip->id;
                        state.ecSelectedKeyParam = row.id;
                        state.ecSelectedKeyIdx = hitI;
                        ImGui::OpenPopup("##EcKeyCtx");
                    }
                }

                if (rHovered && ImGui::IsMouseClicked(0) && mouse.y >= row.y0 && mouse.y <= row.y1 && !p.keys.empty()) {
                    float bestD = 11.0f; int hitI = -1, hitH = 0;
                    for (size_t i = 0; i < p.keys.size(); ++i) {
                        const auto& k = p.keys[i];
                        if (isVel && k.interp == InterpType::Bezier) {
                            if (i > 0) {
                                const float dh = std::hypot(mouse.x - velHandlePos(i, false).x, mouse.y - velHandlePos(i, false).y);
                                if (dh < 8.5f && dh < bestD) { bestD = dh; hitI = static_cast<int>(i); hitH = 1; }
                            }
                            if (i + 1 < p.keys.size()) {
                                const float dh = std::hypot(mouse.x - velHandlePos(i, true).x, mouse.y - velHandlePos(i, true).y);
                                if (dh < 8.5f && dh < bestD) { bestD = dh; hitI = static_cast<int>(i); hitH = 2; }
                            }
                        }
                        const ImVec2 kp = toSc(k.time, isVel ? k.outVelocity : k.value);
                        const float d = std::hypot(mouse.x - kp.x, mouse.y - kp.y);
                        if (d < bestD) { bestD = d; hitI = static_cast<int>(i); hitH = 0; }
                    }
                    if (hitI >= 0) {
                        state.history.PushSnapshot(state.project);
                        state.graphState.clipId = clip->id;
                        state.graphState.paramName = row.id;
                        state.graphState.showVelocity = isVel;
                        state.graphState.draggingKeyIdx = hitI;
                        state.graphState.draggingHandle = hitH;
                        freeze.BeginDrag(gMin, gMax);
                    }
                }
                if (state.graphState.paramName == row.id && state.graphState.showVelocity == isVel &&
                    state.graphState.draggingKeyIdx >= 0 && state.graphState.draggingKeyIdx < static_cast<int>(p.keys.size())) {
                    if (ImGui::IsMouseDown(0)) {
                        const int ki = state.graphState.draggingKeyIdx;
                        Keyframe& k = p.keys[ki];
                        const TickTime newT = EcXToTick(mouse.x, state.ecScrollTick, state.ecSecPerPx, rOriginX) - clip->timelineStart;
                        const double fracY = std::clamp(static_cast<double>(row.y1 - 4.0f - mouse.y) / std::max(1.0f, gH - 8.0f), 0.0, 1.0);
                        const double mappedY = gMin + fracY * spanY;
                        if (isVel) {
                            if (state.graphState.draggingHandle == 1 && ki > 0) {
                                const float kx = EcTickToX(clip->timelineStart + k.time, state.ecScrollTick, state.ecSecPerPx, rOriginX);
                                const float segPx = std::max(14.0f, kx - EcTickToX(clip->timelineStart + p.keys[ki - 1].time, state.ecScrollTick, state.ecSecPerPx, rOriginX));
                                k.inInfluence = std::clamp(static_cast<double>((kx - mouse.x) / (segPx * 0.55f)), 0.05, 0.95);
                            } else if (state.graphState.draggingHandle == 2 && ki + 1 < static_cast<int>(p.keys.size())) {
                                const float kx = EcTickToX(clip->timelineStart + k.time, state.ecScrollTick, state.ecSecPerPx, rOriginX);
                                const float segPx = std::max(14.0f, EcTickToX(clip->timelineStart + p.keys[ki + 1].time, state.ecScrollTick, state.ecSecPerPx, rOriginX) - kx);
                                k.outInfluence = std::clamp(static_cast<double>((mouse.x - kx) / (segPx * 0.55f)), 0.05, 0.95);
                            } else if (!shiftHeld) {
                                k.outVelocity = std::clamp(mappedY, -10000.0, 10000.0);
                                k.inVelocity = k.outVelocity;
                            }
                        } else {
                            k.time = std::clamp<TickTime>(newT, 0, clip->duration);
                            if (!shiftHeld) k.value = mappedY;
                            p.Sort();
                        }
                        state.MarkAudioDirty();
                    } else {
                        state.graphState.draggingKeyIdx = -1;
                        state.graphState.draggingHandle = 0;
                        freeze.EndDrag();
                    }
                }
                continue;
            }

            // Keyframe icons on parameter rows
            if (row.param->keys.empty()) continue;
            const float cy = (row.y0 + row.y1) * 0.5f;
            for (size_t i = 0; i < row.param->keys.size(); ++i) {
                const auto& k = row.param->keys[i];
                const float kx = EcTickToX(clip->timelineStart + k.time, state.ecScrollTick, state.ecSecPerPx, rOriginX);
                if (kx < r0.x - 8.0f || kx > r0.x + rightW + 8.0f) continue;
                const bool isSel = (state.ecSelectedKeyClip == clip->id && state.ecSelectedKeyParam == row.id && state.ecSelectedKeyIdx == static_cast<int>(i));
                const ImU32 kCol = isSel ? kEcBlue : IM_COL32(208, 208, 212, 255);
                const UiIcon kIc = KeyframeIconForKey(k);
                if (!DrawUiIcon(rdl, state.assets, kIc, ImVec2(kx, cy), 12.0f, kCol)) {
                    if (k.interp == InterpType::Bezier) icons::DrawBezierHourglass(rdl, ImVec2(kx, cy), 4.6f, kCol, isSel);
                    else icons::DrawDiamond(rdl, ImVec2(kx, cy), 4.5f, kCol, isSel);
                }

                if (rHovered && ImGui::IsMouseClicked(0) && std::hypot(mouse.x - kx, mouse.y - cy) <= 7.0f) {
                    state.history.PushSnapshot(state.project);
                    state.ecSelectedKeyClip = clip->id;
                    state.ecSelectedKeyParam = row.id;
                    state.ecSelectedKeyIdx = static_cast<int>(i);
                    state.ecDragParam = row.id;
                    state.ecDragKeyIdx = static_cast<int>(i);
                }
                if (rHovered && ImGui::IsMouseClicked(1) && std::hypot(mouse.x - kx, mouse.y - cy) <= 7.0f) {
                    state.ecSelectedKeyClip = clip->id;
                    state.ecSelectedKeyParam = row.id;
                    state.ecSelectedKeyIdx = static_cast<int>(i);
                    ImGui::OpenPopup("##EcKeyCtx");
                }
            }
            if (!state.ecDragParam.empty() && state.ecDragParam == row.id && state.ecDragKeyIdx >= 0 &&
                state.ecDragKeyIdx < static_cast<int>(row.param->keys.size())) {
                if (ImGui::IsMouseDown(0)) {
                    const TickTime newSeqT = SnapToFrame(EcXToTick(mouse.x, state.ecScrollTick, state.ecSecPerPx, rOriginX), state.project.sequence.fps);
                    row.param->keys[state.ecDragKeyIdx].time = std::clamp<TickTime>(newSeqT - clip->timelineStart, 0, clip->duration);
                    row.param->Sort();
                    state.MarkAudioDirty();
                } else {
                    state.ecDragParam.clear();
                    state.ecDragKeyIdx = -1;
                }
            }
        }

        // Keyframe context menu with Temporal Interpolation submenu
        if (ImGui::BeginPopup("##EcKeyCtx")) {
            KeyframedParam* p = nullptr;
            for (auto& row : rows) {
                if (!row.isValGraph && !row.isVelGraph && row.id == state.ecSelectedKeyParam) { p = row.param; break; }
            }
            if (p && state.ecSelectedKeyIdx >= 0 && state.ecSelectedKeyIdx < static_cast<int>(p->keys.size())) {
                auto applyPreset = [&](TemporalPreset preset) {
                    state.history.PushSnapshot(state.project);
                    p->ApplyTemporalPreset(state.ecSelectedKeyIdx, preset);
                    state.MarkAudioDirty();
                };
                if (ImGui::BeginMenu("Temporal Interpolation")) {
                    if (ImGui::MenuItem("Linear")) applyPreset(TemporalPreset::Linear);
                    if (ImGui::MenuItem("Bezier")) applyPreset(TemporalPreset::Bezier);
                    if (ImGui::MenuItem("Auto Bezier")) applyPreset(TemporalPreset::AutoBezier);
                    if (ImGui::MenuItem("Continuous Bezier")) applyPreset(TemporalPreset::ContinuousBezier);
                    if (ImGui::MenuItem("Hold")) applyPreset(TemporalPreset::Hold);
                    ImGui::Separator();
                    if (ImGui::MenuItem("Ease In")) applyPreset(TemporalPreset::EaseIn);
                    if (ImGui::MenuItem("Ease Out")) applyPreset(TemporalPreset::EaseOut);
                    ImGui::EndMenu();
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Delete Keyframe")) {
                    state.history.PushSnapshot(state.project);
                    p->keys.erase(p->keys.begin() + state.ecSelectedKeyIdx);
                    if (p->keys.empty()) p->animated = false;
                    state.ecSelectedKeyIdx = -1;
                    state.MarkAudioDirty();
                }
            }
            ImGui::EndPopup();
        }

        // Live EC mini-timeline ruler playhead scrub (latched + edge auto-scroll)
        const float ecRightLimitX = rh0.x + rightW - 6.0f;
        if (ImGui::IsMouseClicked(0) && state.ecDragParam.empty() && state.graphState.draggingKeyIdx < 0 &&
            mouse.x >= rh0.x && mouse.x <= ecRightLimitX && mouse.y >= rh0.y && mouse.y < rh0.y + kHeaderTopH) {
            if (state.playing) { state.playing = false; state.audioEngine.Pause(); }
            state.ecScrubbingPlayhead = true;
            state.SeekTo(SnapToFrame(EcXToTick(mouse.x, state.ecScrollTick, state.ecSecPerPx, rOriginX), state.project.sequence.fps));
        }
        if (state.ecScrubbingPlayhead) {
            if (ImGui::IsMouseDown(0)) {
                const float margin = 20.0f;
                const float safeDt = std::clamp(io.DeltaTime, 0.0f, 0.05f);
                if (mouse.x < rh0.x + margin) {
                    const float over = (rh0.x + margin) - mouse.x;
                    const double pxPerSec = std::clamp(120.0 + over * 10.0, 120.0, 2200.0);
                    state.ecScrollTick = std::max<TickTime>(0, state.ecScrollTick - SecondsToTicks(pxPerSec * safeDt * state.ecSecPerPx));
                } else if (mouse.x > ecRightLimitX - margin) {
                    const float over = mouse.x - (ecRightLimitX - margin);
                    const double pxPerSec = std::clamp(120.0 + over * 10.0, 120.0, 2200.0);
                    state.ecScrollTick += SecondsToTicks(pxPerSec * safeDt * state.ecSecPerPx);
                }
                const float clampedX = std::clamp(mouse.x, rOriginX, ecRightLimitX);
                state.SeekTo(SnapToFrame(EcXToTick(clampedX, state.ecScrollTick, state.ecSecPerPx, rOriginX), state.project.sequence.fps));
            } else {
                state.ecScrubbingPlayhead = false;
            }
        }

        // Thin vertical right scrollbar indicator matching screenshot
        rdl->AddRectFilled(ImVec2(r0.x + rightW - 5.0f, r0.y + 2.0f), ImVec2(r0.x + rightW - 1.0f, r0.y + rightBodyH - 2.0f), IM_COL32(72, 72, 76, 220), 2.0f);

        // Blue vertical playhead line + shield cap clipped cleanly inside right pane (never detaches!)
        const float phX = EcTickToX(state.playhead, state.ecScrollTick, state.ecSecPerPx, rOriginX);
        if (phX >= rh0.x - 5.0f && phX <= ecRightLimitX + 5.0f) {
            topDl->PushClipRect(rh0, ImVec2(ecRightLimitX, rh0.y + kHeaderTopH), true);
            ImVec2 ecCap[5] = {
                { phX - 4.5f, rh0.y + kRulerH - 12.0f }, { phX + 4.5f, rh0.y + kRulerH - 12.0f },
                { phX + 4.5f, rh0.y + kRulerH - 5.0f },  { phX, rh0.y + kRulerH - 1.0f },
                { phX - 4.5f, rh0.y + kRulerH - 5.0f },
            };
            topDl->AddConvexPolyFilled(ecCap, 5, kEcBlue);
            topDl->AddLine(ImVec2(phX, rh0.y + kRulerH), ImVec2(phX, rh0.y + kHeaderTopH), kEcBlue, 1.4f);
            topDl->PopClipRect();
            rdl->AddLine(ImVec2(phX, r0.y), ImVec2(phX, r0.y + rightBodyH), kEcBlue, 1.3f);
        }

        ImGui::EndChild();

        // Zoom/scroll rail strictly under RIGHT pane (matches reference screenshot!)
        icons::DrawZoomScrollRail(
            "ecRail", topDl, ImVec2(rh0.x, h0.y + kHeaderTopH + rightBodyH), rightW, kScrollRailH,
            std::max<TickTime>(kTicksPerSecond * 8, clip->TimelineEnd() + kTicksPerSecond * 2),
            state.ecScrollTick, state.ecSecPerPx, rightW - ecPadX, ecMaxSecPerPx,
            state.ecRailDragMode, state.ecRailDragStartX, state.ecRailOrigScroll, state.ecRailOrigSecPerPx,
            state.ecRailOrigTotalSec);
    }

    drawFooter();


    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace kinetik::ui

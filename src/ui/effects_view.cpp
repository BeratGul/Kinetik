#include "ui/effects_view.h"
#include "ui/icons.h"
#include "ui/theme.h"

#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

namespace kinetik::ui {

namespace {

enum FxCat : int {
    CatAll = 0,
    CatPresets,
    CatColorPresets,
    CatVideoEffects,
    CatVideoTransitions,
    CatAudioEffects,
    CatAudioTransitions,
    CatCount
};

const char* kCatNames[CatCount] = {
    "All Effects",
    "Presets",
    "Color Presets",
    "Video Effects",
    "Video Transitions",
    "Audio Effects",
    "Audio Transitions",
};

struct EffectCardDef {
    const char* name;
    int fxId;       // >= 0 applies effect, -1 transition preview
    int cat;
    int thumbKind;  // 0=color, 1=blur, 2=crop, 3=ramp, 4=lowpass, 5=highpass, 6=dissolve, 7=dip, 8=xfade, 9=warm, 10=teal
    bool isAudio;
};

const EffectCardDef kEffects[] = {
    { "Basic Color",            0, CatVideoEffects,     0,  false },
    { "Gaussian Blur",          1, CatVideoEffects,     1,  false },
    { "Crop",                   2, CatVideoEffects,     2,  false },
    { "Time Remapping",         3, CatVideoEffects,     3,  false },
    { "Cross Dissolve",        -1, CatVideoTransitions, 6,  false },
    { "Dip to Black",          -1, CatVideoTransitions, 7,  false },
    { "Lowpass",                4, CatAudioEffects,     4,  true  },
    { "Highpass",               5, CatAudioEffects,     5,  true  },
    { "Audio Time Remapping",   6, CatAudioEffects,     3,  true  },
    { "Constant Power",        -1, CatAudioTransitions, 8,  true  },
    { "Smooth Ease Zoom 150%",  3, CatPresets,          3,  false },
    { "Cinema Warm",            0, CatColorPresets,     9,  false },
    { "Teal & Orange",          0, CatColorPresets,     10, false },
};

bool MatchFx(const char* name, const char* q) {
    if (!q || q[0] == '\0') return true;
    std::string a = name, b = q;
    std::transform(a.begin(), a.end(), a.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(b.begin(), b.end(), b.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return a.find(b) != std::string::npos;
}

void ApplyEffectToSelected(AppState& state, int fxId, const char* name) {
    Clip* c = (state.primarySelectedClipId != 0) ? state.project.sequence.FindClipById(state.primarySelectedClipId) : nullptr;
    if (!c) { state.SetToast("Select a clip first"); return; }
    state.history.PushSnapshot(state.project);
    switch (fxId) {
    case 0:
        c->colorGrade.enabled = true;
        if (std::string(name) == "Cinema Warm") { c->colorGrade.temperature.defaultValue = 28.0; c->colorGrade.contrast.defaultValue = 16.0; }
        else if (std::string(name) == "Teal & Orange") { c->colorGrade.temperature.defaultValue = -18.0; c->colorGrade.saturation.defaultValue = 128.0; }
        state.ecColorOpen = true;
        state.SetToast(std::string("Applied ") + name);
        break;
    case 1:
        c->blur.enabled = true;
        if (c->blur.radius.defaultValue < 1.0) c->blur.radius.defaultValue = 8.0;
        state.ecBlurOpen = true;
        state.SetToast("Applied Gaussian Blur");
        break;
    case 2:
        c->crop.enabled = true;
        state.ecCropOpen = true;
        state.SetToast("Applied Crop");
        break;
    case 3:
        c->transform.timeRemapEnabled = true;
        state.ecVideoTrOpen = true;
        state.SetToast("Enabled Video Time Remapping");
        break;
    case 4:
        c->audio.lowpassEnabled = true;
        state.ecLowpassOpen = true;
        state.SetToast("Applied Lowpass");
        state.MarkAudioDirty();
        break;
    case 5:
        c->audio.highpassEnabled = true;
        state.ecHighpassOpen = true;
        state.SetToast("Applied Highpass");
        state.MarkAudioDirty();
        break;
    case 6:
        c->audio.timeRemapEnabled = true;
        state.ecAudioTrOpen = true;
        state.SetToast("Enabled Audio Time Remapping");
        state.MarkAudioDirty();
        break;
    default:
        state.SetToast(std::string(name) + " preview selected");
        break;
    }
}

void DrawFxThumbnail(ImDrawList* dl, ImVec2 t0, ImVec2 t1, int kind) {
    const float w = t1.x - t0.x;
    const float h = t1.y - t0.y;
    const ImVec2 c((t0.x + t1.x) * 0.5f, (t0.y + t1.y) * 0.5f);
    dl->AddRectFilled(t0, t1, IM_COL32(20, 20, 24, 255), 2.0f);

    switch (kind) {
    case 0: // Color wheel gradient
        dl->AddRectFilledMultiColor(t0, t1,
            IM_COL32(42, 74, 118, 255), IM_COL32(158, 92, 46, 255),
            IM_COL32(118, 62, 48, 255), IM_COL32(28, 94, 108, 255));
        dl->AddCircle(c, std::min(w, h) * 0.30f, IM_COL32(240, 240, 245, 190), 20, 1.3f);
        break;
    case 1: // Gaussian blur radial rings
        for (int r = 0; r < 4; ++r) {
            dl->AddCircleFilled(c, (4 - r) * std::min(w, h) * 0.10f, IM_COL32(130, 185, 245, 38 + r * 26), 20);
        }
        break;
    case 2: // Dashed crop box
        dl->AddRectFilled(ImVec2(t0.x + 8.0f, t0.y + 6.0f), ImVec2(t1.x - 8.0f, t1.y - 6.0f), IM_COL32(58, 96, 134, 120));
        dl->AddRect(ImVec2(t0.x + 8.0f, t0.y + 6.0f), ImVec2(t1.x - 8.0f, t1.y - 6.0f), IM_COL32(235, 235, 240, 220), 0.0f, 0, 1.2f);
        dl->AddRect(ImVec2(t0.x + 15.0f, t0.y + 11.0f), ImVec2(t1.x - 15.0f, t1.y - 11.0f), kColAccentBright, 0.0f, 0, 1.4f);
        break;
    case 3: { // Bezier speed ramp curve
        ImVec2 pts[16];
        for (int i = 0; i < 16; ++i) {
            const float u = i / 15.0f;
            const float ease = u * u * (3.0f - 2.0f * u);
            pts[i] = ImVec2(t0.x + 6.0f + u * (w - 12.0f), t1.y - 7.0f - ease * (h - 14.0f));
        }
        dl->AddPolyline(pts, 16, kColRubberAmber, 0, 1.8f);
        dl->AddCircleFilled(pts[0], 2.5f, IM_COL32_WHITE);
        dl->AddCircleFilled(pts[15], 2.5f, IM_COL32_WHITE);
        break;
    }
    case 4: { // Lowpass curve
        ImVec2 pA(t0.x + 6.0f, t0.y + h * 0.35f);
        ImVec2 pB(t0.x + w * 0.52f, t0.y + h * 0.35f);
        ImVec2 pC(t1.x - 6.0f, t1.y - 6.0f);
        dl->AddLine(pA, pB, kColWaveGreen, 1.8f);
        dl->AddBezierQuadratic(pB, ImVec2(t0.x + w * 0.72f, t0.y + h * 0.35f), pC, kColWaveGreen, 1.8f, 12);
        break;
    }
    case 5: { // Highpass curve
        ImVec2 pA(t0.x + 6.0f, t1.y - 6.0f);
        ImVec2 pB(t0.x + w * 0.48f, t0.y + h * 0.35f);
        ImVec2 pC(t1.x - 6.0f, t0.y + h * 0.35f);
        dl->AddBezierQuadratic(pA, ImVec2(t0.x + w * 0.28f, t0.y + h * 0.35f), pB, kColWaveGreen, 1.8f, 12);
        dl->AddLine(pB, pC, kColWaveGreen, 1.8f);
        break;
    }
    case 6: // Cross dissolve
        dl->AddRectFilled(t0, ImVec2(c.x + 8.0f, t1.y), IM_COL32(36, 92, 148, 175));
        dl->AddRectFilled(ImVec2(c.x - 8.0f, t0.y), t1, IM_COL32(98, 126, 62, 155));
        dl->AddLine(ImVec2(t0.x + 6.0f, t1.y - 6.0f), ImVec2(t1.x - 6.0f, t0.y + 6.0f), IM_COL32(255, 255, 255, 190), 1.2f);
        break;
    case 7: // Dip to black
        dl->AddRectFilledMultiColor(t0, ImVec2(c.x, t1.y),
            IM_COL32(42, 92, 142, 255), IM_COL32(8, 8, 10, 255),
            IM_COL32(8, 8, 10, 255), IM_COL32(42, 92, 142, 255));
        dl->AddRectFilledMultiColor(ImVec2(c.x, t0.y), t1,
            IM_COL32(8, 8, 10, 255), IM_COL32(42, 92, 142, 255),
            IM_COL32(42, 92, 142, 255), IM_COL32(8, 8, 10, 255));
        break;
    case 8: // Constant Power audio crossfade
        dl->AddBezierQuadratic(ImVec2(t0.x + 6.0f, t0.y + 8.0f), ImVec2(c.x + 8.0f, t0.y + 8.0f), ImVec2(t1.x - 6.0f, t1.y - 6.0f), kColWaveGreen, 1.6f, 12);
        dl->AddBezierQuadratic(ImVec2(t0.x + 6.0f, t1.y - 6.0f), ImVec2(c.x - 8.0f, t0.y + 8.0f), ImVec2(t1.x - 6.0f, t0.y + 8.0f), kColWaveBlue, 1.6f, 12);
        break;
    case 9: // Cinema Warm preset
        dl->AddRectFilledMultiColor(t0, t1,
            IM_COL32(182, 118, 52, 255), IM_COL32(128, 68, 34, 255),
            IM_COL32(58, 32, 24, 255), IM_COL32(98, 56, 30, 255));
        break;
    default: // Teal & Orange preset
        dl->AddRectFilledMultiColor(t0, t1,
            IM_COL32(28, 112, 128, 255), IM_COL32(194, 104, 42, 255),
            IM_COL32(142, 68, 28, 255), IM_COL32(18, 76, 92, 255));
        break;
    }
}

} // namespace

void DrawEffectsView(AppState& state) {
    static int s_selectedCat = CatAll;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 6.0f));
    static bool s_fxVisible = false;
    const std::string fxTitle = std::string("  Effects") + (s_fxVisible ? "      " : "  ") + "###Effects";
    s_fxVisible = ImGui::Begin(fxTitle.c_str(), nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    if (!s_fxVisible) {
        ImGui::End();
        ImGui::PopStyleVar();
        return;
    }

    // Search bar with vector magnifying glass + bordered input
    const ImVec2 sp = ImGui::GetCursorScreenPos();
    const float sw = ImGui::GetContentRegionAvail().x;
    ImDrawList* topDl = ImGui::GetWindowDrawList();
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(22.0f, 3.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.078f, 0.078f, 0.078f, 1.0f));
    ImGui::SetNextItemWidth(std::max(100.0f, sw - 38.0f));
    ImGui::InputTextWithHint("##fxSearch", "Search effects...", state.effectsSearch, sizeof(state.effectsSearch));
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    if (!DrawUiIcon(topDl, state.assets, UiIcon::Search, ImVec2(sp.x + 11.0f, sp.y + 10.5f), 12.0f, kColTextDim)) {
        icons::DrawSearchIcon(topDl, ImVec2(sp.x + 10.0f, sp.y + 10.5f), 5.6f, kColTextDim);
    }
    ImGui::SameLine(0.0f, 6.0f);
    ImGui::TextDisabled("32b");
    ImGui::Spacing();

    const ImVec2 bodyAvail = ImGui::GetContentRegionAvail();
    const float leftW = std::max(106.0f, bodyAvail.x * 0.36f);
    const float rightW = std::max(80.0f, bodyAvail.x - leftW - 5.0f);

    // ---------- LEFT PANE: Category Tree ----------
    ImGui::BeginChild("##FxCats", ImVec2(leftW, bodyAvail.y), false);
    ImDrawList* cdl = ImGui::GetWindowDrawList();
    for (int i = 0; i < CatCount; ++i) {
        const bool sel = (s_selectedCat == i);
        const ImVec2 r0 = ImGui::GetCursorScreenPos();
        if (!DrawUiIcon(cdl, state.assets, UiIcon::Folder, ImVec2(r0.x + 8.0f, r0.y + 9.0f), 12.5f, sel ? kColAccentBright : kColTextDim)) {
            icons::DrawBinFolder(cdl, ImVec2(r0.x + 8.0f, r0.y + 9.0f), 4.8f, sel ? kColAccentBright : kColTextDim);
        }
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 18.0f);
        if (ImGui::Selectable(kCatNames[i], sel)) s_selectedCat = i;
    }
    ImGui::EndChild();

    ImGui::SameLine(0.0f, 2.0f);
    const ImVec2 divP = ImGui::GetCursorScreenPos();
    topDl->AddLine(divP, ImVec2(divP.x, divP.y + bodyAvail.y), kColBorder);
    ImGui::SameLine(0.0f, 3.0f);

    // ---------- RIGHT PANE: Visual Thumbnail Preview Grid ----------
    ImGui::BeginChild("##FxGrid", ImVec2(rightW, bodyAvail.y), false);
    ImDrawList* gdl = ImGui::GetWindowDrawList();
    const float gap = 6.0f;
    const int cols = (rightW >= 210.0f) ? 2 : 1;
    const float cardW = std::max(72.0f, (rightW - gap * (cols + 1)) / static_cast<float>(cols));
    const float thumbH = 44.0f;
    const float cardH = thumbH + 22.0f;
    int col = 0;

    for (size_t i = 0; i < sizeof(kEffects) / sizeof(kEffects[0]); ++i) {
        const auto& fx = kEffects[i];
        if (s_selectedCat != CatAll && fx.cat != s_selectedCat) continue;
        if (!MatchFx(fx.name, state.effectsSearch)) continue;

        ImGui::PushID(static_cast<int>(i));
        if (col > 0) ImGui::SameLine(0.0f, gap);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + cardW, p0.y + cardH);
        const bool clk = ImGui::InvisibleButton("##fxcard", ImVec2(cardW, cardH));
        const bool hov = ImGui::IsItemHovered();

        gdl->AddRectFilled(p0, p1, IM_COL32(37, 37, 39, 255), 3.0f);
        DrawFxThumbnail(gdl, ImVec2(p0.x + 2.0f, p0.y + 2.0f), ImVec2(p1.x - 2.0f, p0.y + thumbH), fx.thumbKind);
        gdl->AddRectFilled(ImVec2(p0.x + 4.0f, p0.y + 4.0f), ImVec2(p0.x + 19.0f, p0.y + 16.0f),
                           fx.isAudio ? kColAudioClipSel : kColVideoClipSel, 2.0f);
        gdl->AddText(ImVec2(p0.x + 6.0f, p0.y + 2.5f), IM_COL32(255, 255, 255, 255), "fx");
        gdl->AddRect(p0, p1, hov ? kColAccentBright : kColBorder, 3.0f, 0, hov ? 1.4f : 1.0f);

        gdl->PushClipRect(ImVec2(p0.x + 4.0f, p0.y + thumbH + 2.0f), ImVec2(p1.x - 4.0f, p1.y), true);
        gdl->AddText(ImVec2(p0.x + 5.0f, p0.y + thumbH + 3.0f), hov ? kColTextBright : kColText, fx.name);
        gdl->PopClipRect();

        if (hov) ImGui::SetTooltip("%s (double-click to apply)", fx.name);
        if (clk && ImGui::IsMouseDoubleClicked(0)) {
            ApplyEffectToSelected(state, fx.fxId, fx.name);
        }
        ImGui::PopID();
        col = (col + 1) % cols;
    }
    ImGui::EndChild();

    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        icons::DrawFocusBorder(topDl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y));
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace kinetik::ui

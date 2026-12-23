#include "ui/meters_view.h"
#include "ui/theme.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cstdio>

namespace kinetik::ui {

namespace {

float DbToNorm(float db) {
    return std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
}

void DrawChannelBar(ImDrawList* dl, float x0, float x1, float yTop, float yBot, float peakDb, float rmsDb, float holdDb) {
    const float h = std::max(1.0f, yBot - yTop);
    dl->AddRectFilled(ImVec2(x0, yTop), ImVec2(x1, yBot), IM_COL32(0, 0, 0, 255));
    dl->AddRect(ImVec2(x0, yTop), ImVec2(x1, yBot), kColBorder);

    // Top clip/peak LED (warning red)
    const bool clipped = (peakDb >= -0.2f);
    dl->AddRectFilled(ImVec2(x0, yTop - 6.0f), ImVec2(x1, yTop - 1.5f),
                      clipped ? kColMeterRed : IM_COL32(28, 28, 30, 255));

    // Continuous vertical meter gradient bar (#04A301 -> #FFD800 -> #FF1C1C)
    const float fillFrac = std::clamp(std::max(DbToNorm(rmsDb), DbToNorm(peakDb) * 0.94f), 0.0f, 1.0f);
    if (fillFrac > 0.005f) {
        const float fillY = yBot - fillFrac * h;
        const float yGreenTop = yBot - 0.75f * h;
        const float yYellowTop = yBot - 0.90f * h;

        // Zone 1: 0%..75% solid green
        if (fillY < yBot) {
            const float zTop = std::max(fillY, yGreenTop);
            dl->AddRectFilled(ImVec2(x0 + 1.0f, zTop), ImVec2(x1 - 1.0f, yBot - 1.0f), kColMeterGreen);
        }
        // Zone 2: 75%..90% green -> yellow gradient
        if (fillY < yGreenTop) {
            const float zTop = std::max(fillY, yYellowTop);
            const float t = std::clamp((yGreenTop - zTop) / std::max(1.0f, yGreenTop - yYellowTop), 0.0f, 1.0f);
            const ImU32 topCol = IM_COL32(
                static_cast<int>(4 + (255 - 4) * t),
                static_cast<int>(163 + (216 - 163) * t),
                static_cast<int>(1 + (0 - 1) * t), 255);
            dl->AddRectFilledMultiColor(ImVec2(x0 + 1.0f, zTop), ImVec2(x1 - 1.0f, yGreenTop),
                                        topCol, topCol, kColMeterGreen, kColMeterGreen);
        }
        // Zone 3: 90%..100% yellow -> red gradient
        if (fillY < yYellowTop) {
            const float zTop = std::max(fillY, yTop + 1.0f);
            const float t = std::clamp((yYellowTop - zTop) / std::max(1.0f, yYellowTop - yTop), 0.0f, 1.0f);
            const ImU32 topCol = IM_COL32(
                255,
                static_cast<int>(216 + (28 - 216) * t),
                static_cast<int>(0 + 28 * t), 255);
            dl->AddRectFilledMultiColor(ImVec2(x0 + 1.0f, zTop), ImVec2(x1 - 1.0f, yYellowTop),
                                        topCol, topCol, kColMeterYellow, kColMeterYellow);
        }
    }

    const float holdFrac = DbToNorm(holdDb);
    if (holdFrac > 0.02f) {
        const float hy = yBot - holdFrac * h;
        const ImU32 hCol = (holdDb >= -3.0f) ? kColMeterRed
                                             : (holdDb >= -12.0f ? kColMeterYellow : IM_COL32(118, 224, 130, 255));
        dl->AddRectFilled(ImVec2(x0 + 1.0f, hy - 1.0f), ImVec2(x1 - 1.0f, hy + 1.0f), hCol);
    }
}

} // namespace

void DrawMetersView(AppState& state, double dtSec) {
    ImGuiWindowClass wc;
    wc.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoTabBar;
    ImGui::SetNextWindowClass(&wc);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 6.0f));
    ImGui::Begin("Audio Meters", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);

    const MeterLevels ml = state.audioEngine.GetMeterLevels();
    if (ml.peakLDb >= state.peakHoldL) { state.peakHoldL = ml.peakLDb; state.peakHoldTimerL = 1.2; }
    else { state.peakHoldTimerL -= dtSec; if (state.peakHoldTimerL <= 0.0) state.peakHoldL = std::max(-96.0f, state.peakHoldL - static_cast<float>(dtSec * 28.0)); }
    if (ml.peakRDb >= state.peakHoldR) { state.peakHoldR = ml.peakRDb; state.peakHoldTimerR = 1.2; }
    else { state.peakHoldTimerR -= dtSec; if (state.peakHoldTimerR <= 0.0) state.peakHoldR = std::max(-96.0f, state.peakHoldR - static_cast<float>(dtSec * 28.0)); }

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float w = std::max(44.0f, avail.x);
    const float h = std::max(80.0f, avail.y);
    const float yTop = p0.y + 10.0f;
    const float yBot = p0.y + h - 18.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const float barW = std::clamp((w - 26.0f) * 0.5f, 10.0f, 18.0f);
    const float xL = p0.x + 2.0f;
    const float xR = xL + barW + 2.0f;

    DrawChannelBar(dl, xL, xL + barW, yTop, yBot, ml.peakLDb, ml.rmsLDb, state.peakHoldL);
    DrawChannelBar(dl, xR, xR + barW, yTop, yBot, ml.peakRDb, ml.rmsRDb, state.peakHoldR);

    const float scaleX = xR + barW + 5.0f;
    for (int db = 0; db >= -57; db -= 3) {
        const float y = yBot - DbToNorm(static_cast<float>(db)) * (yBot - yTop);
        dl->AddLine(ImVec2(xR + barW + 1.0f, y), ImVec2(xR + barW + 4.0f, y), IM_COL32(110, 110, 114, 255));
        if (db % 6 == 0 || (yBot - yTop) > 250.0f) {
            char lbl[12];
            std::snprintf(lbl, sizeof(lbl), "%d", db);
            dl->AddText(ImVec2(scaleX, y - 6.0f), IM_COL32(176, 176, 176, 255), lbl);
        }
    }
    dl->AddText(ImVec2(scaleX, yBot - 6.0f), IM_COL32(176, 176, 176, 255), "oo");
    dl->AddText(ImVec2(xL + 1.0f, yBot + 3.0f), kColTextDim, "L");
    dl->AddText(ImVec2(xR + 1.0f, yBot + 3.0f), kColTextDim, "R");
    dl->AddText(ImVec2(scaleX, yBot + 3.0f), kColTextMuted, "dB");

    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace kinetik::ui

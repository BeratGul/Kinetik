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

    // Clip LED above the bar
    const bool clipped = (peakDb >= -0.2f);
    dl->AddRectFilled(ImVec2(x0, yTop - Px(9.0f)), ImVec2(x1, yTop - 1.0f), clipped ? kColMeterRed : IM_COL32(0, 0, 0, 255));

    // Continuous vertical meter gradient bar (#04A301 -> #FFD800 -> #FF1C1C)
    const float fillFrac = std::clamp(std::max(DbToNorm(rmsDb), DbToNorm(peakDb) * 0.94f), 0.0f, 1.0f);
    if (fillFrac > 0.005f) {
        const float fillY = yBot - fillFrac * h;
        const float yGreenTop = yBot - 0.75f * h;
        const float yYellowTop = yBot - 0.90f * h;

        if (fillY < yBot) {
            const float zTop = std::max(fillY, yGreenTop);
            dl->AddRectFilled(ImVec2(x0 + 1.0f, zTop), ImVec2(x1 - 1.0f, yBot - 1.0f), kColMeterGreen);
        }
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

    // Crisp yellow floor line at bottom of channel
    dl->AddRectFilled(ImVec2(x0, yBot - 1.0f), ImVec2(x1, yBot), IM_COL32(178, 176, 78, 255));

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
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("Audio Meters", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);

    const MeterLevels ml = state.audioEngine.GetMeterLevels();
    if (ml.peakLDb >= state.peakHoldL) { state.peakHoldL = ml.peakLDb; state.peakHoldTimerL = 1.2; }
    else { state.peakHoldTimerL -= dtSec; if (state.peakHoldTimerL <= 0.0) state.peakHoldL = std::max(-96.0f, state.peakHoldL - static_cast<float>(dtSec * 28.0)); }
    if (ml.peakRDb >= state.peakHoldR) { state.peakHoldR = ml.peakRDb; state.peakHoldTimerR = 1.2; }
    else { state.peakHoldTimerR -= dtSec; if (state.peakHoldTimerR <= 0.0) state.peakHoldR = std::max(-96.0f, state.peakHoldR - static_cast<float>(dtSec * 28.0)); }

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float yTop = p0.y + Px(37.0f);
    const float yBot = p0.y + std::max(Px(120.0f), avail.y) - Px(35.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Two channels fill the panel up to the dB scale on the right.
    const float barW = std::floor(std::max(Px(20.0f), avail.x - Px(13.0f) - Px(36.0f)) * 0.5f);
    const float xL = p0.x + Px(13.0f);
    const float xR = xL + barW;
    DrawChannelBar(dl, xL, xL + barW - 1.0f, yTop, yBot, ml.peakLDb, ml.rmsLDb, state.peakHoldL);
    DrawChannelBar(dl, xR, xR + barW, yTop, yBot, ml.peakRDb, ml.rmsRDb, state.peakHoldR);

    dl->AddRectFilled(ImVec2(xR - 1.0f, yTop), ImVec2(xR, yBot - 1.0f), IM_COL32(0, 0, 0, 255)); // the channels only split above 0 dB

    const float tickX = xR + barW + 1.0f;
    for (int db = 0; db >= -60; --db) {
        const float y = std::round(yBot - DbToNorm(static_cast<float>(db)) * (yBot - yTop));
        const bool major = (db % 3 == 0);
        dl->AddRectFilled(ImVec2(tickX, y), ImVec2(tickX + (major ? Px(4.0f) : Px(2.0f)), y + 1.0f), major ? IM_COL32(150, 150, 150, 255) : IM_COL32(96, 96, 96, 255));
        if (!major || db == -60) continue;
        char lbl[12];
        std::snprintf(lbl, sizeof(lbl), "%d", db);
        DrawTextAt(dl, nullptr, kFontMeter, tickX + Px(7.0f), y + 1.0f, kColTextDim, lbl);
    }
    DrawTextAt(dl, nullptr, kFontMeter, tickX + Px(7.0f), yBot - Px(4.0f), kColTextDim, "dB");
    DrawTextAt(dl, nullptr, kFontMeter, xL + barW * 0.5f, yBot + Px(14.0f), kColTextMuted, "S", 0.5f);
    DrawTextAt(dl, nullptr, kFontMeter, xR + barW * 0.5f, yBot + Px(14.0f), kColTextMuted, "S", 0.5f);

    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace kinetik::ui

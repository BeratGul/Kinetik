#pragma once

#include "core/time.h"
#include "ui/theme.h"

#include <imgui.h>
#include <algorithm>
#include <cmath>

namespace kinetik::ui::icons {

inline void DrawSelectArrow(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    ImVec2 p[7] = {
        { c.x - r * 0.42f, c.y - r * 0.72f },
        { c.x - r * 0.42f, c.y + r * 0.62f },
        { c.x - r * 0.04f, c.y + r * 0.30f },
        { c.x + r * 0.22f, c.y + r * 0.74f },
        { c.x + r * 0.44f, c.y + r * 0.60f },
        { c.x + r * 0.18f, c.y + r * 0.18f },
        { c.x + r * 0.56f, c.y + r * 0.12f },
    };
    dl->AddConvexPolyFilled(p, 7, col);
}

inline void DrawTrackSelectForward(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x - r * 0.68f, c.y - r * 0.42f), ImVec2(c.x + r * 0.42f, c.y - r * 0.42f), col, 1.4f);
    dl->AddLine(ImVec2(c.x - r * 0.68f, c.y + r * 0.42f), ImVec2(c.x + r * 0.42f, c.y + r * 0.42f), col, 1.4f);
    dl->AddLine(ImVec2(c.x - r * 0.68f, c.y), ImVec2(c.x + r * 0.68f, c.y), col, 1.4f);
    dl->AddTriangleFilled(
        ImVec2(c.x + r * 0.22f, c.y - r * 0.58f),
        ImVec2(c.x + r * 0.74f, c.y),
        ImVec2(c.x + r * 0.22f, c.y + r * 0.58f),
        col);
}

inline void DrawRippleEdit(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x - r * 0.34f, c.y - r * 0.62f), ImVec2(c.x - r * 0.34f, c.y + r * 0.62f), col, 1.8f);
    dl->AddLine(ImVec2(c.x - r * 0.34f, c.y - r * 0.62f), ImVec2(c.x + r * 0.04f, c.y - r * 0.62f), col, 1.6f);
    dl->AddLine(ImVec2(c.x - r * 0.34f, c.y + r * 0.62f), ImVec2(c.x + r * 0.04f, c.y + r * 0.62f), col, 1.6f);
    dl->AddLine(ImVec2(c.x - r * 0.1f, c.y), ImVec2(c.x + r * 0.64f, c.y), col, 1.4f);
    dl->AddTriangleFilled(
        ImVec2(c.x + r * 0.30f, c.y - r * 0.32f),
        ImVec2(c.x + r * 0.72f, c.y),
        ImVec2(c.x + r * 0.30f, c.y + r * 0.32f),
        col);
}

inline void DrawRollingEdit(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x, c.y - r * 0.64f), ImVec2(c.x, c.y + r * 0.64f), col, 1.8f);
    dl->AddTriangleFilled(ImVec2(c.x - r * 0.24f, c.y - r * 0.28f), ImVec2(c.x - r * 0.72f, c.y), ImVec2(c.x - r * 0.24f, c.y + r * 0.28f), col);
    dl->AddTriangleFilled(ImVec2(c.x + r * 0.24f, c.y - r * 0.28f), ImVec2(c.x + r * 0.72f, c.y), ImVec2(c.x + r * 0.24f, c.y + r * 0.28f), col);
}

inline void DrawRateStretch(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x - r * 0.52f, c.y - r * 0.62f), ImVec2(c.x - r * 0.52f, c.y + r * 0.62f), col, 1.6f);
    dl->AddLine(ImVec2(c.x + r * 0.52f, c.y - r * 0.62f), ImVec2(c.x + r * 0.52f, c.y + r * 0.62f), col, 1.6f);
    dl->AddLine(ImVec2(c.x - r * 0.32f, c.y), ImVec2(c.x + r * 0.32f, c.y), col, 1.4f);
    dl->AddTriangleFilled(ImVec2(c.x - r * 0.08f, c.y - r * 0.26f), ImVec2(c.x - r * 0.42f, c.y), ImVec2(c.x - r * 0.08f, c.y + r * 0.26f), col);
    dl->AddTriangleFilled(ImVec2(c.x + r * 0.08f, c.y - r * 0.26f), ImVec2(c.x + r * 0.42f, c.y), ImVec2(c.x + r * 0.08f, c.y + r * 0.26f), col);
}

inline void DrawRazor(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    // Sleek tilted diagonal razor blade
    const float cs = 0.7071f;
    auto rot = [&](float x, float y) -> ImVec2 {
        return ImVec2(c.x + (x - y) * cs, c.y + (x + y) * cs);
    };
    ImVec2 p[4] = { rot(-r * 0.72f, -r * 0.36f), rot(r * 0.72f, -r * 0.36f), rot(r * 0.72f, r * 0.36f), rot(-r * 0.72f, r * 0.36f) };
    dl->AddPolyline(p, 4, col, ImDrawFlags_Closed, 1.4f);
    dl->AddLine(rot(-r * 0.50f, 0.0f), rot(r * 0.50f, 0.0f), col, 1.2f);
    dl->AddCircleFilled(rot(0.0f, 0.0f), r * 0.13f, col);
}

inline void DrawSlip(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x - r * 0.22f, c.y - r * 0.62f), ImVec2(c.x - r * 0.22f, c.y + r * 0.62f), col, 1.6f);
    dl->AddLine(ImVec2(c.x + r * 0.22f, c.y - r * 0.62f), ImVec2(c.x + r * 0.22f, c.y + r * 0.62f), col, 1.6f);
    dl->AddTriangleFilled(ImVec2(c.x - r * 0.34f, c.y - r * 0.26f), ImVec2(c.x - r * 0.74f, c.y), ImVec2(c.x - r * 0.34f, c.y + r * 0.26f), col);
    dl->AddTriangleFilled(ImVec2(c.x + r * 0.34f, c.y - r * 0.26f), ImVec2(c.x + r * 0.74f, c.y), ImVec2(c.x + r * 0.34f, c.y + r * 0.26f), col);
}

inline void DrawHand(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRectFilled(ImVec2(c.x - r * 0.38f, c.y - r * 0.08f), ImVec2(c.x + r * 0.36f, c.y + r * 0.58f), col, 2.5f);
    for (int i = -1; i <= 1; ++i) {
        dl->AddLine(ImVec2(c.x + i * r * 0.22f, c.y), ImVec2(c.x + i * r * 0.22f, c.y - r * 0.64f), col, 1.8f);
    }
    dl->AddLine(ImVec2(c.x - r * 0.38f, c.y + r * 0.26f), ImVec2(c.x - r * 0.68f, c.y - r * 0.06f), col, 1.8f);
}

inline void DrawZoom(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddCircle(ImVec2(c.x - r * 0.14f, c.y - r * 0.14f), r * 0.44f, col, 16, 1.5f);
    dl->AddLine(ImVec2(c.x + r * 0.20f, c.y + r * 0.20f), ImVec2(c.x + r * 0.68f, c.y + r * 0.68f), col, 1.8f);
}

inline void DrawHomeIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    ImVec2 roof[3] = {
        { c.x, c.y - r * 0.68f },
        { c.x + r * 0.72f, c.y - r * 0.06f },
        { c.x - r * 0.72f, c.y - r * 0.06f },
    };
    dl->AddConvexPolyFilled(roof, 3, col);
    dl->AddRectFilled(ImVec2(c.x - r * 0.46f, c.y - r * 0.06f), ImVec2(c.x + r * 0.46f, c.y + r * 0.66f), col);
    dl->AddRectFilled(ImVec2(c.x - r * 0.16f, c.y + r * 0.18f), ImVec2(c.x + r * 0.16f, c.y + r * 0.66f), IM_COL32(24, 24, 24, 255));
}

inline void DrawPlay(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddTriangleFilled(
        ImVec2(c.x - r * 0.42f, c.y - r * 0.62f),
        ImVec2(c.x + r * 0.62f, c.y),
        ImVec2(c.x - r * 0.42f, c.y + r * 0.62f),
        col);
}

inline void DrawPause(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRectFilled(ImVec2(c.x - r * 0.48f, c.y - r * 0.58f), ImVec2(c.x - r * 0.14f, c.y + r * 0.58f), col, 1.0f);
    dl->AddRectFilled(ImVec2(c.x + r * 0.14f, c.y - r * 0.58f), ImVec2(c.x + r * 0.48f, c.y + r * 0.58f), col, 1.0f);
}

inline void DrawStepBack(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x - r * 0.48f, c.y - r * 0.56f), ImVec2(c.x - r * 0.48f, c.y + r * 0.56f), col, 1.6f);
    dl->AddTriangleFilled(
        ImVec2(c.x + r * 0.48f, c.y - r * 0.56f),
        ImVec2(c.x - r * 0.30f, c.y),
        ImVec2(c.x + r * 0.48f, c.y + r * 0.56f),
        col);
}

inline void DrawStepForward(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x + r * 0.48f, c.y - r * 0.56f), ImVec2(c.x + r * 0.48f, c.y + r * 0.56f), col, 1.6f);
    dl->AddTriangleFilled(
        ImVec2(c.x - r * 0.48f, c.y - r * 0.56f),
        ImVec2(c.x + r * 0.30f, c.y),
        ImVec2(c.x - r * 0.48f, c.y + r * 0.56f),
        col);
}

inline void DrawMarkIn(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x - r * 0.24f, c.y - r * 0.58f), ImVec2(c.x - r * 0.24f, c.y + r * 0.58f), col, 1.8f);
    dl->AddLine(ImVec2(c.x - r * 0.24f, c.y - r * 0.58f), ImVec2(c.x + r * 0.34f, c.y - r * 0.58f), col, 1.8f);
    dl->AddLine(ImVec2(c.x - r * 0.24f, c.y + r * 0.58f), ImVec2(c.x + r * 0.34f, c.y + r * 0.58f), col, 1.8f);
}

inline void DrawMarkOut(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x + r * 0.24f, c.y - r * 0.58f), ImVec2(c.x + r * 0.24f, c.y + r * 0.58f), col, 1.8f);
    dl->AddLine(ImVec2(c.x - r * 0.34f, c.y - r * 0.58f), ImVec2(c.x + r * 0.24f, c.y - r * 0.58f), col, 1.8f);
    dl->AddLine(ImVec2(c.x - r * 0.34f, c.y + r * 0.58f), ImVec2(c.x + r * 0.24f, c.y + r * 0.58f), col, 1.8f);
}

inline void DrawMarker(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    ImVec2 p[5] = {
        { c.x - r * 0.44f, c.y - r * 0.62f },
        { c.x + r * 0.44f, c.y - r * 0.62f },
        { c.x + r * 0.44f, c.y + r * 0.12f },
        { c.x, c.y + r * 0.68f },
        { c.x - r * 0.44f, c.y + r * 0.12f },
    };
    dl->AddConvexPolyFilled(p, 5, col);
}

inline void DrawLoop(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRect(ImVec2(c.x - r * 0.62f, c.y - r * 0.40f), ImVec2(c.x + r * 0.62f, c.y + r * 0.40f), col, 2.5f, 0, 1.4f);
    dl->AddTriangleFilled(ImVec2(c.x + r * 0.08f, c.y - r * 0.64f), ImVec2(c.x + r * 0.42f, c.y - r * 0.40f), ImVec2(c.x + r * 0.08f, c.y - r * 0.16f), col);
}

inline void DrawCamera(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRect(ImVec2(c.x - r * 0.68f, c.y - r * 0.38f), ImVec2(c.x + r * 0.68f, c.y + r * 0.52f), col, 1.5f, 0, 1.4f);
    dl->AddRectFilled(ImVec2(c.x - r * 0.28f, c.y - r * 0.62f), ImVec2(c.x + r * 0.28f, c.y - r * 0.38f), col, 1.0f);
    dl->AddCircle(ImVec2(c.x, c.y + r * 0.08f), r * 0.26f, col, 12, 1.4f);
}

inline void DrawStopwatch(ImDrawList* dl, ImVec2 c, float r, ImU32 col, bool active) {
    if (active) dl->AddCircleFilled(c, r * 0.64f, IM_COL32(55, 148, 255, 65), 14);
    dl->AddCircle(c, r * 0.64f, col, 14, 1.3f);
    dl->AddLine(ImVec2(c.x - r * 0.24f, c.y - r * 0.88f), ImVec2(c.x + r * 0.24f, c.y - r * 0.88f), col, 1.4f);
    dl->AddLine(ImVec2(c.x, c.y), ImVec2(c.x, c.y - r * 0.40f), col, 1.3f);
    dl->AddLine(ImVec2(c.x, c.y), ImVec2(c.x + r * 0.30f, c.y + r * 0.14f), col, 1.3f);
}

inline void DrawDiamond(ImDrawList* dl, ImVec2 c, float r, ImU32 col, bool filled) {
    ImVec2 p[4] = {
        { c.x, c.y - r }, { c.x + r, c.y }, { c.x, c.y + r }, { c.x - r, c.y }
    };
    if (filled) dl->AddConvexPolyFilled(p, 4, col);
    else dl->AddPolyline(p, 4, col, ImDrawFlags_Closed, 1.25f);
}

// Ease In/Out Bezier hourglass keyframe icon.
inline void DrawBezierHourglass(ImDrawList* dl, ImVec2 c, float r, ImU32 col, bool selected) {
    ImVec2 top[3] = { { c.x - r * 0.72f, c.y - r * 0.92f }, { c.x + r * 0.72f, c.y - r * 0.92f }, { c.x, c.y } };
    ImVec2 bot[3] = { { c.x, c.y }, { c.x + r * 0.72f, c.y + r * 0.92f }, { c.x - r * 0.72f, c.y + r * 0.92f } };
    if (selected) {
        dl->AddConvexPolyFilled(top, 3, col);
        dl->AddConvexPolyFilled(bot, 3, col);
    } else {
        dl->AddPolyline(top, 3, col, ImDrawFlags_Closed, 1.2f);
        dl->AddPolyline(bot, 3, col, ImDrawFlags_Closed, 1.2f);
    }
}

inline void DrawResetArrow(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->PathArcTo(c, r * 0.56f, -2.5f, 1.8f, 14);
    dl->PathStroke(col, 0, 1.3f);
    dl->AddTriangleFilled(
        ImVec2(c.x - r * 0.50f, c.y - r * 0.70f),
        ImVec2(c.x - r * 0.76f, c.y - r * 0.12f),
        ImVec2(c.x - r * 0.14f, c.y - r * 0.24f),
        col);
}

inline void DrawEye(ImDrawList* dl, ImVec2 c, float r, ImU32 col, bool open) {
    dl->AddEllipse(c, ImVec2(r * 0.74f, r * 0.42f), col, 0.0f, 14, 1.2f);
    if (open) {
        dl->AddCircleFilled(c, r * 0.22f, col, 10);
    } else {
        dl->AddLine(ImVec2(c.x - r * 0.62f, c.y + r * 0.52f), ImVec2(c.x + r * 0.62f, c.y - r * 0.52f), col, 1.4f);
    }
}

inline void DrawLock(ImDrawList* dl, ImVec2 c, float r, ImU32 col, bool locked) {
    dl->AddRectFilled(ImVec2(c.x - r * 0.48f, c.y - r * 0.04f), ImVec2(c.x + r * 0.48f, c.y + r * 0.64f), col, 1.0f);
    const float sh = locked ? 0.0f : r * 0.18f;
    dl->PathArcTo(ImVec2(c.x + sh, c.y - r * 0.08f), r * 0.30f, 3.14159f, 6.28318f, 10);
    dl->PathStroke(col, 0, 1.3f);
}

inline void DrawSyncLock(ImDrawList* dl, ImVec2 c, float r, ImU32 col, bool active) {
    dl->AddRect(ImVec2(c.x - r * 0.62f, c.y - r * 0.42f), ImVec2(c.x + r * 0.62f, c.y + r * 0.42f), active ? col : kColTextMuted, 1.0f, 0, 1.2f);
    dl->AddLine(ImVec2(c.x - r * 0.62f, c.y), ImVec2(c.x + r * 0.62f, c.y), active ? col : kColTextMuted, 1.1f);
}

inline void DrawMicIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRectFilled(ImVec2(c.x - r * 0.28f, c.y - r * 0.72f), ImVec2(c.x + r * 0.28f, c.y + r * 0.06f), col, r * 0.26f);
    dl->PathArcTo(ImVec2(c.x, c.y - r * 0.08f), r * 0.48f, 0.0f, 3.14159f, 12);
    dl->PathStroke(col, 0, 1.4f);
    dl->AddLine(ImVec2(c.x, c.y + r * 0.40f), ImVec2(c.x, c.y + r * 0.74f), col, 1.4f);
    dl->AddLine(ImVec2(c.x - r * 0.30f, c.y + r * 0.74f), ImVec2(c.x + r * 0.30f, c.y + r * 0.74f), col, 1.4f);
}

inline void DrawWrench(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x - r * 0.56f, c.y + r * 0.56f), ImVec2(c.x + r * 0.36f, c.y - r * 0.36f), col, 2.0f);
    dl->AddCircle(ImVec2(c.x + r * 0.42f, c.y - r * 0.42f), r * 0.26f, col, 10, 1.4f);
}

inline void DrawMagnet(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->PathArcTo(ImVec2(c.x, c.y - r * 0.04f), r * 0.44f, 0.0f, 3.14159f, 12);
    dl->PathStroke(col, 0, 1.8f);
    dl->AddLine(ImVec2(c.x - r * 0.44f, c.y - r * 0.04f), ImVec2(c.x - r * 0.44f, c.y - r * 0.58f), col, 1.8f);
    dl->AddLine(ImVec2(c.x + r * 0.44f, c.y - r * 0.04f), ImVec2(c.x + r * 0.44f, c.y - r * 0.58f), col, 1.8f);
}

inline void DrawLink(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRect(ImVec2(c.x - r * 0.68f, c.y - r * 0.28f), ImVec2(c.x + r * 0.06f, c.y + r * 0.28f), col, r * 0.28f, 0, 1.3f);
    dl->AddRect(ImVec2(c.x - r * 0.06f, c.y - r * 0.28f), ImVec2(c.x + r * 0.68f, c.y + r * 0.28f), col, r * 0.28f, 0, 1.3f);
}

inline void DrawSpeaker(ImDrawList* dl, ImVec2 c, float r, ImU32 col, bool muted) {
    ImVec2 p[6] = {
        { c.x - r * 0.66f, c.y - r * 0.24f }, { c.x - r * 0.26f, c.y - r * 0.24f },
        { c.x + r * 0.16f, c.y - r * 0.58f }, { c.x + r * 0.16f, c.y + r * 0.58f },
        { c.x - r * 0.26f, c.y + r * 0.24f }, { c.x - r * 0.66f, c.y + r * 0.24f },
    };
    dl->AddConvexPolyFilled(p, 6, col);
    if (muted) {
        dl->AddLine(ImVec2(c.x + r * 0.32f, c.y - r * 0.26f), ImVec2(c.x + r * 0.72f, c.y + r * 0.26f), IM_COL32(235, 85, 85, 255), 1.5f);
        dl->AddLine(ImVec2(c.x + r * 0.72f, c.y - r * 0.26f), ImVec2(c.x + r * 0.32f, c.y + r * 0.26f), IM_COL32(235, 85, 85, 255), 1.5f);
    } else {
        dl->PathArcTo(ImVec2(c.x + r * 0.22f, c.y), r * 0.34f, -0.9f, 0.9f, 8);
        dl->PathStroke(col, 0, 1.3f);
    }
}

inline void DrawBinFolder(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRectFilled(ImVec2(c.x - r * 0.68f, c.y - r * 0.52f), ImVec2(c.x - r * 0.08f, c.y - r * 0.20f), col, 1.0f);
    dl->AddRectFilled(ImVec2(c.x - r * 0.68f, c.y - r * 0.28f), ImVec2(c.x + r * 0.68f, c.y + r * 0.52f), col, 1.0f);
}

inline void DrawListView(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    for (int i = -1; i <= 1; ++i) {
        const float y = c.y + i * r * 0.40f;
        dl->AddLine(ImVec2(c.x - r * 0.64f, y), ImVec2(c.x + r * 0.64f, y), col, 1.5f);
    }
}

inline void DrawGridView(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    const float g = r * 0.30f;
    dl->AddRectFilled(ImVec2(c.x - r * 0.64f, c.y - r * 0.64f), ImVec2(c.x - r * 0.64f + g * 1.8f, c.y - r * 0.64f + g * 1.8f), col, 1.0f);
    dl->AddRectFilled(ImVec2(c.x + r * 0.64f - g * 1.8f, c.y - r * 0.64f), ImVec2(c.x + r * 0.64f, c.y - r * 0.64f + g * 1.8f), col, 1.0f);
    dl->AddRectFilled(ImVec2(c.x - r * 0.64f, c.y + r * 0.64f - g * 1.8f), ImVec2(c.x - r * 0.64f + g * 1.8f, c.y + r * 0.64f), col, 1.0f);
    dl->AddRectFilled(ImVec2(c.x + r * 0.64f - g * 1.8f, c.y + r * 0.64f - g * 1.8f), ImVec2(c.x + r * 0.64f, c.y + r * 0.64f), col, 1.0f);
}

inline void DrawTrash(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x - r * 0.52f, c.y - r * 0.42f), ImVec2(c.x + r * 0.52f, c.y - r * 0.42f), col, 1.4f);
    dl->AddRect(ImVec2(c.x - r * 0.38f, c.y - r * 0.34f), ImVec2(c.x + r * 0.38f, c.y + r * 0.58f), col, 1.0f, 0, 1.2f);
}

inline void DrawFxBadge(ImDrawList* dl, ImVec2 p0, ImVec2 p1, bool active) {
    dl->AddRectFilled(p0, p1, active ? kColFxActive : kColFxDefault, 2.0f);
    dl->AddText(ImVec2(p0.x + 2.0f, p0.y - 1.5f), IM_COL32(236, 236, 240, 255), "fx");
}

inline void DrawSearchIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddCircle(ImVec2(c.x - r * 0.15f, c.y - r * 0.15f), r * 0.46f, col, 12, 1.3f);
    dl->AddLine(ImVec2(c.x + r * 0.18f, c.y + r * 0.18f), ImVec2(c.x + r * 0.62f, c.y + r * 0.62f), col, 1.4f);
}

inline void DrawPenTool(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    ImVec2 p[4] = {
        { c.x, c.y - r * 0.72f },
        { c.x + r * 0.44f, c.y + r * 0.08f },
        { c.x, c.y + r * 0.62f },
        { c.x - r * 0.44f, c.y + r * 0.08f },
    };
    dl->AddPolyline(p, 4, col, ImDrawFlags_Closed, 1.3f);
    dl->AddLine(ImVec2(c.x, c.y - r * 0.72f), ImVec2(c.x, c.y - r * 0.05f), col, 1.1f);
    dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.02f), r * 0.12f, col);
}

inline void DrawTypeTool(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x - r * 0.56f, c.y - r * 0.58f), ImVec2(c.x + r * 0.56f, c.y - r * 0.58f), col, 1.8f);
    dl->AddLine(ImVec2(c.x, c.y - r * 0.58f), ImVec2(c.x, c.y + r * 0.62f), col, 1.8f);
    dl->AddLine(ImVec2(c.x - r * 0.28f, c.y + r * 0.62f), ImVec2(c.x + r * 0.28f, c.y + r * 0.62f), col, 1.5f);
}

inline void DrawExportIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRect(ImVec2(c.x - r * 0.54f, c.y - r * 0.10f), ImVec2(c.x + r * 0.54f, c.y + r * 0.62f), col, 1.0f, 0, 1.3f);
    dl->AddLine(ImVec2(c.x, c.y + r * 0.24f), ImVec2(c.x, c.y - r * 0.66f), col, 1.4f);
    dl->AddLine(ImVec2(c.x - r * 0.28f, c.y - r * 0.36f), ImVec2(c.x, c.y - r * 0.66f), col, 1.4f);
    dl->AddLine(ImVec2(c.x + r * 0.28f, c.y - r * 0.36f), ImVec2(c.x, c.y - r * 0.66f), col, 1.4f);
}

inline void DrawWorkspacesIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRect(ImVec2(c.x - r * 0.64f, c.y - r * 0.52f), ImVec2(c.x + r * 0.64f, c.y + r * 0.52f), col, 1.0f, 0, 1.2f);
    dl->AddLine(ImVec2(c.x - r * 0.64f, c.y + r * 0.08f), ImVec2(c.x + r * 0.64f, c.y + r * 0.08f), col, 1.2f);
    dl->AddLine(ImVec2(c.x - r * 0.10f, c.y - r * 0.52f), ImVec2(c.x - r * 0.10f, c.y + r * 0.08f), col, 1.2f);
}

inline void DrawCheckCircleIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddCircle(c, r * 0.62f, col, 14, 1.25f);
    dl->AddLine(ImVec2(c.x - r * 0.28f, c.y + r * 0.02f), ImVec2(c.x - r * 0.06f, c.y + r * 0.26f), col, 1.3f);
    dl->AddLine(ImVec2(c.x - r * 0.06f, c.y + r * 0.26f), ImVec2(c.x + r * 0.32f, c.y - r * 0.22f), col, 1.3f);
}

inline void DrawSpeechIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRect(ImVec2(c.x - r * 0.62f, c.y - r * 0.50f), ImVec2(c.x + r * 0.62f, c.y + r * 0.34f), col, 1.8f, 0, 1.25f);
    dl->AddTriangleFilled(ImVec2(c.x - r * 0.22f, c.y + r * 0.34f), ImVec2(c.x + r * 0.06f, c.y + r * 0.34f), ImVec2(c.x - r * 0.22f, c.y + r * 0.64f), col);
}

inline void DrawBulbIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddCircle(ImVec2(c.x, c.y - r * 0.12f), r * 0.44f, col, 12, 1.25f);
    dl->AddLine(ImVec2(c.x - r * 0.22f, c.y + r * 0.36f), ImVec2(c.x + r * 0.22f, c.y + r * 0.36f), col, 1.4f);
    dl->AddLine(ImVec2(c.x - r * 0.16f, c.y + r * 0.58f), ImVec2(c.x + r * 0.16f, c.y + r * 0.58f), col, 1.4f);
}

inline void DrawFullscreenIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    const float s = r * 0.62f;
    dl->AddLine(ImVec2(c.x - s, c.y + s), ImVec2(c.x - s * 0.25f, c.y + s * 0.25f), col, 1.3f);
    dl->AddLine(ImVec2(c.x - s, c.y + s), ImVec2(c.x - s, c.y + s * 0.42f), col, 1.3f);
    dl->AddLine(ImVec2(c.x - s, c.y + s), ImVec2(c.x - s * 0.42f, c.y + s), col, 1.3f);
    dl->AddLine(ImVec2(c.x + s, c.y - s), ImVec2(c.x + s * 0.25f, c.y - s * 0.25f), col, 1.3f);
    dl->AddLine(ImVec2(c.x + s, c.y - s), ImVec2(c.x + s, c.y - s * 0.42f), col, 1.3f);
    dl->AddLine(ImVec2(c.x + s, c.y - s), ImVec2(c.x + s * 0.42f, c.y - s), col, 1.3f);
}

inline void DrawNewSequenceIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRect(ImVec2(c.x - r * 0.62f, c.y - r * 0.52f), ImVec2(c.x + r * 0.62f, c.y + r * 0.52f), col, 1.0f, 0, 1.2f);
    dl->AddLine(ImVec2(c.x - r * 0.42f, c.y - r * 0.16f), ImVec2(c.x + r * 0.08f, c.y - r * 0.16f), col, 1.4f);
    dl->AddLine(ImVec2(c.x - r * 0.16f, c.y + r * 0.18f), ImVec2(c.x + r * 0.42f, c.y + r * 0.18f), col, 1.4f);
}

inline void DrawInsertIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x - r * 0.66f, c.y + r * 0.44f), ImVec2(c.x + r * 0.66f, c.y + r * 0.44f), col, 1.4f);
    dl->AddLine(ImVec2(c.x, c.y - r * 0.62f), ImVec2(c.x, c.y + r * 0.16f), col, 1.4f);
    dl->AddTriangleFilled(ImVec2(c.x - r * 0.34f, c.y - r * 0.06f), ImVec2(c.x + r * 0.34f, c.y - r * 0.06f), ImVec2(c.x, c.y + r * 0.30f), col);
}

inline void DrawOverwriteIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x - r * 0.66f, c.y + r * 0.44f), ImVec2(c.x - r * 0.22f, c.y + r * 0.44f), col, 1.4f);
    dl->AddLine(ImVec2(c.x + r * 0.22f, c.y + r * 0.44f), ImVec2(c.x + r * 0.66f, c.y + r * 0.44f), col, 1.4f);
    dl->AddRectFilled(ImVec2(c.x - r * 0.30f, c.y - r * 0.48f), ImVec2(c.x + r * 0.30f, c.y + r * 0.16f), col, 1.0f);
}

inline void DrawFxMuteIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddText(ImVec2(c.x - r * 0.72f, c.y - r * 0.85f), col, "fx");
}

inline void DrawPlusIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x - r * 0.56f, c.y), ImVec2(c.x + r * 0.56f, c.y), col, 1.6f);
    dl->AddLine(ImVec2(c.x, c.y - r * 0.56f), ImVec2(c.x, c.y + r * 0.56f), col, 1.6f);
}

inline void DrawSequenceBadgeIcon(ImDrawList* dl, ImVec2 p0, float sz, ImU32 swatchCol, ImU32 iconCol) {
    dl->AddRectFilled(p0, ImVec2(p0.x + sz, p0.y + sz), swatchCol, 1.0f);
    const ImVec2 ic(p0.x + sz + 9.0f, p0.y + sz * 0.5f);
    dl->AddLine(ImVec2(ic.x - 4.5f, ic.y - 3.0f), ImVec2(ic.x + 1.0f, ic.y - 3.0f), iconCol, 1.3f);
    dl->AddLine(ImVec2(ic.x - 4.5f, ic.y), ImVec2(ic.x + 4.5f, ic.y), iconCol, 1.3f);
    dl->AddLine(ImVec2(ic.x - 2.0f, ic.y + 3.0f), ImVec2(ic.x + 4.5f, ic.y + 3.0f), iconCol, 1.3f);
}

inline void DrawSplitViewIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRect(ImVec2(c.x - r * 0.62f, c.y - r * 0.50f), ImVec2(c.x + r * 0.62f, c.y + r * 0.50f), col, 1.0f, 0, 1.2f);
    dl->AddLine(ImVec2(c.x, c.y - r * 0.50f), ImVec2(c.x, c.y + r * 0.50f), col, 1.2f);
}

inline void DrawFilterIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    ImVec2 pts[4] = {
        { c.x - r * 0.60f, c.y - r * 0.52f },
        { c.x + r * 0.60f, c.y - r * 0.52f },
        { c.x + r * 0.16f, c.y + r * 0.08f },
        { c.x - r * 0.16f, c.y + r * 0.08f },
    };
    dl->AddPolyline(pts, 4, col, ImDrawFlags_Closed, 1.2f);
    dl->AddLine(ImVec2(c.x - r * 0.14f, c.y + r * 0.08f), ImVec2(c.x - r * 0.14f, c.y + r * 0.56f), col, 1.2f);
    dl->AddLine(ImVec2(c.x + r * 0.14f, c.y + r * 0.08f), ImVec2(c.x + r * 0.14f, c.y + r * 0.56f), col, 1.2f);
}

inline void DrawOpenInPanelIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRect(ImVec2(c.x - r * 0.56f, c.y - r * 0.42f), ImVec2(c.x + r * 0.42f, c.y + r * 0.56f), col, 1.0f, 0, 1.2f);
    dl->AddLine(ImVec2(c.x - r * 0.10f, c.y + r * 0.10f), ImVec2(c.x + r * 0.58f, c.y - r * 0.58f), col, 1.3f);
    dl->AddLine(ImVec2(c.x + r * 0.16f, c.y - r * 0.58f), ImVec2(c.x + r * 0.58f, c.y - r * 0.58f), col, 1.3f);
    dl->AddLine(ImVec2(c.x + r * 0.58f, c.y - r * 0.58f), ImVec2(c.x + r * 0.58f, c.y - r * 0.16f), col, 1.3f);
}

inline void DrawPlayAudioIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddTriangleFilled(
        ImVec2(c.x - r * 0.58f, c.y - r * 0.44f),
        ImVec2(c.x - r * 0.02f, c.y),
        ImVec2(c.x - r * 0.58f, c.y + r * 0.44f),
        col);
    dl->PathArcTo(ImVec2(c.x + r * 0.06f, c.y), r * 0.30f, -0.85f, 0.85f, 8);
    dl->PathStroke(col, 0, 1.2f);
    dl->PathArcTo(ImVec2(c.x + r * 0.06f, c.y), r * 0.56f, -0.85f, 0.85f, 10);
    dl->PathStroke(col, 0, 1.2f);
}

inline void DrawFilmIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddRect(ImVec2(c.x - r * 0.62f, c.y - r * 0.48f), ImVec2(c.x + r * 0.62f, c.y + r * 0.48f), col, 1.0f, 0, 1.2f);
    dl->AddLine(ImVec2(c.x - r * 0.30f, c.y - r * 0.48f), ImVec2(c.x - r * 0.30f, c.y + r * 0.48f), col, 1.0f);
    dl->AddLine(ImVec2(c.x + r * 0.30f, c.y - r * 0.48f), ImVec2(c.x + r * 0.30f, c.y + r * 0.48f), col, 1.0f);
}

inline void DrawWaveformMiniIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    const float hs[5] = { 0.25f, 0.62f, 0.42f, 0.72f, 0.28f };
    for (int i = 0; i < 5; ++i) {
        const float x = c.x + (static_cast<float>(i) - 2.0f) * r * 0.28f;
        dl->AddLine(ImVec2(x, c.y - r * hs[i]), ImVec2(x, c.y + r * hs[i]), col, 1.3f);
    }
}

inline void DrawFocusBorder(ImDrawList* dl, ImVec2 p0, ImVec2 p1) {
    dl->AddRect(ImVec2(p0.x + 0.5f, p0.y + 0.5f), ImVec2(p1.x - 0.5f, p1.y - 0.5f), kColFocusRing, 0.0f, 0, 1.0f);
}

// Reusable horizontal zoom/scroll bar: o========o
// Returns true if scrollTick or secPerPx changed.
inline bool DrawZoomScrollRail(
    const char* id,
    ImDrawList* dl,
    ImVec2 p0,
    float width,
    float height,
    TickTime totalDuration,
    TickTime& scrollTick,
    double& secPerPx,
    float viewportPx,
    double maxSecPerPx,
    int& dragMode,
    float& dragStartX,
    TickTime& dragOrigScroll,
    double& dragOrigSecPerPx,
    double& dragOrigTotalSec)
{
    const float w = std::max(60.0f, width);
    const ImVec2 p1(p0.x + w, p0.y + height);
    dl->AddRectFilled(p0, p1, IM_COL32(22, 22, 22, 255));
    dl->AddLine(p0, ImVec2(p1.x, p0.y), kColBorder);

    const double safeMaxSpp = std::max(0.5, maxSecPerPx);
    const double safeMinSpp = 0.0002;
    const double safeVp = std::max(50.0, static_cast<double>(viewportPx));
    const double minViewSec = std::max(0.25, safeVp * safeMinSpp);
    const double baseTotalSec = std::max(TicksToSeconds(totalDuration) * 1.15, 10.0);
    const double refTotalSec = (dragMode != 0 && dragOrigTotalSec > 1.0)
                                   ? dragOrigTotalSec
                                   : std::max(baseTotalSec, safeVp * secPerPx);

    const double viewSec = std::min(refTotalSec, std::max(minViewSec, safeVp * secPerPx));
    const double maxStartSec = std::max(0.0, refTotalSec - viewSec);
    const double startSec = std::clamp(TicksToSeconds(scrollTick), 0.0, maxStartSec);

    const float pad = 6.0f;
    const float railW = std::max(20.0f, w - pad * 2.0f);
    const float railX0 = p0.x + pad;
    const float cy = p0.y + height * 0.5f;

    const float minThumbW = std::min(28.0f, railW);
    const float rawThumbW = static_cast<float>((viewSec / refTotalSec) * railW);
    const float thumbW = std::clamp(rawThumbW, minThumbW, railW);
    const float availTrack = std::max(0.0f, railW - thumbW);
    const float tx0 = railX0 + ((maxStartSec > 1e-6) ? static_cast<float>(startSec / maxStartSec) * availTrack : 0.0f);
    const float tx1 = tx0 + thumbW;

    // Track groove
    dl->AddRectFilled(ImVec2(railX0, cy - 2.0f), ImVec2(railX0 + railW, cy + 2.0f), IM_COL32(38, 38, 40, 255), 2.0f);
    // Thumb bar
    dl->AddRectFilled(ImVec2(tx0, cy - 3.5f), ImVec2(tx1, cy + 3.5f), IM_COL32(90, 90, 94, 255), 3.0f);
    // Left & right circular zoom handles
    const float hr = 5.0f;
    dl->AddCircleFilled(ImVec2(tx0, cy), hr, IM_COL32(30, 30, 32, 255), 12);
    dl->AddCircle(ImVec2(tx0, cy), hr, IM_COL32(180, 180, 184, 255), 12, 1.5f);
    dl->AddCircleFilled(ImVec2(tx1, cy), hr, IM_COL32(30, 30, 32, 255), 12);
    dl->AddCircle(ImVec2(tx1, cy), hr, IM_COL32(180, 180, 184, 255), 12, 1.5f);

    ImGui::SetCursorScreenPos(p0);
    ImGui::PushID(id);
    ImGui::InvisibleButton("##zrail", ImVec2(w, height));
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool hov = ImGui::IsItemHovered();
    bool changed = false;

    if (hov && ImGui::IsMouseClicked(0)) {
        if (std::fabs(mouse.x - tx0) <= 6.5f) dragMode = 1;
        else if (std::fabs(mouse.x - tx1) <= 6.5f) dragMode = 2;
        else if (mouse.x >= tx0 && mouse.x <= tx1) dragMode = 3;
        else {
            const double clickFrac = std::clamp<double>((mouse.x - railX0) / railW, 0.0, 1.0);
            const double nextStart = std::clamp(clickFrac * refTotalSec - viewSec * 0.5, 0.0, maxStartSec);
            scrollTick = std::max<TickTime>(0, SecondsToTicks(nextStart));
            changed = true;
            dragMode = 3;
        }
        dragStartX = mouse.x;
        dragOrigScroll = scrollTick;
        dragOrigSecPerPx = secPerPx;
        dragOrigTotalSec = refTotalSec;
    }

    if (dragMode != 0) {
        if (ImGui::IsMouseDown(0)) {
            const double dxPx = static_cast<double>(mouse.x - dragStartX);
            const double origViewSec = std::min(refTotalSec, std::max(minViewSec, safeVp * dragOrigSecPerPx));
            const double origMaxStart = std::max(0.0, refTotalSec - origViewSec);
            const double origStartSec = std::clamp(TicksToSeconds(dragOrigScroll), 0.0, origMaxStart);
            if (dragMode == 3) {
                const float origThumbW = std::clamp(static_cast<float>((origViewSec / refTotalSec) * railW), minThumbW, railW);
                const double availDrag = std::max(1.0, static_cast<double>(railW - origThumbW));
                const double nextStart = std::clamp(origStartSec + (dxPx / availDrag) * origMaxStart, 0.0, origMaxStart);
                scrollTick = std::max<TickTime>(0, SecondsToTicks(nextStart));
                changed = true;
            } else if (dragMode == 2) {
                const double dxSec = (dxPx / railW) * refTotalSec;
                const double maxAllowedView = std::max(minViewSec, std::min(refTotalSec - origStartSec, safeVp * safeMaxSpp));
                const double nextView = std::clamp(origViewSec + dxSec, minViewSec, maxAllowedView);
                secPerPx = std::clamp(nextView / safeVp, safeMinSpp, safeMaxSpp);
                changed = true;
            } else if (dragMode == 1) {
                const double dxSec = (dxPx / railW) * refTotalSec;
                const double origEndSec = std::min(refTotalSec, origStartSec + origViewSec);
                const double maxAllowedView = std::max(minViewSec, std::min(origEndSec, safeVp * safeMaxSpp));
                const double nextView = std::clamp(origViewSec - dxSec, minViewSec, maxAllowedView);
                secPerPx = std::clamp(nextView / safeVp, safeMinSpp, safeMaxSpp);
                scrollTick = std::max<TickTime>(0, SecondsToTicks(origEndSec - nextView));
                changed = true;
            }
        } else {
            dragMode = 0;
        }
    }
    ImGui::PopID();
    return changed;
}

} // namespace kinetik::ui::icons

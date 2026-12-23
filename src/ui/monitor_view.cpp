#include "ui/monitor_view.h"
#include "ui/icons.h"
#include "ui/theme.h"

#include <imgui.h>
#include <algorithm>
#include <cmath>

namespace kinetik::ui {

namespace {

// Icon button centred on (cx, cy).
bool MonitorButton(AppState& state, const char* id, UiIcon icon, float cx, float cy, const char* tip,
                   bool active = false, bool dimmed = false, float iconPx = 17.0f) {
    const float half = Px(12.0f);
    const ImVec2 p0(std::round(cx) - half, std::round(cy) - half);
    const ImVec2 p1(p0.x + half * 2.0f, p0.y + half * 2.0f);
    ImGui::SetCursorScreenPos(p0);
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(half * 2.0f, half * 2.0f));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (active) dl->AddRectFilled(p0, p1, kColBtnActive, Px(4.0f));
    else if (hovered && !dimmed) dl->AddRectFilled(p0, p1, kColBgHover, Px(4.0f));
    DrawUiIcon(dl, state.assets, icon, ImVec2(p0.x + half, p0.y + half), Px(iconPx),
               dimmed ? kColDisabled : ((active || hovered) ? kColTextBright : kColIcon));
    if (hovered && tip && state.prefs.showTooltips) ImGui::SetTooltip("%s", tip);
    return clicked && !dimmed;
}

Clip* FindSelectedVideoClipAtPlayhead(AppState& state) {
    if (state.primarySelectedClipId == 0) return nullptr;
    Track* tr = nullptr;
    Clip* c = state.project.sequence.FindClipById(state.primarySelectedClipId, &tr);
    if (!c || !tr || tr->type != TrackType::Video) return nullptr;
    if (state.playhead < c->timelineStart || state.playhead >= c->TimelineEnd()) return nullptr;
    return c;
}

void DrawMotionDirectManipulation(
    AppState& state,
    ImDrawList* dl,
    float ox,
    float oy,
    float drawW,
    float drawH)
{
    Clip* clip = FindSelectedVideoClipAtPlayhead(state);
    if (!clip || !state.showMotionOverlay) return;

    const TickTime localT = clip->SeqToLinearClipTime(state.playhead);
    const float px = static_cast<float>(clip->transform.posX.Evaluate(localT)) * drawW + ox;
    const float py = static_cast<float>(clip->transform.posY.Evaluate(localT)) * drawH + oy;
    const float sx = static_cast<float>(clip->transform.scaleX.Evaluate(localT) * 0.01);
    const float sy = static_cast<float>((clip->transform.uniformScale ? clip->transform.scaleX.Evaluate(localT) : clip->transform.scaleY.Evaluate(localT)) * 0.01);
    const float rotRad = static_cast<float>(clip->transform.rotation.Evaluate(localT) * 3.14159265358979323846 / 180.0);

    const float halfW = drawW * 0.5f * sx;
    const float halfH = drawH * 0.5f * sy;
    const float cs = std::cos(rotRad);
    const float sn = std::sin(rotRad);

    auto xformPt = [&](float lx, float ly) -> ImVec2 {
        return ImVec2(px + lx * cs - ly * sn, py + lx * sn + ly * cs);
    };

    const ImVec2 corners[4] = {
        xformPt(-halfW, -halfH),
        xformPt( halfW, -halfH),
        xformPt( halfW,  halfH),
        xformPt(-halfW,  halfH),
    };
    const ImVec2 rotStem = xformPt(0.0f, -halfH);
    const ImVec2 rotHandle = xformPt(0.0f, -halfH - 22.0f);

    // Bounding box & rotation stem
    dl->AddPolyline(corners, 4, kColAccentBright, ImDrawFlags_Closed, 1.4f);
    dl->AddLine(rotStem, rotHandle, kColAccentBright, 1.3f);
    dl->AddCircleFilled(rotHandle, 4.5f, IM_COL32(255, 255, 255, 255));
    dl->AddCircle(rotHandle, 4.5f, kColAccent, 12, 1.5f);

    for (const auto& cp : corners) {
        dl->AddRectFilled(ImVec2(cp.x - 4.0f, cp.y - 4.0f), ImVec2(cp.x + 4.0f, cp.y + 4.0f), IM_COL32(255, 255, 255, 255));
        dl->AddRect(ImVec2(cp.x - 4.0f, cp.y - 4.0f), ImVec2(cp.x + 4.0f, cp.y + 4.0f), kColAccent, 0.0f, 0, 1.2f);
    }

    // Center anchor crosshair
    dl->AddCircle(ImVec2(px, py), 6.0f, kColAccentBright, 14, 1.4f);
    dl->AddLine(ImVec2(px - 9.0f, py), ImVec2(px + 9.0f, py), kColAccentBright, 1.2f);
    dl->AddLine(ImVec2(px, py - 9.0f), ImVec2(px, py + 9.0f), kColAccentBright, 1.2f);

    // Mouse interaction for direct manipulation
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool inMonitor = (mouse.x >= ox - 24.0f && mouse.x <= ox + drawW + 24.0f &&
                            mouse.y >= oy - 24.0f && mouse.y <= oy + drawH + 24.0f);

    if (inMonitor && ImGui::IsMouseClicked(0) && state.monDragMode == 0 && !ImGui::IsAnyItemActive()) {
        if (std::hypot(mouse.x - rotHandle.x, mouse.y - rotHandle.y) <= 9.0f) {
            state.monDragMode = 3;
            state.history.PushSnapshot(state.project);
            state.monOrigVal0 = clip->transform.rotation.Evaluate(localT);
            state.monDragStartX = std::atan2(mouse.y - py, mouse.x - px);
        } else {
            bool hitCorner = false;
            for (const auto& cp : corners) {
                if (std::hypot(mouse.x - cp.x, mouse.y - cp.y) <= 9.0f) {
                    hitCorner = true;
                    break;
                }
            }
            if (hitCorner) {
                state.monDragMode = 2;
                state.history.PushSnapshot(state.project);
                state.monOrigVal0 = clip->transform.scaleX.Evaluate(localT);
                state.monDragStartX = std::max(8.0f, std::hypot(mouse.x - px, mouse.y - py));
            } else if (std::fabs(mouse.x - px) <= std::max(16.0f, halfW) &&
                       std::fabs(mouse.y - py) <= std::max(16.0f, halfH)) {
                state.monDragMode = 1;
                state.history.PushSnapshot(state.project);
                state.monDragStartX = mouse.x;
                state.monDragStartY = mouse.y;
                state.monOrigVal0 = clip->transform.posX.Evaluate(localT);
                state.monOrigVal1 = clip->transform.posY.Evaluate(localT);
            }
        }
    }

    if (state.monDragMode != 0) {
        if (ImGui::IsMouseDown(0)) {
            if (state.monDragMode == 1) {
                const double nx = state.monOrigVal0 + static_cast<double>(mouse.x - state.monDragStartX) / std::max(1.0f, drawW);
                const double ny = state.monOrigVal1 + static_cast<double>(mouse.y - state.monDragStartY) / std::max(1.0f, drawH);
                if (clip->transform.posX.animated) clip->transform.posX.AddOrSetKey(localT, nx);
                else clip->transform.posX.defaultValue = nx;
                if (clip->transform.posY.animated) clip->transform.posY.AddOrSetKey(localT, ny);
                else clip->transform.posY.defaultValue = ny;
            } else if (state.monDragMode == 2) {
                const float curDist = std::max(4.0f, std::hypot(mouse.x - px, mouse.y - py));
                const double ns = std::clamp(state.monOrigVal0 * (curDist / state.monDragStartX), 1.0, 1000.0);
                if (clip->transform.scaleX.animated) clip->transform.scaleX.AddOrSetKey(localT, ns);
                else clip->transform.scaleX.defaultValue = ns;
            } else if (state.monDragMode == 3) {
                const float curAng = std::atan2(mouse.y - py, mouse.x - px);
                const double nr = state.monOrigVal0 + static_cast<double>(curAng - state.monDragStartX) * (180.0 / 3.14159265358979323846);
                if (clip->transform.rotation.animated) clip->transform.rotation.AddOrSetKey(localT, nr);
                else clip->transform.rotation.defaultValue = nr;
            }
        } else {
            state.monDragMode = 0;
        }
    }
}

} // namespace

void DrawMonitorView(AppState& state, GpuCompositor& compositor) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool hasSeq = (state.sequenceActive || state.HasAnyClips());
    const std::string progTitle = std::string("Program: ") + (hasSeq ? state.project.sequence.name : "(no sequences)") + "###Program";
    ImGui::Begin(progTitle.c_str(), nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float barH = Px(56.0f);
    const float viewH = std::max(48.0f, avail.y - barH);
    const float viewW = std::max(48.0f, avail.x);
    const float rOff = state.showProgramRulers ? 14.0f : 0.0f;

    const int playDir = (state.shuttleSpeed < 0.0) ? -1 : 1;
    state.decoderPool.SetPlaybackMode(state.playing, playDir);
    const int prefetchDir = state.playing ? playDir : 0;
    bool frameMissed = false;
    ID3D11ShaderResourceView* srv = compositor.CompositeSequenceFrame(
        state.project, state.playhead, state.playbackDownsample, state.decoderPool,
        /*syncDecode=*/false, prefetchDir, &frameMissed);

    if (state.playing && hasSeq) {
        const int64_t curSeqFrame = TicksToFrame(state.playhead, state.project.sequence.fps);
        if (state.lastPlayedSeqFrame >= 0 && curSeqFrame != state.lastPlayedSeqFrame) {
            const int64_t step = (state.shuttleSpeed >= 0.0)
                                     ? (curSeqFrame - state.lastPlayedSeqFrame)
                                     : (state.lastPlayedSeqFrame - curSeqFrame);
            if (std::fabs(std::fabs(state.shuttleSpeed) - 1.0) < 0.05 && step > 1 && step < 120) {
                state.droppedFrameCount += static_cast<int>(step - 1);
                state.droppedFrameFlashTimer = 2.0;
            }
            if (frameMissed) {
                ++state.droppedFrameCount;
                state.droppedFrameFlashTimer = 2.0;
            }
        }
        state.lastPlayedSeqFrame = curSeqFrame;
    }

    const ImVec2 curPos = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(curPos, ImVec2(curPos.x + viewW, curPos.y + viewH), kColBgPanel);

    {
        const float imgAreaW = std::max(32.0f, viewW - rOff);
        const float imgAreaH = std::max(32.0f, viewH - rOff);
        const float seqAspect = static_cast<float>(std::max(1, state.project.sequence.width)) /
                                static_cast<float>(std::max(1, state.project.sequence.height));
        float drawW = imgAreaW - Px(26.0f);
        float drawH = drawW / seqAspect;
        if (drawH > imgAreaH - 8.0f) {
            drawH = imgAreaH - 8.0f;
            drawW = drawH * seqAspect;
        }
        if (state.programZoom > 0.01f) {
            drawW = static_cast<float>(state.project.sequence.width) * state.programZoom;
            drawH = static_cast<float>(state.project.sequence.height) * state.programZoom;
        }
        const float ox = curPos.x + rOff + (imgAreaW - drawW) * 0.5f;
        const float oy = curPos.y + rOff + (imgAreaH - drawH) * 0.5f;

        dl->PushClipRect(ImVec2(curPos.x + rOff, curPos.y + rOff), ImVec2(curPos.x + viewW, curPos.y + viewH), true);
        if (hasSeq && !state.showTransparencyGrid) {
            dl->AddRectFilled(ImVec2(ox, oy), ImVec2(ox + drawW, oy + drawH), IM_COL32(0, 0, 0, 255));
        }
        if (hasSeq && state.showTransparencyGrid) {
            const float cell = 10.0f;
            const float visX0 = std::max(ox, curPos.x + rOff);
            const float visX1 = std::min(ox + drawW, curPos.x + viewW);
            const float visY0 = std::max(oy, curPos.y + rOff);
            const float visY1 = std::min(oy + drawH, curPos.y + viewH);
            if (visX1 > visX0 && visY1 > visY0) {
                const int startRi = std::max(0, static_cast<int>(std::floor((visY0 - oy) / cell)));
                const int endRi = std::min(startRi + 512, static_cast<int>(std::ceil((visY1 - oy) / cell)));
                const int startCi = std::max(0, static_cast<int>(std::floor((visX0 - ox) / cell)));
                const int endCi = std::min(startCi + 512, static_cast<int>(std::ceil((visX1 - ox) / cell)));
                for (int ri = startRi; ri < endRi; ++ri) {
                    const float gy0 = std::max(visY0, oy + ri * cell);
                    const float gy1 = std::min(visY1, oy + (ri + 1) * cell);
                    if (gy1 <= gy0) continue;
                    for (int ci = startCi; ci < endCi; ++ci) {
                        const float gx0 = std::max(visX0, ox + ci * cell);
                        const float gx1 = std::min(visX1, ox + (ci + 1) * cell);
                        if (gx1 <= gx0) continue;
                        dl->AddRectFilled(ImVec2(gx0, gy0), ImVec2(gx1, gy1),
                                          ((ri + ci) & 1) ? IM_COL32(40, 40, 42, 255) : kColBgPanel);
                    }
                }
            }
        }
        if (state.trimPreview.active && state.compositePreviewDuringTrim) {
            const float midX = curPos.x + viewW * 0.5f;
            const MediaAsset* lAsset = state.trimPreview.leftAssetId ? state.project.FindAsset(state.trimPreview.leftAssetId) : nullptr;
            const MediaAsset* rAsset = state.trimPreview.rightAssetId ? state.project.FindAsset(state.trimPreview.rightAssetId) : nullptr;
            auto drawHalf = [&](const MediaAsset* a, TickTime mt, int slot, float hx0, float hx1, const char* lbl) {
                const float hw = hx1 - hx0 - 8.0f;
                const float hh = viewH - 28.0f;
                dl->AddRectFilled(ImVec2(hx0 + 4.0f, curPos.y + 4.0f), ImVec2(hx1 - 4.0f, curPos.y + viewH - 4.0f), IM_COL32(0, 0, 0, 255));
                if (a && a->hasVideo) {
                    if (ID3D11ShaderResourceView* tsrv = compositor.CompositeTrimSlotFrame(*a, mt, state.decoderPool, slot, 720)) {
                        const float asp = static_cast<float>(std::max(1, a->width)) / static_cast<float>(std::max(1, a->height));
                        float dw = hw;
                        float dh = dw / asp;
                        if (dh > hh) { dh = hh; dw = dh * asp; }
                        const float px = hx0 + (hx1 - hx0 - dw) * 0.5f;
                        const float py = curPos.y + (viewH - dh) * 0.5f;
                        dl->AddImage(reinterpret_cast<ImTextureID>(tsrv), ImVec2(px, py), ImVec2(px + dw, py + dh));
                    }
                }
                const std::string tag = std::string(lbl) + "  " + FormatTimecode(mt, state.project.sequence.fps);
                dl->AddText(ImVec2(hx0 + 12.0f, curPos.y + viewH - 24.0f), IM_COL32(232, 232, 232, 255), tag.c_str());
            };
            drawHalf(lAsset, state.trimPreview.leftMediaTick, 0, curPos.x, midX - 1.0f, state.trimPreview.leftLabel.c_str());
            drawHalf(rAsset, state.trimPreview.rightMediaTick, 1, midX + 1.0f, curPos.x + viewW, state.trimPreview.rightLabel.c_str());
            dl->AddLine(ImVec2(midX, curPos.y), ImVec2(midX, curPos.y + viewH), IM_COL32(55, 141, 240, 255), 2.0f);
            const char* sign = (state.trimPreview.deltaTicks >= 0) ? "+" : "-";
            const std::string badge = state.trimPreview.modeLabel + "  " + sign +
                                      FormatTimecode(std::llabs(state.trimPreview.deltaTicks), state.project.sequence.fps);
            const ImVec2 bsz = ImGui::CalcTextSize(badge.c_str());
            const ImVec2 bp0(midX - bsz.x * 0.5f - 10.0f, curPos.y + 10.0f);
            const ImVec2 bp1(midX + bsz.x * 0.5f + 10.0f, curPos.y + 14.0f + bsz.y + 4.0f);
            dl->AddRectFilled(bp0, bp1, IM_COL32(16, 16, 18, 230), 4.0f);
            dl->AddRect(bp0, bp1, IM_COL32(55, 141, 240, 255), 4.0f);
            dl->AddText(ImVec2(bp0.x + 10.0f, bp0.y + 4.0f), IM_COL32(245, 245, 245, 255), badge.c_str());
        } else if (hasSeq && srv) {
            dl->AddImage(reinterpret_cast<ImTextureID>(srv), ImVec2(ox, oy), ImVec2(ox + drawW, oy + drawH));
            DrawMotionDirectManipulation(state, dl, ox, oy, drawW, drawH);
            if (state.tool == ToolMode::Type) {
                ImGui::SetCursorScreenPos(ImVec2(ox, oy));
                ImGui::InvisibleButton("##TypeClickZone", ImVec2(std::max(1.0f, drawW), std::max(1.0f, drawH)));
                if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
                if (ImGui::IsItemClicked(0)) {
                    const ImVec2 mp = ImGui::GetIO().MousePos;
                    const double nx = std::clamp<double>((mp.x - ox) / std::max(1.0f, drawW), 0.05, 0.95);
                    const double ny = std::clamp<double>((mp.y - oy) / std::max(1.0f, drawH), 0.05, 0.95);
                    state.history.PushSnapshot(state.project);
                    const EntityId tid = AddTextClip(state.project, state.playhead, "New Text", -1,
                                                     SecondsToTicks(state.prefs.defaultStillDurationSec));
                    if (Clip* tc = state.project.sequence.FindClipById(tid)) {
                        tc->transform.posX.defaultValue = nx;
                        tc->transform.posY.defaultValue = ny;
                    }
                    state.sequenceActive = true;
                    state.SelectSingleClip(tid);
                    state.SetToast("Added Text Layer");
                }
            }
        }
        if (state.showSafeMargins) {
            const ImU32 smCol = IM_COL32(230, 230, 235, 130);
            dl->AddRect(ImVec2(ox + drawW * 0.05f, oy + drawH * 0.05f), ImVec2(ox + drawW * 0.95f, oy + drawH * 0.95f), smCol, 0.0f, 0, 1.0f);
            dl->AddRect(ImVec2(ox + drawW * 0.10f, oy + drawH * 0.10f), ImVec2(ox + drawW * 0.90f, oy + drawH * 0.90f), smCol, 0.0f, 0, 1.0f);
            const float mcx = ox + drawW * 0.5f, mcy = oy + drawH * 0.5f;
            dl->AddLine(ImVec2(mcx - 10.0f, mcy), ImVec2(mcx + 10.0f, mcy), smCol, 1.0f);
            dl->AddLine(ImVec2(mcx, mcy - 10.0f), ImVec2(mcx, mcy + 10.0f), smCol, 1.0f);
        }
        if (state.showProgramGuides) {
            const ImU32 gdCol = IM_COL32(60, 200, 255, 175);
            dl->AddLine(ImVec2(ox + drawW * 0.5f, curPos.y + rOff), ImVec2(ox + drawW * 0.5f, curPos.y + viewH), gdCol, 1.0f);
            dl->AddLine(ImVec2(curPos.x + rOff, oy + drawH * 0.5f), ImVec2(curPos.x + viewW, oy + drawH * 0.5f), gdCol, 1.0f);
        }
        dl->PopClipRect();

        if (state.showProgramRulers) {
            dl->AddRectFilled(curPos, ImVec2(curPos.x + viewW, curPos.y + rOff), kColBgHeader);
            dl->AddRectFilled(curPos, ImVec2(curPos.x + rOff, curPos.y + viewH), kColBgHeader);
            dl->AddLine(ImVec2(curPos.x, curPos.y + rOff), ImVec2(curPos.x + viewW, curPos.y + rOff), kColBorder);
            dl->AddLine(ImVec2(curPos.x + rOff, curPos.y), ImVec2(curPos.x + rOff, curPos.y + viewH), kColBorder);
            for (float rx = rOff; rx < viewW; rx += 50.0f) {
                dl->AddLine(ImVec2(curPos.x + rx, curPos.y + rOff - 6.0f), ImVec2(curPos.x + rx, curPos.y + rOff), kColTextMuted);
            }
            for (float ry = rOff; ry < viewH; ry += 50.0f) {
                dl->AddLine(ImVec2(curPos.x + rOff - 6.0f, curPos.y + ry), ImVec2(curPos.x + rOff, curPos.y + ry), kColTextMuted);
            }
        }
    }

    // Row 1: timecode, dropped-frame dot, zoom | resolution, settings, duration
    const float panelX1 = curPos.x + viewW;
    const float row1Y = std::round(curPos.y + avail.y - Px(41.0f));
    const float row2Y = std::round(curPos.y + avail.y - Px(17.0f));
    const float comboY = row1Y - Px(11.0f);
    const std::string tcStr = FormatTimecode(state.playhead, state.project.sequence.fps);
    const ImVec2 tcSz = DrawTextAt(dl, state.boldFont, kFontTc, curPos.x + Px(20.0f), row1Y, kColAccentBright, tcStr.c_str());
    const float dotX = curPos.x + Px(20.0f) + tcSz.x + Px(34.0f);
    if (state.showDroppedFrameIndicator) {
        const bool hasDrops = (state.droppedFrameCount > 0 || state.droppedFrameFlashTimer > 0.0);
        dl->AddCircleFilled(ImVec2(dotX, row1Y), Px(4.0f), hasDrops ? IM_COL32(235, 196, 48, 255) : IM_COL32(53, 187, 139, 255), 16);
        ImGui::SetCursorScreenPos(ImVec2(dotX - 8.0f, row1Y - 8.0f));
        ImGui::InvisibleButton("##dfi", ImVec2(16.0f, 16.0f));
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Dropped Frame Indicator\nFrames dropped during playback: %d", state.droppedFrameCount);
        }
    }

    ImGui::SetCursorScreenPos(ImVec2(dotX + Px(21.0f), comboY));
    const char* zoomLabels[] = { "Fit", "10%", "25%", "50%", "75%", "100%", "150%", "200%", "400%" };
    const float zoomVals[] = { 0.0f, 0.10f, 0.25f, 0.50f, 0.75f, 1.0f, 1.5f, 2.0f, 4.0f };
    int zIdx = 0;
    for (int i = 0; i < 9; ++i) { if (std::fabs(state.programZoom - zoomVals[i]) < 0.01f) zIdx = i; }
    if (icons::DrawStudioCombo("##Zoom", &zIdx, zoomLabels, 9, Px(75.0f))) state.programZoom = zoomVals[zIdx];

    // Row 2: customizable transport, centred on Play
    struct TransportBtnDef { const char* tip; UiIcon icon; };
    static const TransportBtnDef kAllProgBtns[] = {
        { "Mark In (I)", UiIcon::MarkIn },
        { "Mark Out (O)", UiIcon::MarkOut },
        { "Global FX Mute", UiIcon::GlobalFxMute },
        { "Step Back (Left)", UiIcon::StepBack },
        { "Play / Pause (Space)", UiIcon::Play },
        { "Step Forward (Right)", UiIcon::StepForward },
        { "Toggle Audio Mute", UiIcon::Speaker },
        { "Add Marker (M)", UiIcon::AddMarker },
        { "Export Frame (BMP)", UiIcon::Snapshot },
        { "Loop Playback", UiIcon::Loop },
        { "Safe Margins", UiIcon::SplitView },
        { "Show Rulers", UiIcon::Rulers },
        { "Show Guides", UiIcon::Guides },
    };
    constexpr int kProgBtnCount = static_cast<int>(sizeof(kAllProgBtns) / sizeof(kAllProgBtns[0]));
    if (state.showTransportControls) {
        std::vector<float> offs;
        float x = 0.0f, playX = -1.0f;
        int prev = -1;
        for (int id : state.progTransportButtons) {
            if (prev == 5 && id == 6) x += Px(16.0f); // small gap between transport and audio
            if (id == 4) playX = x;
            offs.push_back(x);
            x += Px(32.0f);
            prev = id;
        }
        const float anchor = (playX >= 0.0f) ? playX : std::max(0.0f, x - Px(32.0f)) * 0.5f;
        const float centerX = curPos.x + viewW * 0.5f;
        const TickTime frame = FrameDurationTicks(state.project.sequence.fps);
        for (size_t i = 0; i < offs.size(); ++i) {
            const int bid = state.progTransportButtons[i];
            if (bid < 0 || bid >= kProgBtnCount) continue;
            bool active = false;
            UiIcon icon = kAllProgBtns[bid].icon;
            switch (bid) {
            case 0: active = state.project.sequence.inPoint >= 0; break;
            case 1: active = state.project.sequence.outPoint >= 0; break;
            case 2: active = state.globalFxMute; break;
            case 4: if (state.playing) icon = UiIcon::Pause; break;
            case 6: if (state.masterMuted) icon = UiIcon::AudioMute; break;
            case 9: active = state.loopPlayback; break;
            case 10: active = state.showSafeMargins; break;
            case 11: active = state.showProgramRulers; break;
            case 12: active = state.showProgramGuides; break;
            default: break;
            }
            char idBuf[24];
            std::snprintf(idBuf, sizeof(idBuf), "##ptb%d", bid);
            if (!MonitorButton(state, idBuf, icon, centerX + offs[i] - anchor, row2Y, kAllProgBtns[bid].tip, active)) continue;
            switch (bid) {
            case 0: state.project.sequence.inPoint = state.playhead; break;
            case 1: state.project.sequence.outPoint = state.playhead; break;
            case 2: state.globalFxMute = !state.globalFxMute; break;
            case 3: state.playing = false; state.audioEngine.Pause(); state.SeekTo(state.playhead - frame); break;
            case 4: state.TogglePlay(); break;
            case 5: state.playing = false; state.audioEngine.Pause(); state.SeekTo(state.playhead + frame); break;
            case 6: state.masterMuted = !state.masterMuted; break;
            case 7: state.history.PushSnapshot(state.project); AddOrToggleMarker(state.project, state.playhead); break;
            case 8: state.requestSnapshot = true; break;
            case 9: state.loopPlayback = !state.loopPlayback; break;
            case 10: state.showSafeMargins = !state.showSafeMargins; break;
            case 11: state.showProgramRulers = !state.showProgramRulers; break;
            case 12: state.showProgramGuides = !state.showProgramGuides; break;
            default: break;
            }
        }
    }

    const std::string durStr = FormatTimecode(state.project.sequence.Duration(), state.project.sequence.fps);
    const ImVec2 durSz = DrawTextAt(dl, state.boldFont, kFontTc, panelX1 - Px(33.0f), row1Y, kColTextDim, durStr.c_str(), 1.0f);
    const float wrenchX = panelX1 - Px(33.0f) - durSz.x - Px(21.0f);
    ImGui::SetCursorScreenPos(ImVec2(wrenchX - Px(21.0f) - Px(65.0f), comboY));
    int resIdx = (state.playbackDownsample == 1) ? 0 : (state.playbackDownsample == 2 ? 1 : 2);
    const char* resNames[] = { "Full", "1/2", "1/4" };
    if (icons::DrawStudioCombo("##Res", &resIdx, resNames, 3, Px(65.0f))) {
        state.playbackDownsample = (resIdx == 0) ? 1 : (resIdx == 1 ? 2 : 4);
    }
    if (MonitorButton(state, "##wr", UiIcon::Wrench, wrenchX, row1Y, "Program Monitor Settings", false, false, 16.0f) || state.openProgramPanelMenu) {
        state.openProgramPanelMenu = false;
        ImGui::OpenPopup("##ProgWrenchMenu");
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
    if (ImGui::BeginPopup("##ProgWrenchMenu")) {
        bool compVideo = true;
        ImGui::MenuItem("Composite Video", nullptr, &compVideo);
        ImGui::MenuItem("Motion Direct Manipulation", nullptr, &state.showMotionOverlay);
        ImGui::MenuItem("Loop", nullptr, &state.loopPlayback);
        ImGui::MenuItem("Show Transport Controls", nullptr, &state.showTransportControls);
        ImGui::MenuItem("Show Dropped Frame Indicator", nullptr, &state.showDroppedFrameIndicator);
        ImGui::Separator();
        ImGui::MenuItem("Safe Margins", nullptr, &state.showSafeMargins);
        ImGui::MenuItem("Transparency Grid", nullptr, &state.showTransparencyGrid);
        ImGui::MenuItem("Global FX Mute", nullptr, &state.globalFxMute);
        ImGui::MenuItem("Show Rulers", nullptr, &state.showProgramRulers);
        ImGui::MenuItem("Show Guides", nullptr, &state.showProgramGuides);
        ImGui::Separator();
        if (ImGui::BeginMenu("Playback Resolution")) {
            if (ImGui::MenuItem("Full", nullptr, state.playbackDownsample == 1)) state.playbackDownsample = 1;
            if (ImGui::MenuItem("1/2", nullptr, state.playbackDownsample == 2)) state.playbackDownsample = 2;
            if (ImGui::MenuItem("1/4", nullptr, state.playbackDownsample == 4)) state.playbackDownsample = 4;
            ImGui::EndMenu();
        }
        ImGui::MenuItem("High Quality Playback", nullptr, &state.highQualityPlayback);
        ImGui::EndPopup();
    }

    static std::vector<int> s_btnBackup;
    if (MonitorButton(state, "##pplus", UiIcon::Plus, panelX1 - Px(32.0f), row2Y, "Button Editor", false, false, 15.0f)) {
        s_btnBackup = state.progTransportButtons;
        ImGui::OpenPopup("##ButtonEditorPopup");
    }
    if (ImGui::BeginPopup("##ButtonEditorPopup")) {
        ImGui::TextUnformatted("Button Editor");
        ImGui::Separator();
        for (int i = 0; i < kProgBtnCount; ++i) {
            if (i % 4 != 0) ImGui::SameLine(0.0f, 4.0f);
            auto it = std::find(state.progTransportButtons.begin(), state.progTransportButtons.end(), i);
            const bool active = (it != state.progTransportButtons.end());
            char pid[24];
            std::snprintf(pid, sizeof(pid), "##be%d", i);
            const ImVec2 bp0 = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton(pid, ImVec2(32.0f, 28.0f))) {
                if (active) state.progTransportButtons.erase(it);
                else state.progTransportButtons.push_back(i);
            }
            const bool hov = ImGui::IsItemHovered();
            ImDrawList* pdl = ImGui::GetWindowDrawList();
            pdl->AddRectFilled(bp0, ImVec2(bp0.x + 32.0f, bp0.y + 28.0f),
                               active ? IM_COL32(6, 108, 231, 90) : (hov ? kColBgHover : kColBgElevated), 3.0f);
            pdl->AddRect(bp0, ImVec2(bp0.x + 32.0f, bp0.y + 28.0f), active ? kColAccentBright : kColBorder, 3.0f);
            DrawUiIcon(pdl, state.assets, kAllProgBtns[i].icon, ImVec2(bp0.x + 16.0f, bp0.y + 14.0f), 16.0f, active ? IM_COL32_WHITE : kColText);
            if (hov) ImGui::SetTooltip("%s", kAllProgBtns[i].tip);
        }
        ImGui::Separator();
        if (ImGui::Button("Reset Layout")) state.progTransportButtons = { 11, 2, 3, 4, 5, 6, 12 };
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.024f, 0.424f, 0.906f, 1.0f));
        if (ImGui::Button("OK", ImVec2(48.0f, 0.0f))) ImGui::CloseCurrentPopup();
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(56.0f, 0.0f))) {
            state.progTransportButtons = s_btnBackup;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();


    ImGui::End();
    ImGui::PopStyleVar();
}

void DrawSourceMonitorView(AppState& state, GpuCompositor& compositor) {
    static bool s_srcVisible = true;
    const MediaAsset* asset = (state.sourceAssetId != 0) ? state.project.FindAsset(state.sourceAssetId) : nullptr;
    const std::string srcTitle = std::string("Source: ") + (asset ? asset->name : "(no clips)") + "###Source";
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    s_srcVisible = ImGui::Begin(srcTitle.c_str(), nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    if (!s_srcVisible) {
        ImGui::End();
        ImGui::PopStyleVar();
        return;
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float barH = Px(86.0f);
    const float viewH = std::max(40.0f, avail.y - barH);
    const float viewW = std::max(40.0f, avail.x);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, ImVec2(p0.x + viewW, p0.y + viewH), kColBgPanel);

    if (asset) {
        if (asset->hasVideo) {
            if (ID3D11ShaderResourceView* srv = compositor.CompositeSingleAssetFrame(*asset, state.sourcePlayhead, state.decoderPool, 720)) {
                const float aspect = static_cast<float>(std::max(1, asset->width)) / static_cast<float>(std::max(1, asset->height));
                float dw = viewW - Px(26.0f);
                float dh = dw / aspect;
                if (dh > viewH - 8.0f) { dh = viewH - 8.0f; dw = dh * aspect; }
                const float ox = p0.x + (viewW - dw) * 0.5f;
                const float oy = p0.y + (viewH - dh) * 0.5f;
                dl->AddRectFilled(ImVec2(ox, oy), ImVec2(ox + dw, oy + dh), IM_COL32(0, 0, 0, 255));
                dl->AddImage(reinterpret_cast<ImTextureID>(srv), ImVec2(ox, oy), ImVec2(ox + dw, oy + dh));
            }
        } else {
            dl->AddText(ImVec2(p0.x + 14.0f, p0.y + viewH * 0.45f), kColTextDim, "Audio-only clip");
        }
    }

    const Rational fps = asset ? asset->fps : state.project.sequence.fps;
    const TickTime dur = asset ? asset->duration : 0;
    const bool dim = (asset == nullptr);
    const float x1 = p0.x + viewW;
    const float bottom = p0.y + avail.y;

    // ---------- Row 1: timecode, page, drag handles | resolution, duration ----------
    const float row1Y = std::round(bottom - Px(71.0f));
    const float comboY = row1Y - Px(11.0f);
    const ImVec2 tcSz = DrawTextAt(dl, state.boldFont, kFontTc, p0.x + Px(20.0f), row1Y, dim ? kColDisabled : kColAccentBright,
                                   FormatTimecode(asset ? state.sourcePlayhead : 0, fps).c_str());
    DrawTextAt(dl, state.boldFont, kFontTc, x1 - Px(33.0f), row1Y, dim ? kColDisabled : kColTextDim, FormatTimecode(dur, fps).c_str(), 1.0f);

    static int s_pageIdx = 0;
    static int s_srcResIdx = 1;
    const char* pages[] = { "Page 1", "Page 2" };
    const char* sres[] = { "Full", "1/2", "1/4" };
    const float resX = x1 - Px(33.0f) - tcSz.x - Px(40.0f) - Px(68.0f);
    float cx = p0.x + Px(20.0f) + tcSz.x + Px(31.0f);
    if (cx + Px(108.0f) < resX) {
        if (MonitorButton(state, "##pgPrev", UiIcon::PrevPage, cx, row1Y, "Previous Page", false, dim, 12.0f)) s_pageIdx = std::max(0, s_pageIdx - 1);
        ImGui::SetCursorScreenPos(ImVec2(cx + Px(16.0f), comboY));
        icons::DrawStudioCombo("##srcPage", &s_pageIdx, pages, 2, Px(76.0f), dim);
        cx += Px(108.0f);
        if (MonitorButton(state, "##pgNext", UiIcon::NextPage, cx, row1Y, "Next Page", false, dim, 12.0f)) s_pageIdx = std::min(1, s_pageIdx + 1);
        cx += Px(48.0f);
    }
    if (cx + Px(80.0f) < resX) {
        const struct { const char* id; UiIcon icon; } kDrags[] = {
            { "##dragV", UiIcon::FilmStrip }, { "##dragA", UiIcon::Waveform }, { "##dragAV", UiIcon::VideoAndAudio },
        };
        for (const auto& d : kDrags) {
            MonitorButton(state, d.id, d.icon, cx, row1Y, "Drag Clip to Timeline", false, dim);
            if (asset && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
                const EntityId payload = asset->id;
                ImGui::SetDragDropPayload("KINETIK_ASSET", &payload, sizeof(payload));
                ImGui::TextUnformatted(asset->name.c_str());
                ImGui::EndDragDropSource();
            }
            cx += Px(32.0f);
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(resX, comboY));
    icons::DrawStudioCombo("##srcRes", &s_srcResIdx, sres, 3, Px(68.0f), dim);

    // ---------- Row 2: scrub rail ----------
    const float railY = std::round(bottom - Px(35.0f));
    const float railX0 = p0.x + Px(12.0f);
    const float railX1 = x1 - Px(12.0f);
    dl->AddRectFilled(ImVec2(railX0, railY - 6.0f), ImVec2(railX1, railY + 6.0f), asset ? kColRailThumb : kColRailGroove);
    const ImU32 ringCol = dim ? IM_COL32(96, 96, 96, 255) : IM_COL32(184, 184, 184, 255);
    icons::DrawRailHandle(dl, ImVec2(railX0 + 6.0f, railY), false, ringCol);
    icons::DrawRailHandle(dl, ImVec2(railX1 - 6.0f, railY), false, ringCol);
    if (asset) {
        const float sx0 = railX0 + 14.0f, sx1 = railX1 - 14.0f;
        const float maxSec = static_cast<float>(std::max(0.1, TicksToSeconds(asset->duration)));
        const float frac = std::clamp(static_cast<float>(TicksToSeconds(state.sourcePlayhead)) / maxSec, 0.0f, 1.0f);
        const float knobX = std::round(sx0 + (sx1 - sx0) * frac);
        dl->AddRectFilled(ImVec2(knobX - 4.0f, railY - 8.0f), ImVec2(knobX + 5.0f, railY + 1.0f), kColPlayhead, 2.0f);
        dl->AddRectFilled(ImVec2(knobX, railY), ImVec2(knobX + 1.0f, railY + 7.0f), kColPlayhead);
        ImGui::SetCursorScreenPos(ImVec2(railX0, railY - 8.0f));
        ImGui::InvisibleButton("##srcScrub", ImVec2(std::max(20.0f, railX1 - railX0), 16.0f));
        if (ImGui::IsItemActive()) {
            const float nf = std::clamp((ImGui::GetIO().MousePos.x - sx0) / std::max(1.0f, sx1 - sx0), 0.0f, 1.0f);
            state.sourcePlayhead = SecondsToTicks(nf * maxSec);
        }
    }

    // ---------- Row 3: transport, centred on Play ----------
    const float row3Y = std::round(bottom - Px(17.0f));
    const float mid = p0.x + viewW * 0.5f;
    auto btn = [&](const char* id, UiIcon icon, float off, const char* tip, bool active = false) {
        const float bx = mid + Px(off);
        if (bx < p0.x + Px(12.0f) || bx > x1 - Px(50.0f)) return false; // narrow panel: drop outer buttons
        return MonitorButton(state, id, icon, bx, row3Y, tip, active, dim);
    };
    if (btn("##srv", UiIcon::SearchInSource, -207.0f, "Reveal in Project")) { state.selectedAssetId = asset->id; ImGui::SetWindowFocus("###Project"); }
    btn("##smk", UiIcon::AddMarker, -175.0f, "Add Marker");
    if (btn("##smi", UiIcon::MarkIn, -142.0f, "Mark Source In (I)", asset && state.sourceIn >= 0)) state.sourceIn = state.sourcePlayhead;
    if (btn("##smo", UiIcon::MarkOut, -113.0f, "Mark Source Out (O)", asset && state.sourceOut >= 0)) state.sourceOut = state.sourcePlayhead;
    if (btn("##sgi", UiIcon::GotoIn, -62.0f, "Go to In")) state.sourcePlayhead = std::max<TickTime>(0, state.sourceIn);
    if (btn("##ssb", UiIcon::StepBack, -31.0f, "Step Back")) state.sourcePlayhead = std::max<TickTime>(0, state.sourcePlayhead - FrameDurationTicks(asset->fps));
    btn("##spl", UiIcon::Play, 0.0f, "Play");
    if (btn("##ssf", UiIcon::StepForward, 32.0f, "Step Forward")) state.sourcePlayhead = std::min(asset->duration, state.sourcePlayhead + FrameDurationTicks(asset->fps));
    if (btn("##sgo", UiIcon::GotoOut, 65.0f, "Go to Out")) state.sourcePlayhead = (state.sourceOut >= 0) ? state.sourceOut : asset->duration;
    if (btn("##sins", UiIcon::Insert, 113.0f, "Insert to Timeline")) {
        const TickTime sIn = (state.sourceIn >= 0) ? state.sourceIn : 0;
        const TickTime sDur = (state.sourceOut > sIn) ? (state.sourceOut - sIn) : -1;
        state.history.PushSnapshot(state.project);
        const EntityId cid = AppendAssetToTimeline(state.project, asset->id, state.playhead, -1, -1, sIn, sDur);
        state.SelectClipsWithLink(cid);
        state.MarkAudioDirty();
        state.SetToast("Inserted " + asset->name);
    }
    btn("##sovr", UiIcon::Overwrite, 145.0f, "Overwrite to Timeline");
    btn("##scam", UiIcon::Snapshot, 177.0f, "Export Frame");
    if (btn("##sprx", UiIcon::ProxyToggle, 209.0f, "Toggle Proxies")) state.SetToast("Proxies aren't available in Kinetik yet", 2.0);
    if (btn("##sspk", state.masterMuted ? UiIcon::AudioMute : UiIcon::Speaker, 240.0f, "Toggle Audio Mute")) state.masterMuted = !state.masterMuted;
    MonitorButton(state, "##splus", UiIcon::Plus, x1 - Px(31.0f), row3Y, "Button Editor", false, dim, 15.0f);

    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace kinetik::ui

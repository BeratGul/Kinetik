#include "ui/monitor_view.h"
#include "ui/icons.h"
#include "ui/theme.h"

#include <imgui.h>
#include <algorithm>
#include <cmath>

namespace kinetik::ui {

namespace {

bool DrawVecButton(const UiAssets& assets, const char* id, float w, float h, const char* tip, bool active,
                   UiIcon pIcon, void (*drawFn)(ImDrawList*, ImVec2, float, ImU32))
{
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (active) dl->AddRectFilled(p0, ImVec2(p0.x + w, p0.y + h), IM_COL32(6, 108, 231, 90), 3.0f);
    else if (hovered) dl->AddRectFilled(p0, ImVec2(p0.x + w, p0.y + h), kColBgHover, 3.0f);
    const ImU32 col = active ? kColAccentBright : (hovered ? kColTextBright : kColText);
    const ImVec2 c(p0.x + w * 0.5f, p0.y + h * 0.5f);
    if (!DrawUiIcon(dl, assets, pIcon, c, std::min(w, h) * 0.78f, col)) {
        drawFn(dl, c, std::min(w, h) * 0.30f, col);
    }
    if (hovered && tip) ImGui::SetTooltip("%s", tip);
    return clicked;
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
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 4.0f));
    const bool hasSeq = (state.sequenceActive || state.HasAnyClips());
    const std::string progTitle = std::string("  Program: ") + (hasSeq ? state.project.sequence.name : "(no sequences)") + "      ###Program";
    ImGui::Begin(progTitle.c_str(), nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float barH = 38.0f;
    const float viewH = std::max(48.0f, avail.y - barH - 4.0f);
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
        float drawW = imgAreaW - 8.0f;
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
                                          ((ri + ci) & 1) ? IM_COL32(40, 40, 42, 255) : IM_COL32(29, 29, 29, 255));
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

    // Bottom Program Monitor Control Bar (explicit Y centerline alignment)
    const float barTopY = curPos.y + viewH + 8.0f;
    const float barBtnH = 22.0f;
    const float textOffY = std::max(0.0f, (barBtnH - ImGui::GetFontSize()) * 0.5f);
    const std::string tcStr = FormatTimecode(state.playhead, state.project.sequence.fps);
    const ImVec2 tcSz = ImGui::CalcTextSize(tcStr.c_str());
    ImGui::SetCursorScreenPos(ImVec2(curPos.x + 6.0f, barTopY + textOffY));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.216f, 0.580f, 1.0f, 1.0f));
    ImGui::TextUnformatted(tcStr.c_str());
    ImGui::PopStyleColor();

    // Green/yellow Dropped Frame Indicator dot beside timecode
    if (state.showDroppedFrameIndicator) {
        const ImVec2 dotC(curPos.x + 6.0f + tcSz.x + 14.0f, barTopY + barBtnH * 0.5f);
        const bool hasDrops = (state.droppedFrameCount > 0 || state.droppedFrameFlashTimer > 0.0);
        dl->AddCircleFilled(dotC, 3.2f, hasDrops ? IM_COL32(235, 196, 48, 255) : IM_COL32(62, 196, 98, 255));
        ImGui::SetCursorScreenPos(ImVec2(dotC.x - 7.0f, dotC.y - 7.0f));
        ImGui::InvisibleButton("##dfi", ImVec2(14.0f, 14.0f));
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Dropped Frame Indicator\nFrames dropped during playback: %d", state.droppedFrameCount);
        }
    }

    ImGui::SetCursorScreenPos(ImVec2(curPos.x + 6.0f + tcSz.x + 28.0f, barTopY + 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::SetNextItemWidth(62.0f);
    const char* zoomLabels[] = { "Fit", "10%", "25%", "50%", "75%", "100%", "150%", "200%", "400%" };
    const float zoomVals[] = { 0.0f, 0.10f, 0.25f, 0.50f, 0.75f, 1.0f, 1.5f, 2.0f, 4.0f };
    int zIdx = 0;
    for (int i = 0; i < 9; ++i) { if (std::fabs(state.programZoom - zoomVals[i]) < 0.01f) zIdx = i; }
    if (ImGui::Combo("##Zoom", &zIdx, zoomLabels, 9)) state.programZoom = zoomVals[zIdx];
    ImGui::PopStyleVar();

    // Customizable transport vector buttons
    struct TransportBtnDef { int id; const char* tip; float w; UiIcon icon; };
    static const TransportBtnDef kAllProgBtns[] = {
        { 0,  "Mark In (I)",          24.0f, UiIcon::MarkIn },
        { 1,  "Mark Out (O)",         24.0f, UiIcon::MarkOut },
        { 2,  "Global FX Mute",       22.0f, UiIcon::GlobalFxMute },
        { 3,  "Step Back (Left)",     24.0f, UiIcon::StepBack },
        { 4,  "Play / Pause (Space)", 26.0f, UiIcon::Play },
        { 5,  "Step Forward (Right)", 24.0f, UiIcon::StepForward },
        { 6,  "Toggle Audio Mute",    22.0f, UiIcon::Speaker },
        { 7,  "Add Marker (M)",       22.0f, UiIcon::AddMarker },
        { 8,  "Export Frame (BMP)",   22.0f, UiIcon::Snapshot },
        { 9,  "Loop Playback",        22.0f, UiIcon::Loop },
        { 10, "Safe Margins",         22.0f, UiIcon::SplitView },
    };
    auto drawTransportBtn = [&](int btnId, const char* idPrefix, float bw) -> bool {
        switch (btnId) {
        case 0: return DrawVecButton(state.assets, idPrefix, bw, barBtnH, "Mark In (I)", state.project.sequence.inPoint >= 0, UiIcon::MarkIn, icons::DrawMarkIn);
        case 1: return DrawVecButton(state.assets, idPrefix, bw, barBtnH, "Mark Out (O)", state.project.sequence.outPoint >= 0, UiIcon::MarkOut, icons::DrawMarkOut);
        case 2: return DrawVecButton(state.assets, idPrefix, bw, barBtnH, "Global FX Mute", state.globalFxMute, UiIcon::GlobalFxMute, icons::DrawFxMuteIcon);
        case 3: return DrawVecButton(state.assets, idPrefix, bw, barBtnH, "Step Back (Left)", false, UiIcon::StepBack, icons::DrawStepBack);
        case 4: return DrawVecButton(state.assets, idPrefix, bw, barBtnH, "Play / Pause (Space)", state.playing,
                                     state.playing ? UiIcon::Pause : UiIcon::Play,
                                     state.playing ? icons::DrawPause : icons::DrawPlay);
        case 5: return DrawVecButton(state.assets, idPrefix, bw, barBtnH, "Step Forward (Right)", false, UiIcon::StepForward, icons::DrawStepForward);
        case 6: return DrawVecButton(state.assets, idPrefix, bw, barBtnH, "Toggle Audio Mute", state.masterMuted,
                                     state.masterMuted ? UiIcon::AudioMute : UiIcon::Speaker,
                                     [](ImDrawList* d, ImVec2 c, float r, ImU32 col) { icons::DrawSpeaker(d, c, r, col, false); });
        case 7: return DrawVecButton(state.assets, idPrefix, bw, barBtnH, "Add Marker (M)", false, UiIcon::AddMarker, icons::DrawMarker);
        case 8: return DrawVecButton(state.assets, idPrefix, bw, barBtnH, "Export Frame (BMP)", false, UiIcon::Snapshot, icons::DrawCamera);
        case 9: return DrawVecButton(state.assets, idPrefix, bw, barBtnH, "Loop Playback", state.loopPlayback, UiIcon::Loop, icons::DrawResetArrow);
        case 10: return DrawVecButton(state.assets, idPrefix, bw, barBtnH, "Safe Margins", state.showSafeMargins, UiIcon::SplitView, icons::DrawGridView);
        default: return false;
        }
    };

    float transportW = 0.0f;
    for (int id : state.progTransportButtons) {
        if (id >= 0 && id < 11) transportW += kAllProgBtns[id].w + 2.0f;
    }
    const float centerX = curPos.x + std::max(tcSz.x + 92.0f, (viewW - transportW) * 0.5f);
    if (state.showTransportControls) {
        ImGui::SetCursorScreenPos(ImVec2(centerX, barTopY));
        for (size_t i = 0; i < state.progTransportButtons.size(); ++i) {
            const int bid = state.progTransportButtons[i];
            if (bid < 0 || bid >= 11) continue;
            if (i > 0) ImGui::SameLine(0.0f, 2.0f);
            char idBuf[24];
            std::snprintf(idBuf, sizeof(idBuf), "##ptb%d", bid);
            if (drawTransportBtn(bid, idBuf, kAllProgBtns[bid].w)) {
                switch (bid) {
                case 0: state.project.sequence.inPoint = state.playhead; break;
                case 1: state.project.sequence.outPoint = state.playhead; break;
                case 2: state.globalFxMute = !state.globalFxMute; break;
                case 3: state.playing = false; state.audioEngine.Pause(); state.SeekTo(state.playhead - FrameDurationTicks(state.project.sequence.fps)); break;
                case 4: state.TogglePlay(); break;
                case 5: state.playing = false; state.audioEngine.Pause(); state.SeekTo(state.playhead + FrameDurationTicks(state.project.sequence.fps)); break;
                case 6: state.masterMuted = !state.masterMuted; break;
                case 7: state.history.PushSnapshot(state.project); AddOrToggleMarker(state.project, state.playhead); break;
                case 8: state.requestSnapshot = true; break;
                case 9: state.loopPlayback = !state.loopPlayback; break;
                case 10: state.showSafeMargins = !state.showSafeMargins; break;
                default: break;
                }
            }
        }
    }

    // Right side: Bordered Full v + Wrench + sequence duration + '+' Button Editor
    const std::string durStr = FormatTimecode(state.project.sequence.Duration(), state.project.sequence.fps);
    const ImVec2 durSz = ImGui::CalcTextSize(durStr.c_str());
    const float rightClusterW = 56.0f + 4.0f + 22.0f + 6.0f + durSz.x + 28.0f;
    const float rightClusterX = curPos.x + std::max(viewW - rightClusterW, (centerX - curPos.x) + transportW + 10.0f);
    ImGui::SetCursorScreenPos(ImVec2(rightClusterX, barTopY + 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::SetNextItemWidth(56.0f);
    int resIdx = (state.playbackDownsample == 1) ? 0 : (state.playbackDownsample == 2 ? 1 : 2);
    const char* resNames[] = { "Full", "1/2", "1/4" };
    if (ImGui::Combo("##Res", &resIdx, resNames, 3)) {
        state.playbackDownsample = (resIdx == 0) ? 1 : (resIdx == 1 ? 2 : 4);
    }
    ImGui::PopStyleVar();
    ImGui::SetCursorScreenPos(ImVec2(rightClusterX + 60.0f, barTopY));
    if (DrawVecButton(state.assets, "##wr", 22.0f, barBtnH, "Program Monitor Settings", false, UiIcon::Wrench, icons::DrawWrench)) {
        ImGui::OpenPopup("##ProgWrenchMenu");
    }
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

    ImGui::SetCursorScreenPos(ImVec2(rightClusterX + 87.0f, barTopY + textOffY));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.910f, 0.910f, 0.910f, 1.0f));
    ImGui::TextUnformatted(durStr.c_str());
    ImGui::PopStyleColor();

    static std::vector<int> s_btnBackup;
    ImGui::SetCursorScreenPos(ImVec2(curPos.x + viewW - 24.0f, barTopY));
    if (DrawVecButton(state.assets, "##pplus", 20.0f, barBtnH, "Button Editor", false, UiIcon::Plus, icons::DrawPlusIcon)) {
        s_btnBackup = state.progTransportButtons;
        ImGui::OpenPopup("##ButtonEditorPopup");
    }
    if (ImGui::BeginPopup("##ButtonEditorPopup")) {
        ImGui::TextUnformatted("Button Editor");
        ImGui::Separator();
        for (int i = 0; i < 11; ++i) {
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
            if (!DrawUiIcon(pdl, state.assets, kAllProgBtns[i].icon, ImVec2(bp0.x + 16.0f, bp0.y + 14.0f), 16.0f, active ? IM_COL32_WHITE : kColText)) {
                const ImVec2 bc(bp0.x + 16.0f, bp0.y + 14.0f);
                const ImU32 bcol = active ? IM_COL32_WHITE : kColText;
                switch (i) {
                case 0: icons::DrawMarkIn(pdl, bc, 5.5f, bcol); break;
                case 1: icons::DrawMarkOut(pdl, bc, 5.5f, bcol); break;
                case 2: icons::DrawFxMuteIcon(pdl, bc, 5.5f, bcol); break;
                case 3: icons::DrawStepBack(pdl, bc, 5.5f, bcol); break;
                case 4: icons::DrawPlay(pdl, bc, 5.5f, bcol); break;
                case 5: icons::DrawStepForward(pdl, bc, 5.5f, bcol); break;
                case 6: icons::DrawSpeaker(pdl, bc, 5.5f, bcol, state.masterMuted); break;
                case 7: icons::DrawMarker(pdl, bc, 5.5f, bcol); break;
                case 8: icons::DrawCamera(pdl, bc, 5.5f, bcol); break;
                case 9: icons::DrawLoop(pdl, bc, 5.5f, bcol); break;
                default: icons::DrawSplitViewIcon(pdl, bc, 5.5f, bcol); break;
                }
            }
            if (hov) ImGui::SetTooltip("%s", kAllProgBtns[i].tip);
        }
        ImGui::Separator();
        if (ImGui::Button("Reset Layout")) state.progTransportButtons = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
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

    if (ImGui::IsWindowFocused()) {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        icons::DrawFocusBorder(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y));
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

void DrawSourceMonitorView(AppState& state, GpuCompositor& compositor) {
    static bool s_srcVisible = true;
    const MediaAsset* asset = (state.sourceAssetId != 0) ? state.project.FindAsset(state.sourceAssetId) : nullptr;
    const std::string srcTitle = std::string("  Source: ") + (asset ? asset->name : "(no clips)") + (s_srcVisible ? "      " : "  ") + "###Source";
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 4.0f));
    s_srcVisible = ImGui::Begin(srcTitle.c_str(), nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    if (!s_srcVisible) {
        ImGui::End();
        ImGui::PopStyleVar();
        return;
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float barH = 68.0f;
    const float viewH = std::max(40.0f, avail.y - barH);
    const float viewW = std::max(40.0f, avail.x);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, ImVec2(p0.x + viewW, p0.y + viewH), kColBgPanel);

    if (asset) {
        if (asset->hasVideo) {
            if (ID3D11ShaderResourceView* srv = compositor.CompositeSingleAssetFrame(*asset, state.sourcePlayhead, state.decoderPool, 720)) {
                const float aspect = static_cast<float>(std::max(1, asset->width)) / static_cast<float>(std::max(1, asset->height));
                float dw = viewW - 8.0f;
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

    // ---------- Row 1: TC left, centered Page 1 v + 1/2 v, Duration right ----------
    const Rational fps = asset ? asset->fps : state.project.sequence.fps;
    const TickTime dur = asset ? asset->duration : 0;
    const ImVec4 tcCol = asset ? ImVec4(0.216f, 0.580f, 1.0f, 1.0f) : ImVec4(0.72f, 0.72f, 0.72f, 1.0f);
    ImGui::SetCursorScreenPos(ImVec2(p0.x + 2.0f, p0.y + viewH + 7.0f));
    ImGui::TextColored(tcCol, "%s", FormatTimecode(asset ? state.sourcePlayhead : 0, fps).c_str());

    static int s_pageIdx = 0;
    static int s_srcResIdx = 1;
    const char* pages[] = { "Page 1", "Page 2" };
    const char* sres[] = { "Full", "1/2", "1/4" };
    const float midControlsW = 72.0f + 8.0f + 50.0f;
    const float midStartX = p0.x + std::max(84.0f, (viewW - midControlsW) * 0.5f);
    ImGui::SetCursorScreenPos(ImVec2(midStartX, p0.y + viewH + 4.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::SetNextItemWidth(72.0f);
    ImGui::Combo("##srcPage", &s_pageIdx, pages, 2);
    ImGui::SameLine(0.0f, 8.0f);
    ImGui::SetNextItemWidth(50.0f);
    ImGui::Combo("##srcRes", &s_srcResIdx, sres, 3);
    ImGui::PopStyleVar();

    const std::string srcDurStr = FormatTimecode(dur, fps);
    const ImVec2 srcDurSz = ImGui::CalcTextSize(srcDurStr.c_str());
    ImGui::SetCursorScreenPos(ImVec2(p0.x + viewW - srcDurSz.x - 6.0f, p0.y + viewH + 7.0f));
    ImGui::TextColored(ImVec4(0.86f, 0.86f, 0.86f, 1.0f), "%s", srcDurStr.c_str());

    // ---------- Row 2: o========o Scrub/Zoom Rail ----------
    const float railY = p0.y + viewH + 31.0f;
    const float railX0 = p0.x + 6.0f;
    const float railX1 = p0.x + viewW - 6.0f;
    dl->AddLine(ImVec2(railX0, railY), ImVec2(railX1, railY), IM_COL32(48, 48, 52, 255), 4.0f);
    dl->AddCircleFilled(ImVec2(railX0, railY), 4.2f, IM_COL32(28, 28, 30, 255), 10);
    dl->AddCircle(ImVec2(railX0, railY), 4.2f, IM_COL32(146, 146, 150, 255), 10, 1.2f);
    dl->AddCircleFilled(ImVec2(railX1, railY), 4.2f, IM_COL32(28, 28, 30, 255), 10);
    dl->AddCircle(ImVec2(railX1, railY), 4.2f, IM_COL32(146, 146, 150, 255), 10, 1.2f);
    if (asset) {
        const float maxSec = static_cast<float>(std::max(0.1, TicksToSeconds(asset->duration)));
        const float frac = std::clamp(static_cast<float>(TicksToSeconds(state.sourcePlayhead)) / maxSec, 0.0f, 1.0f);
        const float knobX = railX0 + (railX1 - railX0) * frac;
        dl->AddLine(ImVec2(railX0, railY), ImVec2(knobX, railY), kColPlayhead, 2.5f);
        dl->AddCircleFilled(ImVec2(knobX, railY), 3.6f, IM_COL32(230, 230, 235, 255));
        ImGui::SetCursorScreenPos(ImVec2(railX0, railY - 6.0f));
        ImGui::InvisibleButton("##srcScrub", ImVec2(std::max(20.0f, railX1 - railX0), 12.0f));
        if (ImGui::IsItemActive()) {
            const float nf = std::clamp((ImGui::GetIO().MousePos.x - railX0) / std::max(1.0f, railX1 - railX0), 0.0f, 1.0f);
            state.sourcePlayhead = SecondsToTicks(nf * maxSec);
        }
    }

    // ---------- Row 3: Full Source Transport Bar (+ pinned far right) ----------
    const float btnW = 20.0f;
    const float rowW = 9 * btnW + 8 * 2.0f;
    const float rowX = p0.x + std::max(2.0f, (viewW - rowW) * 0.5f);
    ImGui::SetCursorScreenPos(ImVec2(rowX, p0.y + viewH + 41.0f));
    DrawVecButton(state.assets, "##smk", btnW, 20.0f, "Add Marker", false, UiIcon::AddMarker, icons::DrawMarker);
    ImGui::SameLine(0.0f, 2.0f);
    if (DrawVecButton(state.assets, "##smi", btnW, 20.0f, "Mark Source In (I)", asset && state.sourceIn >= 0, UiIcon::MarkIn, icons::DrawMarkIn) && asset) state.sourceIn = state.sourcePlayhead;
    ImGui::SameLine(0.0f, 2.0f);
    if (DrawVecButton(state.assets, "##smo", btnW, 20.0f, "Mark Source Out (O)", asset && state.sourceOut >= 0, UiIcon::MarkOut, icons::DrawMarkOut) && asset) state.sourceOut = state.sourcePlayhead;
    ImGui::SameLine(0.0f, 2.0f);
    if (DrawVecButton(state.assets, "##ssb", btnW, 20.0f, "Step Back", false, UiIcon::StepBack, icons::DrawStepBack) && asset) state.sourcePlayhead = std::max<TickTime>(0, state.sourcePlayhead - FrameDurationTicks(asset->fps));
    ImGui::SameLine(0.0f, 2.0f);
    DrawVecButton(state.assets, "##spl", btnW, 20.0f, "Play", false, UiIcon::Play, icons::DrawPlay);
    ImGui::SameLine(0.0f, 2.0f);
    if (DrawVecButton(state.assets, "##ssf", btnW, 20.0f, "Step Forward", false, UiIcon::StepForward, icons::DrawStepForward) && asset) state.sourcePlayhead = std::min(asset->duration, state.sourcePlayhead + FrameDurationTicks(asset->fps));
    ImGui::SameLine(0.0f, 2.0f);
    if (DrawVecButton(state.assets, "##sins", btnW, 20.0f, "Insert to Timeline", false, UiIcon::Insert, icons::DrawInsertIcon) && asset) {
        const TickTime sIn = (state.sourceIn >= 0) ? state.sourceIn : 0;
        const TickTime sDur = (state.sourceOut > sIn) ? (state.sourceOut - sIn) : -1;
        state.history.PushSnapshot(state.project);
        const EntityId cid = AppendAssetToTimeline(state.project, asset->id, state.playhead, -1, -1, sIn, sDur);
        state.SelectSingleClip(cid);
        state.MarkAudioDirty();
        state.SetToast("Inserted " + asset->name);
    }
    ImGui::SameLine(0.0f, 2.0f);
    DrawVecButton(state.assets, "##sovr", btnW, 20.0f, "Overwrite to Timeline", false, UiIcon::Overwrite, icons::DrawOverwriteIcon);
    ImGui::SameLine(0.0f, 2.0f);
    DrawVecButton(state.assets, "##scam", btnW, 20.0f, "Export Frame", false, UiIcon::Snapshot, icons::DrawCamera);
    ImGui::SetCursorScreenPos(ImVec2(p0.x + viewW - 24.0f, p0.y + viewH + 41.0f));
    DrawVecButton(state.assets, "##splus", btnW, 20.0f, "Button Editor", false, UiIcon::Plus, icons::DrawPlusIcon);

    if (ImGui::IsWindowFocused()) {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        icons::DrawFocusBorder(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y));
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace kinetik::ui

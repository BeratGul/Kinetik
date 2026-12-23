#include "ui/timeline_view.h"
#include "ui/icons.h"
#include "ui/keybind_imgui.h"
#include "ui/modals.h"
#include "ui/theme.h"

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace kinetik::ui {

namespace {

constexpr float kHeaderWidth     = 236.0f;
constexpr float kRulerHeight     = 44.0f;
constexpr float kBottomRailH     = 16.0f;
constexpr float kTrackGap        = 1.0f;
constexpr float kEdgeGrabPx      = 7.0f;
constexpr float kTimelineLeftPad = 6.0f;

void AutoScrollEdge(TickTime& scrollTick, double secPerPx, float mouseX, float leftX, float rightX, float dt) {
    const float margin = 28.0f;
    const float safeDt = std::clamp(dt, 0.0f, 0.05f);
    if (mouseX < leftX + margin) {
        const float over = (leftX + margin) - mouseX;
        const double pxPerSec = std::clamp(140.0 + over * 10.0, 140.0, 2600.0);
        scrollTick = std::max<TickTime>(0, scrollTick - SecondsToTicks(pxPerSec * safeDt * secPerPx));
    } else if (mouseX > rightX - margin) {
        const float over = mouseX - (rightX - margin);
        const double pxPerSec = std::clamp(140.0 + over * 10.0, 140.0, 2600.0);
        scrollTick += SecondsToTicks(pxPerSec * safeDt * secPerPx);
    }
}

float TickToX(TickTime tick, TickTime scrollTick, double secPerPx, float originX) {
    return originX + static_cast<float>(TicksToSeconds(tick - scrollTick) / std::max(1e-6, secPerPx));
}

TickTime XToTick(float x, TickTime scrollTick, double secPerPx, float originX) {
    return std::max<TickTime>(0, scrollTick + SecondsToTicks(static_cast<double>(x - originX) * secPerPx));
}

// Dynamic zoom-adaptive stereo waveform (sample-accurate PCM when zoomed in,
// multi-bucket envelope aggregation when zoomed out, live gain/volume/mute/clipping).
void DrawStereoClipWaveform(
    ImDrawList* dl,
    const Clip& clip,
    const DecodedAudioBuffer* pcm,
    const std::vector<WaveformPeak>* peaks,
    double bucketsPerSec,
    bool trackMuted,
    float clipX0,
    float clipX1,
    float clipY0,
    float clipY1,
    TickTime scrollTick,
    double secPerPx,
    float paneX,
    float paneRightX,
    float tickOriginX,
    ImU32 waveCol,
    ImU32 seamCol)
{
    if ((!pcm || pcm->left.empty()) && (!peaks || peaks->empty())) return;
    const float h = clipY1 - clipY0;
    if (h < 10.0f) return;
    const float xStart = std::max(clipX0 + 1.0f, paneX);
    const float xEnd = std::min(clipX1 - 1.0f, paneRightX);
    if (xEnd <= xStart) return;

    const float midSplit = clipY0 + h * 0.5f;
    const float chH = h * 0.5f;
    const float midL = clipY0 + chH * 0.5f;
    const float midR = midSplit + chH * 0.5f;
    const float amp = chH * 0.45f;

    const bool isMuted = (clip.disabled || clip.audio.muted || trackMuted);
    if (isMuted) {
        const ImU32 r = (waveCol >> IM_COL32_R_SHIFT) & 0xFF;
        const ImU32 g = (waveCol >> IM_COL32_G_SHIFT) & 0xFF;
        const ImU32 b = (waveCol >> IM_COL32_B_SHIFT) & 0xFF;
        waveCol = IM_COL32(r, g, b, 92);
    }
    const ImU32 clipRed = IM_COL32(255, 82, 82, isMuted ? 110 : 240);

    // Crisp dark 1px stereo channel seam
    dl->AddLine(ImVec2(xStart, midSplit), ImVec2(xEnd, midSplit), seamCol, 1.0f);
    dl->AddLine(ImVec2(xStart, midL), ImVec2(xEnd, midL), IM_COL32(255, 255, 255, 32), 1.0f);
    dl->AddLine(ImVec2(xStart, midR), ImVec2(xEnd, midR), IM_COL32(255, 255, 255, 32), 1.0f);

    bool hasPrev = false;
    float prevHiL = midL, prevLoL = midL, prevHiR = midR, prevLoR = midR;
    const int ix0 = static_cast<int>(std::floor(xStart));
    const int ix1 = std::min(static_cast<int>(std::ceil(xEnd)), ix0 + 8192);
    for (int ix = ix0; ix < ix1; ++ix) {
        const float x = static_cast<float>(ix);
        const TickTime seqT0 = XToTick(x, scrollTick, secPerPx, tickOriginX);
        const TickTime seqT1 = XToTick(x + 1.0f, scrollTick, secPerPx, tickOriginX);
        const double t0Sec = TicksToSeconds(clip.SeqToSourceMediaTime(seqT0));
        const double t1Sec = TicksToSeconds(clip.SeqToSourceMediaTime(seqT1));

        const TickTime localT = clip.SeqToLinearClipTime(seqT0);
        const double totalDb = clip.audio.clipGainDb + clip.audio.volumeDb.Evaluate(localT);
        const float gainLin = (totalDb <= -59.5)
                                  ? 0.0f
                                  : static_cast<float>(std::clamp(std::pow(10.0, totalDb / 20.0), 0.0, 4.0));

        const StereoColumnPeak pk = SampleStereoWaveformColumn(pcm, peaks, bucketsPerSec, t0Sec, t1Sec, gainLin);
        float hiL = midL - pk.maxL * amp;
        float loL = midL - pk.minL * amp;
        float hiR = midR - pk.maxR * amp;
        float loR = midR - pk.minR * amp;

        // Bridge adjacent ultra-zoomed columns slightly so curves never break into dots
        if (hasPrev) {
            if (hiL > prevLoL + 0.5f) hiL = prevLoL + 0.5f;
            if (loL < prevHiL - 0.5f) loL = prevHiL - 0.5f;
            if (hiR > prevLoR + 0.5f) hiR = prevLoR + 0.5f;
            if (loR < prevHiR - 0.5f) loR = prevHiR - 0.5f;
        }
        prevHiL = hiL; prevLoL = loL; prevHiR = hiR; prevLoR = loR; hasPrev = true;

        if (loL - hiL >= 0.6f) dl->AddLine(ImVec2(x, hiL), ImVec2(x, loL), waveCol, 1.0f);
        if (loR - hiR >= 0.6f) dl->AddLine(ImVec2(x, hiR), ImVec2(x, loR), waveCol, 1.0f);
        if (pk.clipped) {
            if (pk.maxL > 0.995f) dl->AddLine(ImVec2(x, hiL), ImVec2(x, hiL + 2.0f), clipRed, 1.0f);
            if (pk.minL < -0.995f) dl->AddLine(ImVec2(x, loL - 2.0f), ImVec2(x, loL), clipRed, 1.0f);
            if (pk.maxR > 0.995f) dl->AddLine(ImVec2(x, hiR), ImVec2(x, hiR + 2.0f), clipRed, 1.0f);
            if (pk.minR < -0.995f) dl->AddLine(ImVec2(x, loR - 2.0f), ImVec2(x, loR), clipRed, 1.0f);
        }
    }
}

float RubberbandY(const Clip& c, bool isVideo, float bodyY0, float bodyY1) {
    const float h = std::max(4.0f, bodyY1 - bodyY0);
    if (c.overlayMode == ClipOverlayMode::TimeRemapSpeed) {
        const double pct = std::clamp(c.ActiveSpeedParam().defaultValue, 0.0, 400.0);
        return bodyY1 - static_cast<float>(pct / 200.0) * h * 0.85f - 2.0f;
    }
    if (isVideo) {
        const double op = std::clamp(c.transform.opacity.defaultValue, 0.0, 100.0);
        return bodyY1 - static_cast<float>(op / 100.0) * h;
    }
    const double db = std::clamp(c.audio.volumeDb.defaultValue, -48.0, 12.0);
    return bodyY1 - static_cast<float>((db + 48.0) / 60.0) * h;
}

void DrawClipRubberband(ImDrawList* dl, const Clip& c, bool isVideo, float x0, float x1, float bodyY0, float bodyY1) {
    if (c.overlayMode == ClipOverlayMode::None || (x1 - x0) < 10.0f || (bodyY1 - bodyY0) < 10.0f) return;
    if (c.overlayMode == ClipOverlayMode::TimeRemapSpeed && c.IsTimeRemapActive()) {
        const float w = x1 - x0;
        const float h = bodyY1 - bodyY0;
        const int steps = std::clamp(static_cast<int>(w / 5.0f), 8, 64);
        ImVec2 prev;
        for (int i = 0; i <= steps; ++i) {
            const float frac = static_cast<float>(i) / static_cast<float>(steps);
            const TickTime lt = static_cast<TickTime>(std::llround(frac * static_cast<double>(c.duration)));
            const double pct = std::clamp(c.ActiveSpeedParam().Evaluate(lt), 0.0, 400.0);
            const ImVec2 pt(x0 + frac * w, bodyY1 - static_cast<float>(pct / 200.0) * h * 0.85f - 2.0f);
            if (i > 0) dl->AddLine(prev, pt, kColRubberAmber, 1.5f);
            prev = pt;
        }
        return;
    }
    const float ry = std::clamp(RubberbandY(c, isVideo, bodyY0, bodyY1), bodyY0 + 1.0f, bodyY1 - 1.0f);
    dl->AddLine(ImVec2(x0 + 1.0f, ry), ImVec2(x1 - 1.0f, ry), IM_COL32(255, 255, 255, 195), 1.0f);
}

} // namespace

void DrawTimelineView(AppState& state) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool isEmptyTimeline = (!state.sequenceActive && !state.HasAnyClips());
    const std::string tlTitle = isEmptyTimeline
                                    ? "  Timeline: (no sequences)      ###Timeline"
                                    : ("  " + state.project.sequence.name + "      ###Timeline");
    ImGui::Begin(tlTitle.c_str(), nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float totalW = std::max(140.0f, avail.x);
    const float totalH = std::max(120.0f, avail.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(origin, ImVec2(origin.x + totalW, origin.y + totalH), kColBgCanvas);

    if (isEmptyTimeline) {
        ImGui::SetCursorScreenPos(origin);
        ImGui::InvisibleButton("##EmptyTlDrop", ImVec2(totalW, totalH));
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("KINETIK_ASSET")) {
                const EntityId assetId = *static_cast<const EntityId*>(payload->Data);
                TryAppendAssetWithMismatchCheck(state, assetId, 0);
            }
            ImGui::EndDragDropTarget();
        }
        const char* prompt = "Drop media here to create a sequence.";
        const ImVec2 pSz = ImGui::CalcTextSize(prompt);
        dl->AddText(ImVec2(origin.x + (totalW - pSz.x) * 0.5f, origin.y + (totalH - pSz.y) * 0.5f), kColTextMuted, prompt);
        if (ImGui::IsWindowFocused()) {
            icons::DrawFocusBorder(dl, origin, ImVec2(origin.x + totalW, origin.y + totalH));
        }
        ImGui::End();
        ImGui::PopStyleVar();
        return;
    }

    const float paneX = origin.x + kHeaderWidth;
    const float tickOriginX = paneX + kTimelineLeftPad;
    const float paneRightX = origin.x + totalW - 12.0f;
    const float viewPaneW = std::max(60.0f, paneRightX - paneX);
    const float paneW = std::max(60.0f, totalW - kHeaderWidth);
    const float tracksTopY = origin.y + kRulerHeight;
    const float tracksBotY = origin.y + totalH - kBottomRailH;

    // Dynamic zoom range adapts smoothly to arbitrarily long (2h / 8h+) recordings
    const double seqDurSec = std::max(15.0, TicksToSeconds(state.project.sequence.Duration()));
    const double fitSecPerPx = (seqDurSec * 1.08) / std::max(100.0, static_cast<double>(viewPaneW));
    const double maxSecPerPx = std::clamp(std::max(2.0, fitSecPerPx * 1.35), 2.0, 300.0);
    const double minSecPerPx = 0.0002;
    auto clampScrollForZoom = [&]() {
        const double totalSpanSec = std::max(seqDurSec * 1.15, static_cast<double>(viewPaneW) * state.timelineSecPerPx);
        const double viewSpanSec = static_cast<double>(viewPaneW) * state.timelineSecPerPx;
        const TickTime maxScroll = SecondsToTicks(std::max(0.0, totalSpanSec - viewSpanSec));
        state.timelineScrollTick = std::clamp<TickTime>(state.timelineScrollTick, 0, maxScroll);
    };
    if (state.requestTimelineFit && viewPaneW > 200.0f) {
        state.requestTimelineFit = false;
        state.timelineScrollTick = 0;
        state.timelineSecPerPx = std::clamp(fitSecPerPx, 0.002, maxSecPerPx);
        state.tlFitToggled = true;
    }

    // Flattened tracks: Video reversed (V3, V2, V1), V/A divider, Audio (A1, A2, A3)
    struct TrackSlot {
        Track* track = nullptr;
        int trackIdx = 0;
        bool isVideo = false;
        float y = 0.0f;
        float h = 32.0f;
    };
    std::vector<TrackSlot> slots;
    float curY = tracksTopY + 1.0f - state.timelineScrollY;
    for (int i = static_cast<int>(state.project.sequence.videoTracks.size()) - 1; i >= 0; --i) {
        Track& tr = state.project.sequence.videoTracks[i];
        slots.push_back({ &tr, i, true, curY, tr.heightPx });
        curY += tr.heightPx + kTrackGap;
    }
    const float vaDividerY = curY + 1.0f;
    curY += 3.0f;
    for (size_t i = 0; i < state.project.sequence.audioTracks.size(); ++i) {
        Track& tr = state.project.sequence.audioTracks[i];
        slots.push_back({ &tr, static_cast<int>(i), false, curY, tr.heightPx });
        curY += tr.heightPx + kTrackGap;
    }

    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 mouse = io.MousePos;

    // Main interaction surface (stops above bottom zoom/scroll rail)
    ImGui::SetCursorScreenPos(origin);
    ImGui::InvisibleButton("##TimelineCanvas", ImVec2(totalW, std::max(20.0f, totalH - kBottomRailH)),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered();

    // Asset drag-and-drop from Project panel
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("KINETIK_ASSET")) {
            const EntityId assetId = *static_cast<const EntityId*>(payload->Data);
            const TickTime dropTick = SnapToFrame(XToTick(mouse.x, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX),
                                                  state.project.sequence.fps);
            int targetV = -1, targetA = -1;
            for (const auto& s : slots) {
                if (mouse.y >= s.y && mouse.y <= s.y + s.h) {
                    if (s.isVideo) targetV = s.trackIdx;
                    else targetA = s.trackIdx;
                    break;
                }
            }
            TryAppendAssetWithMismatchCheck(state, assetId, dropTick, targetV, targetA);
        }
        ImGui::EndDragDropTarget();
    }

    // Alt+Wheel zoom, Shift/Ctrl/plain Wheel horizontal scroll
    if (hovered && std::fabs(io.MouseWheel) > 1e-4f) {
        if (io.KeyAlt) {
            const TickTime anchorTick = XToTick(mouse.x, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
            state.timelineSecPerPx = std::clamp(state.timelineSecPerPx * (io.MouseWheel > 0.0f ? 0.80 : 1.25), minSecPerPx, maxSecPerPx);
            const double offSec = static_cast<double>(std::max(0.0f, mouse.x - tickOriginX)) * state.timelineSecPerPx;
            state.timelineScrollTick = std::max<TickTime>(0, anchorTick - SecondsToTicks(offSec));
            clampScrollForZoom();
            state.tlFitToggled = false;
        } else {
            const double scrollPx = -static_cast<double>(io.MouseWheel) * ((io.KeyShift || io.KeyCtrl) ? 110.0 : 80.0);
            state.timelineScrollTick = std::max<TickTime>(0, state.timelineScrollTick + SecondsToTicks(scrollPx * state.timelineSecPerPx));
            clampScrollForZoom();
        }
    }

    // Customizable timeline zoom shortcuts (default: '=' zoom in, '-' zoom out, '\' fit-to-sequence)
    if (!io.WantTextInput && !state.showKeyboardShortcutsModal && !state.showExportDialog &&
        !state.showSpeedDurationModal && !state.showAudioGainModal && !state.showSequenceSettingsModal) {
        auto zoomAroundPlayhead = [&](double factor) {
            state.timelineSecPerPx = std::clamp(state.timelineSecPerPx * factor, minSecPerPx, maxSecPerPx);
            state.timelineScrollTick = std::max<TickTime>(
                0, state.playhead - SecondsToTicks(static_cast<double>(viewPaneW) * 0.5 * state.timelineSecPerPx));
            clampScrollForZoom();
            state.tlFitToggled = false;
        };
        if (IsShortcutActionPressed(state.shortcuts, ShortcutAction::ZoomIn, true)) zoomAroundPlayhead(0.75);
        if (IsShortcutActionPressed(state.shortcuts, ShortcutAction::ZoomOut, true)) zoomAroundPlayhead(1.3333333);
        if (IsShortcutActionPressed(state.shortcuts, ShortcutAction::ZoomToFit, false)) {
            if (state.tlFitToggled) {
                state.timelineSecPerPx = std::clamp(state.tlPrevSecPerPx, minSecPerPx, maxSecPerPx);
                state.timelineScrollTick = state.tlPrevScrollTick;
                clampScrollForZoom();
                state.tlFitToggled = false;
            } else {
                state.tlPrevSecPerPx = state.timelineSecPerPx;
                state.tlPrevScrollTick = state.timelineScrollTick;
                state.timelineSecPerPx = std::clamp(fitSecPerPx, 0.002, maxSecPerPx);
                state.timelineScrollTick = 0;
                state.tlFitToggled = true;
            }
        }
    }

    // Middle-mouse click = seek+center, drag (>4 px) = pan
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
        state.midPending = true; state.midDragging = false;
        state.midDownX = state.midLastX = mouse.x;
        state.midDownY = state.midLastY = mouse.y;
    }
    if (state.midPending || state.midDragging) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
            const float dxT = mouse.x - state.midDownX;
            const float dyT = mouse.y - state.midDownY;
            if (state.midPending && (dxT * dxT + dyT * dyT) >= 16.0f) { state.midPending = false; state.midDragging = true; }
            if (state.midDragging) {
                state.timelineScrollTick = std::max<TickTime>(0, state.timelineScrollTick - SecondsToTicks(static_cast<double>(mouse.x - state.midLastX) * state.timelineSecPerPx));
                state.timelineScrollY = std::max(0.0f, state.timelineScrollY - (mouse.y - state.midLastY));
                state.midLastX = mouse.x; state.midLastY = mouse.y;
            }
        } else {
            if (state.midPending && mouse.x >= paneX) {
                const TickTime clicked = SnapToFrame(XToTick(state.midDownX, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX), state.project.sequence.fps);
                state.SeekTo(clicked);
                if (!io.KeyShift) state.timelineScrollTick = std::max<TickTime>(0, clicked - SecondsToTicks(static_cast<double>(paneW) * 0.5 * state.timelineSecPerPx));
            }
            state.midPending = false; state.midDragging = false;
        }
    }

    // ---------- Track Backgrounds & Dual Source-Patch / Track-Target Headers ----------
    int ctxTrackIdx = -1;
    TrackType ctxTrackType = TrackType::Video;
    auto inRect = [&](ImVec2 p0, ImVec2 p1) {
        return hovered && mouse.x >= p0.x && mouse.x <= p1.x && mouse.y >= p0.y && mouse.y <= p1.y;
    };
    auto inCircle = [&](ImVec2 c, float r) {
        return hovered && std::hypot(mouse.x - c.x, mouse.y - c.y) <= r;
    };
    for (const auto& s : slots) {
        if (s.y + s.h < tracksTopY || s.y > tracksBotY) continue;
        dl->AddRectFilled(ImVec2(origin.x, s.y), ImVec2(paneX - 1.0f, s.y + s.h), kColBgPanel);
        dl->AddRectFilled(ImVec2(paneX, s.y), ImVec2(origin.x + totalW, s.y + s.h), kColBgCanvas);
        dl->AddLine(ImVec2(origin.x, s.y + s.h), ImVec2(origin.x + totalW, s.y + s.h), kColBorder);

        if (hovered && mouse.x >= origin.x && mouse.x < paneX && std::fabs(mouse.y - (s.y + s.h)) <= 4.0f) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        }

        const float cy = s.y + s.h * 0.5f;
        const ImVec2 lkC(origin.x + 12.0f, cy);
        const ImU32 lkCol = s.track->locked ? kColRubberAmber : kColTextDim;
        if (!DrawUiIcon(dl, state.assets, s.track->locked ? UiIcon::Lock : UiIcon::Unlock, lkC, 12.0f, lkCol)) {
            icons::DrawLock(dl, lkC, 5.2f, lkCol, s.track->locked);
        }
        if (inCircle(lkC, 8.0f)) ImGui::SetTooltip("Toggle Track Lock");

        // Independent dual columns: Source Patch [V1] and Track Target [V1]
        const ImVec2 sp0(origin.x + 24.0f, s.y + 3.0f);
        const ImVec2 sp1(origin.x + 50.0f, s.y + s.h - 3.0f);
        const ImVec2 tt0(origin.x + 54.0f, s.y + 3.0f);
        const ImVec2 tt1(origin.x + 80.0f, s.y + s.h - 3.0f);

        dl->AddRectFilled(sp0, sp1, s.track->sourcePatch ? kColTrackBlue : kColBgInput, 3.0f);
        if (!s.track->sourcePatch) dl->AddRect(sp0, sp1, kColBorder, 3.0f);
        const ImVec2 tnSz = ImGui::CalcTextSize(s.track->name.c_str());
        const float halfFont = ImGui::GetFontSize() * 0.5f;
        dl->AddText(ImVec2((sp0.x + sp1.x - tnSz.x) * 0.5f, cy - halfFont), s.track->sourcePatch ? IM_COL32(255, 255, 255, 255) : kColTextDim, s.track->name.c_str());

        dl->AddRectFilled(tt0, tt1, s.track->targeted ? kColTrackBlue : kColBgInput, 3.0f);
        if (!s.track->targeted) dl->AddRect(tt0, tt1, kColBorder, 3.0f);
        dl->AddText(ImVec2((tt0.x + tt1.x - tnSz.x) * 0.5f, cy - halfFont), s.track->targeted ? IM_COL32(255, 255, 255, 255) : kColTextBright, s.track->name.c_str());

        if (inRect(sp0, sp1)) ImGui::SetTooltip("Source Patching for Inserts and Overwrites");
        if (inRect(tt0, tt1)) ImGui::SetTooltip("Toggle Track Targeting");

        if (s.isVideo) {
            const ImVec2 syC(origin.x + 96.0f, cy);
            if (!DrawUiIcon(dl, state.assets, s.track->syncLock ? UiIcon::SyncLock : UiIcon::SyncLockOff, syC, 13.0f, s.track->syncLock ? IM_COL32_WHITE : kColTextMuted)) {
                icons::DrawSyncLock(dl, syC, 5.6f, kColTextDim, s.track->syncLock);
            }
            if (inCircle(syC, 8.0f)) ImGui::SetTooltip("Toggle Sync Lock");

            const ImVec2 eyC(origin.x + 118.0f, cy);
            const ImU32 eyCol = s.track->visible ? kColTextBright : kColTextMuted;
            if (!DrawUiIcon(dl, state.assets, s.track->visible ? UiIcon::EyeOn : UiIcon::EyeOff, eyC, 14.0f, eyCol)) {
                icons::DrawEye(dl, eyC, 6.2f, eyCol, s.track->visible);
            }
            if (inCircle(eyC, 10.0f)) ImGui::SetTooltip("Toggle Track Output");

            if (hovered && ImGui::IsMouseClicked(0) && mouse.x >= origin.x && mouse.x < paneX && mouse.y >= s.y && mouse.y <= s.y + s.h) {
                if (std::fabs(mouse.y - (s.y + s.h)) <= 4.0f) {
                    state.resizingTrack = true; state.resizeTrackType = s.track->type; state.resizeTrackIdx = s.trackIdx;
                    state.resizeStartY = mouse.y; state.resizeOrigH = s.h;
                } else if (std::hypot(mouse.x - lkC.x, mouse.y - lkC.y) <= 8.0f) {
                    s.track->locked = !s.track->locked;
                } else if (mouse.x >= sp0.x && mouse.x <= sp1.x) {
                    const bool was = s.track->sourcePatch;
                    for (auto& t : state.project.sequence.videoTracks) t.sourcePatch = false;
                    s.track->sourcePatch = !was;
                } else if (mouse.x >= tt0.x && mouse.x <= tt1.x) {
                    s.track->targeted = !s.track->targeted;
                } else if (std::hypot(mouse.x - syC.x, mouse.y - syC.y) <= 8.0f) {
                    s.track->syncLock = !s.track->syncLock;
                } else if (std::hypot(mouse.x - eyC.x, mouse.y - eyC.y) <= 10.0f) {
                    s.track->visible = !s.track->visible;
                }
            }
        } else {
            ImVec2 syC, m0, m1, s0b, s1b, micC;
            if (s.h < 46.0f) {
                syC = ImVec2(origin.x + 96.0f, cy);
                if (!DrawUiIcon(dl, state.assets, s.track->syncLock ? UiIcon::SyncLock : UiIcon::SyncLockOff, syC, 13.0f, s.track->syncLock ? IM_COL32_WHITE : kColTextMuted)) {
                    icons::DrawSyncLock(dl, syC, 5.2f, kColTextDim, s.track->syncLock);
                }
                m0 = ImVec2(origin.x + 110.0f, cy - 7.5f);
                m1 = ImVec2(m0.x + 17.0f, cy + 7.5f);
                s0b = ImVec2(m1.x + 3.0f, m0.y);
                s1b = ImVec2(s0b.x + 17.0f, m1.y);
                dl->AddRectFilled(m0, m1, s.track->muted ? IM_COL32(180, 62, 62, 255) : IM_COL32(0, 0, 0, 0), 2.0f);
                const ImVec2 mSz = ImGui::CalcTextSize("M");
                dl->AddText(ImVec2((m0.x + m1.x - mSz.x) * 0.5f, cy - halfFont), s.track->muted ? kColTextBright : kColTextDim, "M");
                dl->AddRectFilled(s0b, s1b, s.track->solo ? IM_COL32(218, 178, 42, 255) : IM_COL32(0, 0, 0, 0), 2.0f);
                const ImVec2 sSz = ImGui::CalcTextSize("S");
                dl->AddText(ImVec2((s0b.x + s1b.x - sSz.x) * 0.5f, cy - halfFont), s.track->solo ? IM_COL32(20, 20, 20, 255) : kColTextDim, "S");
                micC = ImVec2(s1b.x + 14.0f, cy);
                if (!DrawUiIcon(dl, state.assets, UiIcon::Mic, micC, 13.5f, kColTextDim)) {
                    icons::DrawMicIcon(dl, micC, 5.8f, kColTextDim);
                }
            } else {
                m0 = ImVec2(origin.x + 88.0f, s.y + 4.0f);
                m1 = ImVec2(m0.x + 18.0f, m0.y + 16.0f);
                s0b = ImVec2(m1.x + 3.0f, m0.y);
                s1b = ImVec2(s0b.x + 18.0f, m1.y);
                dl->AddRectFilled(m0, m1, s.track->muted ? IM_COL32(180, 62, 62, 255) : kColBgElevated, 2.0f);
                dl->AddText(ImVec2(m0.x + 4.0f, m0.y + 0.5f), kColTextBright, "M");
                dl->AddRectFilled(s0b, s1b, s.track->solo ? IM_COL32(218, 178, 42, 255) : kColBgElevated, 2.0f);
                dl->AddText(ImVec2(s0b.x + 5.0f, s0b.y + 0.5f), s.track->solo ? IM_COL32(20, 20, 20, 255) : kColTextBright, "S");
                micC = ImVec2(s1b.x + 14.0f, m0.y + 8.0f);
                if (!DrawUiIcon(dl, state.assets, UiIcon::Mic, micC, 14.0f, kColTextDim)) {
                    icons::DrawMicIcon(dl, micC, 6.2f, kColTextDim);
                }
                syC = ImVec2(micC.x + 18.0f, m0.y + 8.0f);
                if (!DrawUiIcon(dl, state.assets, s.track->syncLock ? UiIcon::SyncLock : UiIcon::SyncLockOff, syC, 13.0f, s.track->syncLock ? IM_COL32_WHITE : kColTextMuted)) {
                    icons::DrawSyncLock(dl, syC, 5.2f, kColTextDim, s.track->syncLock);
                }

                const std::string sub = s.track->displayName.empty() ? s.track->name : s.track->displayName;
                dl->AddText(ImVec2(origin.x + 88.0f, s.y + 23.0f), kColText, sub.c_str());
                if (s.h >= 54.0f) {
                    if (!DrawUiIcon(dl, state.assets, UiIcon::KeyNav, ImVec2(origin.x + 114.0f, s.y + s.h - 12.0f), 12.0f, kColTextDim)) {
                        dl->AddText(ImVec2(origin.x + 106.0f, s.y + s.h - 19.0f), kColTextDim, "<  \xe2\x97\x87  >");
                    }
                    icons::DrawDiamond(dl, ImVec2(origin.x + 94.0f, s.y + s.h - 12.0f), 3.6f, kColTextDim, false);
                }
            }

            if (inCircle(syC, 8.0f)) ImGui::SetTooltip("Toggle Sync Lock");
            if (inRect(m0, m1)) ImGui::SetTooltip("Mute Track");
            if (inRect(s0b, s1b)) ImGui::SetTooltip("Solo Track");
            if (inCircle(micC, 9.0f)) ImGui::SetTooltip("Voice-Over Record");

            if (hovered && ImGui::IsMouseClicked(0) && mouse.x >= origin.x && mouse.x < paneX && mouse.y >= s.y && mouse.y <= s.y + s.h) {
                if (std::fabs(mouse.y - (s.y + s.h)) <= 4.0f) {
                    state.resizingTrack = true; state.resizeTrackType = s.track->type; state.resizeTrackIdx = s.trackIdx;
                    state.resizeStartY = mouse.y; state.resizeOrigH = s.h;
                } else if (std::hypot(mouse.x - lkC.x, mouse.y - lkC.y) <= 8.0f) {
                    s.track->locked = !s.track->locked;
                } else if (mouse.x >= sp0.x && mouse.x <= sp1.x) {
                    const bool was = s.track->sourcePatch;
                    for (auto& t : state.project.sequence.audioTracks) t.sourcePatch = false;
                    s.track->sourcePatch = !was;
                } else if (mouse.x >= tt0.x && mouse.x <= tt1.x) {
                    s.track->targeted = !s.track->targeted;
                } else if (std::hypot(mouse.x - syC.x, mouse.y - syC.y) <= 8.0f) {
                    s.track->syncLock = !s.track->syncLock;
                } else if (mouse.x >= m0.x && mouse.x <= m1.x && mouse.y >= m0.y && mouse.y <= m1.y) {
                    s.track->muted = !s.track->muted; state.MarkAudioDirty();
                } else if (mouse.x >= s0b.x && mouse.x <= s1b.x && mouse.y >= s0b.y && mouse.y <= s1b.y) {
                    s.track->solo = !s.track->solo; state.MarkAudioDirty();
                } else if (std::hypot(mouse.x - micC.x, mouse.y - micC.y) <= 9.0f) {
                    state.voBannerText = "No microphone found";
                    state.voBannerTimer = 3.0;
                    state.SetToast("Voice-Over: No microphone found", 2.0, "Warning");
                }
            }
        }
        if (hovered && ImGui::IsMouseClicked(1) && mouse.x >= origin.x && mouse.x < paneX &&
            mouse.y >= s.y && mouse.y <= s.y + s.h) {
            ctxTrackIdx = s.trackIdx; ctxTrackType = s.track->type;
            ImGui::OpenPopup("##TrackCtx");
        }
    }

    if (state.resizingTrack) {
        if (ImGui::IsMouseDown(0)) {
            auto& list = (state.resizeTrackType == TrackType::Video) ? state.project.sequence.videoTracks : state.project.sequence.audioTracks;
            if (state.resizeTrackIdx >= 0 && state.resizeTrackIdx < static_cast<int>(list.size())) {
                list[state.resizeTrackIdx].heightPx = std::clamp(state.resizeOrigH + (mouse.y - state.resizeStartY), 22.0f, 180.0f);
            }
        } else {
            state.resizingTrack = false;
        }
    }

    dl->AddRectFilled(ImVec2(origin.x, vaDividerY), ImVec2(origin.x + totalW, vaDividerY + 2.0f), kColBgChrome);

    // Fixed 28px Master "Mix" Track Row below last audio track
    const float mixH = 28.0f;
    if (curY + mixH <= tracksBotY + 4.0f) {
        const float mixY0 = curY;
        const float mixY1 = mixY0 + mixH;
        const float mixCy = (mixY0 + mixY1) * 0.5f;
        dl->AddRectFilled(ImVec2(origin.x, mixY0), ImVec2(paneX - 1.0f, mixY1), kColBgPanel);
        dl->AddRectFilled(ImVec2(paneX, mixY0), ImVec2(origin.x + totalW - 12.0f, mixY1), kColBgCanvas);
        dl->AddLine(ImVec2(origin.x, mixY1), ImVec2(origin.x + totalW, mixY1), kColBorder);
        if (!DrawUiIcon(dl, state.assets, UiIcon::Lock, ImVec2(origin.x + 14.0f, mixCy), 12.0f, kColTextDim)) {
            icons::DrawLock(dl, ImVec2(origin.x + 14.0f, mixCy), 5.2f, kColTextDim, false);
        }
        dl->AddText(ImVec2(origin.x + 30.0f, mixCy - ImGui::GetFontSize() * 0.5f), kColText, "Mix");
        dl->AddText(ImVec2(origin.x + 88.0f, mixCy - ImGui::GetFontSize() * 0.5f), kColAccentBright, "0.0");
        if (!DrawUiIcon(dl, state.assets, state.masterMuted ? UiIcon::AudioMute : UiIcon::AudioVol, ImVec2(paneX - 14.0f, mixCy), 13.0f, kColTextDim)) {
            icons::DrawSpeaker(dl, ImVec2(paneX - 14.0f, mixCy), 5.2f, kColTextDim, state.masterMuted);
        }
        if (inCircle(ImVec2(paneX - 14.0f, mixCy), 10.0f)) {
            ImGui::SetTooltip("Mute Master Audio");
            if (ImGui::IsMouseClicked(0)) state.masterMuted = !state.masterMuted;
        }
        // Subtle centered 0.0 dB master volume line
        dl->AddLine(ImVec2(paneX, mixCy), ImVec2(origin.x + totalW - 12.0f, mixCy), IM_COL32(94, 94, 98, 255), 1.0f);
    }

    if (ImGui::BeginPopup("##TrackCtx")) {
        if (ImGui::MenuItem("Add Video Track")) { state.history.PushSnapshot(state.project); AddTrack(state.project, TrackType::Video); }
        if (ImGui::MenuItem("Add Audio Track")) { state.history.PushSnapshot(state.project); AddTrack(state.project, TrackType::Audio); }
        ImGui::Separator();
        if (ImGui::MenuItem("Delete Track") && ctxTrackIdx >= 0) {
            state.history.PushSnapshot(state.project); DeleteTrack(state.project, ctxTrackType, ctxTrackIdx); state.MarkAudioDirty();
        }
        ImGui::EndPopup();
    }

    // ---------- Clips + 1-Pixel TRUE STEREO Waveforms ----------
    const TickTime visStart = state.timelineScrollTick;
    const TickTime visEnd = XToTick(paneRightX, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
    dl->PushClipRect(ImVec2(paneX, tracksTopY), ImVec2(paneRightX, tracksBotY), true);

    const TickTime snapTol = SecondsToTicks(8.0 * state.timelineSecPerPx);
    state.snapActive = false;
    static EntityId s_ctxClipId = 0;

    for (const auto& s : slots) {
        if (s.y + s.h < tracksTopY || s.y > tracksBotY) continue;
        const auto [iBeg, iEnd] = s.track->FindVisibleRange(visStart, visEnd);
        for (size_t i = iBeg; i < iEnd; ++i) {
            const Clip& c = s.track->clips[i];
            const float x0 = TickToX(c.timelineStart, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
            const float x1 = std::max(x0 + 2.0f, TickToX(c.TimelineEnd(), state.timelineScrollTick, state.timelineSecPerPx, tickOriginX));
            const float visX0 = std::max(x0, paneX - 2.0f);
            const float visX1 = std::min(x1, paneRightX + 2.0f);
            if (visX1 <= visX0) continue;
            const float w = x1 - x0;
            const float visW = visX1 - visX0;
            const float y0 = s.y + 1.0f;
            const float y1 = s.y + s.h - 1.0f;
            const bool sel = (state.selectedClipIds.count(c.id) > 0);
            const bool isLinkedAudio = (!s.isVideo && c.IsLinked());

            ImU32 bodyCol = c.disabled ? kColClipDisabled
                                       : (s.isVideo ? (sel ? kColVideoClipSel : kColVideoClip)
                                                    : (isLinkedAudio ? (sel ? kColAudioLinkedSl : kColAudioLinked)
                                                                     : (sel ? kColAudioClipSel : kColAudioClip)));
            dl->AddRectFilled(ImVec2(visX0, y0), ImVec2(visX1, y1), bodyCol, 1.5f);

            // Subtle top rim highlight
            if (s.isVideo && (y1 - y0) >= 18.0f) {
                dl->AddLine(ImVec2(visX0 + 1.0f, y0 + 1.0f), ImVec2(visX1 - 1.0f, y0 + 1.0f), IM_COL32(255, 255, 255, 42), 1.0f);
            }

            // For unlinked audio-only clips (green SFX), give a crisp dark header band above waveform!
            const float audioHdrH = (!s.isVideo && !isLinkedAudio && (y1 - y0) >= 34.0f) ? 15.0f : 0.0f;
            if (audioHdrH > 0.0f) {
                dl->AddRectFilled(ImVec2(visX0, y0), ImVec2(visX1, y0 + audioHdrH), kColAudioHeader, 1.5f, ImDrawFlags_RoundCornersTop);
            }

            // Dynamic zoom-adaptive STEREO dual-channel waveform (strictly clamped to visible timeline pane)
            if (!s.isVideo && state.showAudioWaveforms && visW >= 4.0f) {
                std::shared_ptr<DecodedAudioBuffer> pcm;
                std::shared_ptr<const WaveformPeakSet> peakSet;
                {
                    const uint64_t aKey = MakeAudioStreamKey(c.assetId, c.audioStreamIndex);
                    std::lock_guard<std::mutex> lk(state.pcmMutex);
                    auto ait = state.pcmByAsset.find(aKey);
                    if (ait != state.pcmByAsset.end()) pcm = ait->second;
                    auto pit = state.peaksByAsset.find(aKey);
                    if (pit != state.peaksByAsset.end()) peakSet = pit->second;
                }
                if (pcm || peakSet) {
                    DrawStereoClipWaveform(dl, c, pcm.get(),
                                           peakSet ? &peakSet->peaks : nullptr,
                                           peakSet ? peakSet->bucketsPerSec : 200.0,
                                           s.track->muted,
                                           x0, x1, y0 + audioHdrH + 1.0f, y1 - 1.0f,
                                           state.timelineScrollTick, state.timelineSecPerPx, paneX, paneRightX, tickOriginX,
                                           isLinkedAudio ? kColWaveBlue : kColWaveGreen,
                                           isLinkedAudio ? kColWaveSeamBlue : kColWaveSeamGreen);
                }
            }

            if (s.isVideo ? state.showClipKeyframes : state.showAudioKeyframes) {
                DrawClipRubberband(dl, c, s.isVideo, visX0, visX1, y0 + audioHdrH + 2.0f, y1 - 2.0f);
            }

            // Constant Power / Linear audio crossfade curve overlay
            if (!s.isVideo && (c.audio.fadeInTicks > 0 || c.audio.fadeOutTicks > 0) && c.duration > 0) {
                const float fTop = y0 + audioHdrH + 1.0f;
                const float fBot = y1 - 1.0f;
                if (c.audio.fadeInTicks > 0) {
                    const float fw = std::min(w, TickToX(c.timelineStart + c.audio.fadeInTicks, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX) - x0);
                    if (fw > 2.0f && x0 + fw >= paneX && x0 <= paneRightX) {
                        ImVec2 prev(std::clamp(x0, paneX, paneRightX), fBot);
                        for (int k = 1; k <= 8; ++k) {
                            const float frac = static_cast<float>(k) / 8.0f;
                            const float env = c.audio.constantPowerFade ? std::sin(frac * 1.5707963f) : frac;
                            const ImVec2 pt(std::clamp(x0 + fw * frac, paneX, paneRightX), fBot - (fBot - fTop) * env);
                            dl->AddLine(prev, pt, IM_COL32(255, 255, 255, 210), 1.4f);
                            prev = pt;
                        }
                    }
                }
                if (c.audio.fadeOutTicks > 0) {
                    const float fw = std::min(w, x1 - TickToX(c.TimelineEnd() - c.audio.fadeOutTicks, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX));
                    if (fw > 2.0f && x1 >= paneX && x1 - fw <= paneRightX) {
                        ImVec2 prev(std::clamp(x1 - fw, paneX, paneRightX), fTop);
                        for (int k = 1; k <= 8; ++k) {
                            const float frac = static_cast<float>(k) / 8.0f;
                            const float env = c.audio.constantPowerFade ? std::sin((1.0f - frac) * 1.5707963f) : (1.0f - frac);
                            const ImVec2 pt(std::clamp(x1 - fw + fw * frac, paneX, paneRightX), fBot - (fBot - fTop) * env);
                            dl->AddLine(prev, pt, IM_COL32(255, 255, 255, 210), 1.4f);
                            prev = pt;
                        }
                    }
                }
            }

            // Video clip: solid top 14px header strip + inset thumbnail underneath
            const float videoHdrH = (s.isVideo && state.showVideoThumbnails && visW >= 54.0f && (y1 - y0) >= 24.0f) ? 14.0f : 0.0f;
            if (videoHdrH > 0.0f) {
                dl->AddRectFilled(ImVec2(visX0, y0), ImVec2(visX1, y0 + videoHdrH), kColVideoHeader, 1.5f, ImDrawFlags_RoundCornersTop);
                auto tit = state.thumbSrvs.find(c.assetId);
                if (tit != state.thumbSrvs.end() && tit->second) {
                    const float ty0 = y0 + videoHdrH + 1.0f;
                    const float ty1 = y1 - 1.0f;
                    const float th = std::max(8.0f, ty1 - ty0);
                    const float tw = std::min(visW - 4.0f, th * 1.777f);
                    dl->AddImage(reinterpret_cast<ImTextureID>(tit->second.Get()),
                                 ImVec2(visX0 + 2.0f, ty0), ImVec2(visX0 + 2.0f + tw, ty1));
                }
            }

            // Clip label (razor-clean contrast on video header strip and green audio headers)
            if (visW >= 34.0f && ((s.isVideo && state.showVideoNames) || !isLinkedAudio)) {
                float textX = visX0 + 5.0f;
                const float hdrTop = y0;
                const float hdrH = (audioHdrH > 0.0f) ? audioHdrH : (videoHdrH > 0.0f ? videoHdrH : 18.0f);
                if (s.isVideo && state.showFxBadges && visW >= 54.0f && c.HasActiveEffects()) {
                    icons::DrawFxBadge(dl, ImVec2(visX0 + 3.0f, hdrTop + 1.0f), ImVec2(visX0 + 17.0f, hdrTop + 12.0f), true);
                    textX = visX0 + 21.0f;
                }
                dl->PushClipRect(ImVec2(textX, hdrTop), ImVec2(visX1 - 3.0f, hdrTop + hdrH), true);
                std::string label = c.name + (s.isVideo && c.IsLinked() ? " [V]" : "");
                if (c.reverseSpeed) label += " [R]";
                dl->AddText(ImVec2(textX, hdrTop + (hdrH > 15.0f ? 2.0f : -0.5f)), IM_COL32(244, 248, 255, 255), label.c_str());
                dl->PopClipRect();
            } else if (!s.isVideo && visW >= 42.0f && (y1 - y0) >= 20.0f) {
                if (const MediaAsset* asset = state.project.FindAsset(c.assetId); asset && asset->audioStreamCount > 1) {
                    const std::string tag = "A" + std::to_string(c.audioStreamIndex + 1);
                    const ImVec2 tsz = ImGui::CalcTextSize(tag.c_str());
                    dl->AddRectFilled(ImVec2(visX0 + 3.0f, y0 + 2.0f), ImVec2(visX0 + 7.0f + tsz.x, y0 + 3.0f + tsz.y), IM_COL32(8, 24, 42, 195), 2.0f);
                    dl->AddText(ImVec2(visX0 + 5.0f, y0 + 2.5f), IM_COL32(214, 232, 255, 235), tag.c_str());
                }
            }

            dl->AddRect(ImVec2(visX0, y0), ImVec2(visX1, y1),
                        sel ? IM_COL32(255, 255, 255, 250) : IM_COL32(10, 14, 20, 180),
                        1.5f, 0, sel ? 1.5f : 1.0f);
        }
    }

    // Right-click clip context menu (Show Clip Keyframes & Speed/Duration ALWAYS available!)
    if (hovered && ImGui::IsMouseClicked(1) && mouse.x >= paneX && mouse.y >= tracksTopY) {
        const TickTime clickT = XToTick(mouse.x, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
        for (const auto& s : slots) {
            if (mouse.y < s.y || mouse.y > s.y + s.h) continue;
            const int idx = s.track->FindClipAt(clickT);
            if (idx >= 0) {
                s_ctxClipId = s.track->clips[idx].id;
                if (state.selectedClipIds.count(s_ctxClipId) == 0) {
                    if (state.linkedSelection && !io.KeyAlt) state.SelectClipGroup(s_ctxClipId);
                    else state.SelectSingleClip(s_ctxClipId);
                }
                ImGui::OpenPopup("##ClipCtx");
                break;
            }
        }
    }
    if (ImGui::BeginPopup("##ClipCtx")) {
        if (Clip* cc = state.project.sequence.FindClipById(s_ctxClipId)) {
            if (ImGui::MenuItem("Speed/Duration...", "Ctrl+R")) OpenSpeedDurationModal(state, s_ctxClipId);
            if (ImGui::MenuItem("Audio Gain...", "G")) OpenAudioGainModal(state, s_ctxClipId);
            if (ImGui::MenuItem("Apply Constant Power Fade", "Shift+D")) {
                state.history.PushSnapshot(state.project);
                const TickTime fLen = FrameDurationTicks(state.project.sequence.fps) * 12;
                const TickTime half = std::max<TickTime>(0, cc->duration / 2);
                cc->audio.fadeInTicks = std::min(fLen, half);
                cc->audio.fadeOutTicks = std::min(fLen, half);
                cc->audio.constantPowerFade = true;
                state.MarkAudioDirty();
                state.SetToast("Applied Constant Power Fade");
            }
            if (ImGui::MenuItem("Clear Audio Fades", nullptr, false, cc->audio.fadeInTicks > 0 || cc->audio.fadeOutTicks > 0)) {
                state.history.PushSnapshot(state.project);
                cc->audio.fadeInTicks = 0;
                cc->audio.fadeOutTicks = 0;
                state.MarkAudioDirty();
            }
            ImGui::Separator();
            if (ImGui::MenuItem(cc->IsLinked() ? "Unlink" : "Link", "Ctrl+L")) {
                state.history.PushSnapshot(state.project);
                ToggleLinkClips(state.project, { state.selectedClipIds.begin(), state.selectedClipIds.end() });
            }
            if (ImGui::MenuItem(cc->disabled ? "Enable" : "Disable", "Shift+E")) {
                state.history.PushSnapshot(state.project);
                ToggleDisableClips(state.project, { state.selectedClipIds.begin(), state.selectedClipIds.end() });
                state.MarkAudioDirty();
            }
            ImGui::Separator();
            if (ImGui::BeginMenu("Show Clip Keyframes")) {
                if (ImGui::MenuItem("Opacity", nullptr, cc->overlayMode == ClipOverlayMode::Opacity)) { cc->overlayMode = ClipOverlayMode::Opacity; state.showClipKeyframes = true; }
                if (ImGui::MenuItem("Volume", nullptr, cc->overlayMode == ClipOverlayMode::Volume)) { cc->overlayMode = ClipOverlayMode::Volume; state.showClipKeyframes = true; }
                if (ImGui::BeginMenu("Time Remapping")) {
                    if (ImGui::MenuItem("Speed", nullptr, cc->overlayMode == ClipOverlayMode::TimeRemapSpeed)) { cc->overlayMode = ClipOverlayMode::TimeRemapSpeed; state.showClipKeyframes = true; }
                    if (ImGui::MenuItem("Enable Audio Time Remapping", nullptr, cc->audio.timeRemapEnabled)) {
                        state.history.PushSnapshot(state.project); cc->audio.timeRemapEnabled = !cc->audio.timeRemapEnabled;
                        cc->overlayMode = ClipOverlayMode::TimeRemapSpeed; state.MarkAudioDirty();
                    }
                    if (ImGui::MenuItem("Maintain Audio Pitch (WSOLA)", nullptr, cc->audio.maintainPitch)) {
                        state.history.PushSnapshot(state.project); cc->audio.maintainPitch = !cc->audio.maintainPitch; state.MarkAudioDirty();
                    }
                    ImGui::EndMenu();
                }
                ImGui::EndMenu();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Copy", "Ctrl+C")) state.clipboard = CopyClips(state.project, { s_ctxClipId });
            if (ImGui::MenuItem("Delete", "Del")) { state.history.PushSnapshot(state.project); DeleteClips(state.project, { s_ctxClipId }, state.linkedSelection); state.SelectSingleClip(0); state.MarkAudioDirty(); }
            if (ImGui::MenuItem("Ripple Delete", "Shift+Del")) { state.history.PushSnapshot(state.project); RippleDeleteClips(state.project, { s_ctxClipId }, state.linkedSelection); state.SelectSingleClip(0); state.MarkAudioDirty(); }
        }
        ImGui::EndPopup();
    }

    // Left-click tools interaction
    if (hovered && ImGui::IsMouseClicked(0) && mouse.x >= paneX && mouse.x <= paneRightX) {
        if (mouse.y < tracksTopY) {
            state.scrubbingPlayhead = true;
            if (state.playing) { state.playing = false; state.audioEngine.Pause(); }
            state.SeekTo(SnapToFrame(XToTick(mouse.x, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX), state.project.sequence.fps));
        } else if (state.tool == ToolMode::Hand) {
            state.handDragging = true; state.handLastX = mouse.x; state.handLastY = mouse.y;
        } else if (state.tool == ToolMode::Zoom) {
            const TickTime anchor = XToTick(mouse.x, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
            state.timelineSecPerPx = std::clamp(state.timelineSecPerPx * (io.KeyAlt ? 1.35 : 0.72), minSecPerPx, maxSecPerPx);
            state.timelineScrollTick = std::max<TickTime>(0, anchor - SecondsToTicks(static_cast<double>(std::max(0.0f, mouse.x - tickOriginX)) * state.timelineSecPerPx));
            clampScrollForZoom();
            state.tlFitToggled = false;
        } else if (state.tool == ToolMode::Razor) {
            state.history.PushSnapshot(state.project);
            if (RazorCutAt(state.project, SnapToFrame(XToTick(mouse.x, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX), state.project.sequence.fps))) {
                state.MarkAudioDirty(); state.SetToast("Razor Cut");
            }
        } else if (state.tool == ToolMode::TrackSelectForward) {
            const auto ids = TrackSelectForward(state.project, XToTick(mouse.x, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX));
            state.selectedClipIds.clear(); for (EntityId id : ids) state.selectedClipIds.insert(id);
            state.primarySelectedClipId = ids.empty() ? 0 : ids.front();
        } else {
            const TickTime clickT = XToTick(mouse.x, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
            Clip* hitClip = nullptr; bool hitIsVideo = true; float hitY0 = 0.0f, hitY1 = 0.0f; bool hitLeft = false, hitRight = false;
            for (const auto& s : slots) {
                if (mouse.y < s.y || mouse.y > s.y + s.h || s.track->locked) continue;
                const int idx = s.track->FindClipAt(clickT);
                if (idx >= 0) {
                    hitClip = &s.track->clips[idx]; hitIsVideo = s.isVideo; hitY0 = s.y + 2.0f; hitY1 = s.y + s.h - 2.0f;
                    const float cx0 = TickToX(hitClip->timelineStart, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
                    const float cx1 = TickToX(hitClip->TimelineEnd(), state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
                    if (std::fabs(mouse.x - cx0) <= kEdgeGrabPx) hitLeft = true;
                    else if (std::fabs(mouse.x - cx1) <= kEdgeGrabPx) hitRight = true;
                    break;
                }
            }
            if (hitClip) {
                if (io.KeyShift) {
                    if (state.selectedClipIds.count(hitClip->id)) state.selectedClipIds.erase(hitClip->id);
                    else state.selectedClipIds.insert(hitClip->id);
                    state.primarySelectedClipId = hitClip->id;
                } else if (state.linkedSelection && !io.KeyAlt) state.SelectClipGroup(hitClip->id);
                else state.SelectSingleClip(hitClip->id);
                state.activeClipId = hitClip->id; state.dragOrigStart = hitClip->timelineStart; state.dragOrigEnd = hitClip->TimelineEnd();
                state.dragOrigSourceIn = hitClip->sourceIn; state.dragGrabOffset = clickT - hitClip->timelineStart;
                state.dragSnapshotPushed = false; state.liveEditTooltip.clear();
                state.dragMouseDownX = mouse.x; state.dragMouseDownY = mouse.y;
                const float rbY = RubberbandY(*hitClip, hitIsVideo, hitY0, hitY1);
                if (state.tool == ToolMode::Select && !hitLeft && !hitRight && state.showClipKeyframes &&
                    hitClip->overlayMode != ClipOverlayMode::None && std::fabs(mouse.y - rbY) <= 4.0f) state.draggingRubberband = true;
                else if (state.tool == ToolMode::Slip) state.slippingClip = true;
                else if (hitLeft || hitRight) { state.trimmingLeft = hitLeft; state.trimmingRight = hitRight; }
                else state.draggingClip = true;
            } else {
                if (!io.KeyShift) state.SelectSingleClip(0);
                state.marqueeActive = true; state.marqueeStartX = state.marqueeCurX = mouse.x; state.marqueeStartY = state.marqueeCurY = mouse.y;
            }
        }
    }

    if (state.handDragging) {
        if (ImGui::IsMouseDown(0)) {
            state.timelineScrollTick = std::max<TickTime>(0, state.timelineScrollTick - SecondsToTicks(static_cast<double>(mouse.x - state.handLastX) * state.timelineSecPerPx));
            state.timelineScrollY = std::max(0.0f, state.timelineScrollY - (mouse.y - state.handLastY));
            state.handLastX = mouse.x; state.handLastY = mouse.y;
        } else state.handDragging = false;
    }

    // Latched playhead scrub: stays active anywhere on screen while holding left-mouse, with border auto-scroll!
    if (state.scrubbingPlayhead) {
        if (ImGui::IsMouseDown(0)) {
            AutoScrollEdge(state.timelineScrollTick, state.timelineSecPerPx, mouse.x, paneX, paneRightX, io.DeltaTime);
            const float clampedX = std::clamp(mouse.x, tickOriginX, paneRightX);
            state.SeekTo(SnapToFrame(XToTick(clampedX, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX), state.project.sequence.fps), true);
        } else {
            state.scrubbingPlayhead = false;
        }
    }

    if ((state.draggingClip || state.trimmingLeft || state.trimmingRight || state.slippingClip || state.draggingRubberband) && state.activeClipId != 0) {
        if (ImGui::IsMouseDown(0)) {
            if (state.dragSnapshotPushed && (state.draggingClip || state.trimmingLeft || state.trimmingRight)) {
                AutoScrollEdge(state.timelineScrollTick, state.timelineSecPerPx, mouse.x, paneX, paneRightX, io.DeltaTime);
            }
            const float dragDx = mouse.x - state.dragMouseDownX;
            const float dragDy = mouse.y - state.dragMouseDownY;
            if (!state.dragSnapshotPushed && (dragDx * dragDx + dragDy * dragDy) >= 16.0f) {
                state.history.PushSnapshot(state.project); state.dragSnapshotPushed = true;
            }
            if (state.dragSnapshotPushed) {
                auto snaps = state.project.sequence.CollectSnapPoints(state.dragOrigStart, state.dragOrigEnd);
                snaps.push_back(state.playhead);
                const TickTime curT = XToTick(mouse.x, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
                auto snapFn = [&](TickTime t) {
                    if (!state.snapEnabled) return t;
                    auto [st, did] = FindMagneticSnap(t, snaps, snapTol);
                    state.snapActive = did; state.snapLineTick = st; return st;
                };
                if (state.draggingRubberband) {
                    Track* tr = nullptr;
                    if (Clip* c = state.project.sequence.FindClipById(state.activeClipId, &tr); c && tr) {
                        for (const auto& s : slots) {
                            if (s.track->id != tr->id) continue;
                            const float frac = std::clamp((s.y + s.h - 2.0f - mouse.y) / std::max(1.0f, s.h - 4.0f), 0.0f, 1.0f);
                            if (tr->type == TrackType::Video && c->overlayMode == ClipOverlayMode::Opacity) c->transform.opacity.defaultValue = frac * 100.0;
                            else if (c->overlayMode == ClipOverlayMode::TimeRemapSpeed) { c->audio.timeRemapEnabled = true; c->audio.speedPercent.defaultValue = std::clamp(frac * 200.0, 10.0, 400.0); }
                            else c->audio.volumeDb.defaultValue = frac * 60.0 - 48.0;
                            break;
                        }
                    }
                } else if (state.slippingClip) {
                    if (Clip* c = state.project.sequence.FindClipById(state.activeClipId)) {
                        SlipClip(state.project, state.activeClipId, (state.dragOrigSourceIn - ((curT - state.dragGrabOffset) - state.dragOrigStart)) - c->sourceIn);
                        state.trimPreview.active = true;
                        state.trimPreview.modeLabel = "SLIP";
                        state.trimPreview.leftAssetId = c->assetId;
                        state.trimPreview.leftMediaTick = c->sourceIn;
                        state.trimPreview.leftLabel = "IN";
                        state.trimPreview.rightAssetId = c->assetId;
                        state.trimPreview.rightMediaTick = c->sourceIn + c->duration;
                        state.trimPreview.rightLabel = "OUT";
                        state.trimPreview.deltaTicks = c->sourceIn - state.dragOrigSourceIn;
                    }
                } else if (state.trimmingLeft || state.trimmingRight) {
                    const TickTime st = snapFn(curT); const bool isL = state.trimmingLeft;
                    if (state.tool == ToolMode::RippleEdit) RippleEditEdge(state.project, state.activeClipId, isL, st);
                    else if (state.tool == ToolMode::RollingEdit) RollingEditEdge(state.project, state.activeClipId, isL, st);
                    else if (state.tool == ToolMode::RateStretch) RateStretchClip(state.project, state.activeClipId, isL, st);
                    else if (isL) TrimClipLeft(state.project, state.activeClipId, st, state.linkedSelection);
                    else TrimClipRight(state.project, state.activeClipId, st, state.linkedSelection);

                    Track* tr = nullptr; int ci = -1;
                    if (Clip* c = state.project.sequence.FindClipById(state.activeClipId, &tr, &ci); c && tr) {
                        state.trimPreview.active = true;
                        state.trimPreview.modeLabel = (state.tool == ToolMode::RippleEdit) ? "RIPPLE TRIM"
                                                    : (state.tool == ToolMode::RollingEdit) ? "ROLLING EDIT"
                                                    : (state.tool == ToolMode::RateStretch) ? "RATE STRETCH" : "TRIM";
                        const Clip* outC = isL ? ((ci > 0) ? &tr->clips[ci - 1] : nullptr) : c;
                        const Clip* inC = isL ? c : ((ci + 1 < static_cast<int>(tr->clips.size())) ? &tr->clips[ci + 1] : nullptr);
                        state.trimPreview.leftAssetId = outC ? outC->assetId : 0;
                        state.trimPreview.leftMediaTick = outC ? (outC->sourceIn + outC->duration) : 0;
                        state.trimPreview.leftLabel = "OUT";
                        state.trimPreview.rightAssetId = inC ? inC->assetId : 0;
                        state.trimPreview.rightMediaTick = inC ? inC->sourceIn : 0;
                        state.trimPreview.rightLabel = "IN";
                        state.trimPreview.deltaTicks = isL ? (c->timelineStart - state.dragOrigStart) : (c->TimelineEnd() - state.dragOrigEnd);
                    }
                } else if (state.draggingClip) {
                    const TickTime st = snapFn(std::max<TickTime>(0, curT - state.dragGrabOffset));
                    Track* curTr = nullptr;
                    if (state.project.sequence.FindClipById(state.activeClipId, &curTr) && curTr) {
                        int dstTrackIdx = -1;
                        for (const auto& s : slots) { if (s.track->type == curTr->type && mouse.y >= s.y && mouse.y <= s.y + s.h) { dstTrackIdx = s.trackIdx; break; } }
                        if (dstTrackIdx >= 0) MoveClipToTrack(state.project, state.activeClipId, st, dstTrackIdx, state.linkedSelection);
                        else MoveClip(state.project, state.activeClipId, st, state.linkedSelection);
                    }
                }
                state.MarkAudioDirty();
            }
        } else {
            state.draggingClip = state.trimmingLeft = state.trimmingRight = state.slippingClip = state.draggingRubberband = false;
            state.activeClipId = 0; state.dragSnapshotPushed = false;
            state.trimPreview.active = false;
        }
    }

    if (state.marqueeActive) {
        if (ImGui::IsMouseDown(0)) {
            AutoScrollEdge(state.timelineScrollTick, state.timelineSecPerPx, mouse.x, paneX, paneRightX, io.DeltaTime);
            state.marqueeCurX = mouse.x; state.marqueeCurY = mouse.y;
            const float x0 = std::min(state.marqueeStartX, state.marqueeCurX), x1 = std::max(state.marqueeStartX, state.marqueeCurX);
            const float y0 = std::min(state.marqueeStartY, state.marqueeCurY), y1 = std::max(state.marqueeStartY, state.marqueeCurY);
            dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), kColSelectionBox);
            dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), kColSelectionEdge, 0.0f, 0, 1.0f);
            const TickTime t0 = XToTick(x0, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
            const TickTime t1 = XToTick(x1, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
            state.selectedClipIds.clear();
            for (const auto& s : slots) {
                if (s.y + s.h < y0 || s.y > y1) continue;
                const auto [ib, ie] = s.track->FindVisibleRange(t0, t1);
                for (size_t i = ib; i < ie; ++i) { state.selectedClipIds.insert(s.track->clips[i].id); state.primarySelectedClipId = s.track->clips[i].id; }
            }
        } else state.marqueeActive = false;
    }

    if (state.snapActive) {
        const float sx = TickToX(state.snapLineTick, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
        dl->AddLine(ImVec2(sx, tracksTopY), ImVec2(sx, tracksBotY), kColSnapLine, 1.4f);
    }
    if (state.tool == ToolMode::Razor && hovered && mouse.x >= paneX && mouse.y >= tracksTopY) {
        dl->AddLine(ImVec2(mouse.x, tracksTopY), ImVec2(mouse.x, tracksBotY), kColRazorLine, 1.1f);
    }

    dl->PopClipRect();

    // ---------- Top Ruler, 2px Yellow/Green Render Bar, Markers & Square-Top Blue Playhead ----------
    dl->AddRectFilled(origin, ImVec2(paneX, tracksTopY), kColBgHeader);
    dl->AddRectFilled(ImVec2(paneX, origin.y), ImVec2(origin.x + totalW, tracksTopY), kColBgHeader);
    dl->AddLine(ImVec2(origin.x, tracksTopY), ImVec2(origin.x + totalW, tracksTopY), kColBorder);

    // Top-left blue timecode + bottom-row monochrome toolbar icons
    dl->AddText(ImVec2(origin.x + 12.0f, origin.y + 4.0f), kColAccentBright,
                FormatTimecode(state.playhead, state.project.sequence.fps).c_str());
    if (inRect(ImVec2(origin.x + 8.0f, origin.y + 2.0f), ImVec2(origin.x + 100.0f, origin.y + 20.0f))) {
        ImGui::SetTooltip("Playhead Position");
    }

    auto tbIcon = [&](float ox, const char* tip, bool active, UiIcon pIcon, void (*fn)(ImDrawList*, ImVec2, float, ImU32)) -> bool {
        const ImVec2 b0(origin.x + ox, origin.y + 22.0f);
        const ImVec2 b1(b0.x + 20.0f, b0.y + 18.0f);
        const bool inB = hovered && mouse.x >= b0.x && mouse.x <= b1.x && mouse.y >= b0.y && mouse.y <= b1.y;
        if (inB) dl->AddRectFilled(b0, b1, kColBgHover, 2.5f);
        const ImU32 tint = active ? kColAccentBright : (inB ? kColTextBright : kColText);
        const ImVec2 c((b0.x + b1.x) * 0.5f, (b0.y + b1.y) * 0.5f);
        if (!DrawUiIcon(dl, state.assets, pIcon, c, 14.5f, tint)) {
            fn(dl, c, 5.8f, tint);
        }
        if (inB && tip) ImGui::SetTooltip("%s", tip);
        return inB && ImGui::IsMouseClicked(0);
    };
    if (tbIcon(10.0f,  "Insert and Overwrite Sequences as Nests or Individual Clips", false, UiIcon::Insert, icons::DrawInsertIcon)) {}
    if (tbIcon(36.0f,  "Snap in Timeline (S)", state.snapEnabled, UiIcon::Snap, icons::DrawMagnet)) state.snapEnabled = !state.snapEnabled;
    if (tbIcon(62.0f,  "Linked Selection", state.linkedSelection, UiIcon::LinkedSelection, icons::DrawLink)) state.linkedSelection = !state.linkedSelection;
    if (tbIcon(88.0f,  "Add Marker (M)", false, UiIcon::AddMarker, icons::DrawMarker)) { state.history.PushSnapshot(state.project); AddOrToggleMarker(state.project, state.playhead); }
    if (tbIcon(114.0f, "Timeline Display Settings", false, UiIcon::Wrench, icons::DrawWrench)) ImGui::OpenPopup("##TlDisplayMenu");

    if (ImGui::BeginPopup("##TlDisplayMenu")) {
        ImGui::MenuItem("Show Video Thumbnails", nullptr, &state.showVideoThumbnails);
        ImGui::MenuItem("Show Video Keyframes", nullptr, &state.showClipKeyframes);
        ImGui::MenuItem("Show Video Names", nullptr, &state.showVideoNames);
        ImGui::Separator();
        ImGui::MenuItem("Show Audio Waveform", nullptr, &state.showAudioWaveforms);
        ImGui::MenuItem("Show Audio Keyframes", nullptr, &state.showAudioKeyframes);
        ImGui::Separator();
        ImGui::MenuItem("Show FX Badges", nullptr, &state.showFxBadges);
        ImGui::MenuItem("Composite Preview During Trim", nullptr, &state.compositePreviewDuringTrim);
        ImGui::Separator();
        if (ImGui::MenuItem("Minimize All Tracks")) {
            for (auto& t : state.project.sequence.videoTracks) t.heightPx = 26.0f;
            for (auto& t : state.project.sequence.audioTracks) t.heightPx = 28.0f;
        }
        if (ImGui::MenuItem("Expand All Tracks")) {
            for (auto& t : state.project.sequence.videoTracks) t.heightPx = 42.0f;
            for (auto& t : state.project.sequence.audioTracks) t.heightPx = 68.0f;
        }
        ImGui::EndPopup();
    }

    // Adaptive major + dense minor ruler ticks (ticks sit ABOVE the 2px flush yellow render bar)
    const double rawStepSec = std::max(0.05, state.timelineSecPerPx * 92.0);
    const double choices[] = { 0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0, 900.0, 1200.0, 1800.0, 3600.0 };
    double majorSec = 3600.0;
    for (double cs : choices) { if (cs >= rawStepSec) { majorSec = cs; break; } }
    while (majorSec < rawStepSec && majorSec < 86400.0) majorSec *= 2.0;
    const double startSec = std::floor(TicksToSeconds(visStart) / majorSec) * majorSec;
    const double endSec = TicksToSeconds(visEnd) + majorSec;
    dl->PushClipRect(ImVec2(paneX, origin.y), ImVec2(paneRightX, tracksTopY), true);
    int rulerGuard = 0;
    for (double s = startSec; s <= endSec && rulerGuard < 2000; s += majorSec, ++rulerGuard) {
        const float tx = TickToX(SecondsToTicks(s), state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
        if (tx >= paneX && tx <= paneRightX) {
            dl->AddLine(ImVec2(tx, tracksTopY - 14.0f), ImVec2(tx, tracksTopY - 2.0f), kColTextBright);
            dl->AddText(ImVec2(tx + 3.0f, origin.y + 8.0f), kColTextDim, FormatTimecode(SecondsToTicks(s), state.project.sequence.fps).c_str());
        }
        for (int m = 1; m < 10; ++m) {
            const float mx = TickToX(SecondsToTicks(s + majorSec * m / 10.0), state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
            if (mx >= paneX && mx <= paneRightX) {
                const float th = (m == 5) ? 8.0f : 4.5f;
                dl->AddLine(ImVec2(mx, tracksTopY - 2.0f - th), ImVec2(mx, tracksTopY - 2.0f), kColTextDim);
            }
        }
    }

    // Flush 2px yellow render bar at exact bottom seam of ruler
    for (const auto& tr : state.project.sequence.videoTracks) {
        const auto [ib, ie] = tr.FindVisibleRange(visStart, visEnd);
        for (size_t i = ib; i < ie; ++i) {
            const float x0 = std::max(paneX, TickToX(tr.clips[i].timelineStart, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX));
            const float x1 = std::min(paneRightX, TickToX(tr.clips[i].TimelineEnd(), state.timelineScrollTick, state.timelineSecPerPx, tickOriginX));
            if (x1 > x0) dl->AddRectFilled(ImVec2(x0, tracksTopY - 2.0f), ImVec2(x1, tracksTopY), kColRenderYellow);
        }
    }

    for (const auto& mk : state.project.sequence.markers) {
        const float mx = TickToX(mk.tick, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
        if (mx < paneX || mx > paneRightX) continue;
        icons::DrawMarker(dl, ImVec2(mx, tracksTopY - 7.0f), 4.6f, kColMarkerGreen);
    }
    dl->PopClipRect();

    // Unified 11x16px pentagon/shield playhead cap + stem sharing exact phX (never separates)
    const float phX = TickToX(state.playhead, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
    if (phX >= paneX - 6.0f && phX <= paneRightX + 6.0f) {
        dl->PushClipRect(ImVec2(paneX, origin.y), ImVec2(paneRightX, tracksBotY), true);
        dl->AddLine(ImVec2(phX, tracksTopY - 2.0f), ImVec2(phX, tracksBotY), kColPlayhead, 1.5f);
        ImVec2 phCap[5] = {
            { phX - 5.5f, tracksTopY - 17.0f }, { phX + 5.5f, tracksTopY - 17.0f },
            { phX + 5.5f, tracksTopY - 7.0f },  { phX, tracksTopY - 1.0f },
            { phX - 5.5f, tracksTopY - 7.0f },
        };
        dl->AddConvexPolyFilled(phCap, 5, kColPlayhead);
        dl->AddPolyline(phCap, 5, IM_COL32(115, 185, 255, 200), ImDrawFlags_Closed, 1.0f);
        dl->PopClipRect();
    }

    // Two vertical hollow-circle scrollbars (12px wide: Video zone + Audio zone)
    const float sbX = origin.x + totalW - 12.0f;
    const float sbCx = sbX + 6.0f;
    dl->AddRectFilled(ImVec2(sbX, tracksTopY), ImVec2(origin.x + totalW, tracksBotY), IM_COL32(20, 20, 22, 255));
    dl->AddLine(ImVec2(sbX, tracksTopY), ImVec2(sbX, tracksBotY), kColBorder);
    auto drawVScroll = [&](float y0, float y1) {
        if (y1 - y0 < 28.0f) return;
        const float ty0 = y0 + 8.0f;
        const float ty1 = y1 - 8.0f;
        dl->AddRectFilled(ImVec2(sbCx - 2.5f, ty0), ImVec2(sbCx + 2.5f, ty1), IM_COL32(58, 58, 62, 255), 2.5f);
        dl->AddCircleFilled(ImVec2(sbCx, ty0), 4.0f, IM_COL32(28, 28, 30, 255), 10);
        dl->AddCircle(ImVec2(sbCx, ty0), 4.0f, IM_COL32(158, 158, 162, 255), 10, 1.2f);
        dl->AddCircleFilled(ImVec2(sbCx, ty1), 4.0f, IM_COL32(28, 28, 30, 255), 10);
        dl->AddCircle(ImVec2(sbCx, ty1), 4.0f, IM_COL32(158, 158, 162, 255), 10, 1.2f);
    };
    drawVScroll(tracksTopY, vaDividerY);
    drawVScroll(vaDividerY + 2.0f, tracksBotY);

    // Floating red Voice-Over status banner
    if (state.voBannerTimer > 0.0 && !state.voBannerText.empty()) {
        const ImVec2 tSz = ImGui::CalcTextSize(state.voBannerText.c_str());
        const float bw = tSz.x + 42.0f;
        const float bh = 26.0f;
        const ImVec2 bp0(paneX + (paneW - bw) * 0.5f, tracksBotY - bh - 12.0f);
        const ImVec2 bp1(bp0.x + bw, bp0.y + bh);
        dl->AddRectFilled(bp0, bp1, IM_COL32(158, 34, 34, 240), 12.0f);
        dl->AddRect(bp0, bp1, IM_COL32(232, 76, 76, 255), 12.0f, 0, 1.0f);
        if (!DrawUiIcon(dl, state.assets, UiIcon::Mic, ImVec2(bp0.x + 15.0f, bp0.y + bh * 0.5f), 13.0f, IM_COL32_WHITE)) {
            icons::DrawMicIcon(dl, ImVec2(bp0.x + 15.0f, bp0.y + bh * 0.5f), 5.2f, IM_COL32_WHITE);
        }
        dl->AddText(ImVec2(bp0.x + 28.0f, bp0.y + (bh - tSz.y) * 0.5f), IM_COL32_WHITE, state.voBannerText.c_str());
    }

    if (ImGui::IsWindowFocused()) {
        icons::DrawFocusBorder(dl, origin, ImVec2(origin.x + totalW, origin.y + totalH));
    }

    dl->AddLine(ImVec2(paneX, origin.y), ImVec2(paneX, tracksBotY), kColBorder);

    // Bottom zoom/scroll rail
    dl->AddRectFilled(ImVec2(origin.x, tracksBotY), ImVec2(paneX, origin.y + totalH), kColBgHeader);
    icons::DrawZoomScrollRail(
        "tlRail", dl, ImVec2(paneX, tracksBotY), viewPaneW, kBottomRailH,
        std::max<TickTime>(kTicksPerSecond * 15, state.project.sequence.Duration() + kTicksPerSecond * 3),
        state.timelineScrollTick, state.timelineSecPerPx, viewPaneW, maxSecPerPx,
        state.tlRailDragMode, state.tlRailDragStartX, state.tlRailOrigScroll, state.tlRailOrigSecPerPx,
        state.tlRailOrigTotalSec);

    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace kinetik::ui

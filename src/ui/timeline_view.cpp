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

constexpr float kTrackGap        = 1.0f;
constexpr float kEdgeGrabPx      = 7.0f;
constexpr float kTimelineLeftPad = 6.0f;
constexpr float kExpandedTrackH  = 46.0f; // taller tracks also show names, keyframe lines and stream tags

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
    ImU32 axisColL,
    ImU32 axisColR)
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
    const float amp = chH * 0.40f;

    const bool isMuted = (clip.disabled || clip.audio.muted || trackMuted);
    if (isMuted) {
        const ImU32 r = (waveCol >> IM_COL32_R_SHIFT) & 0xFF;
        const ImU32 g = (waveCol >> IM_COL32_G_SHIFT) & 0xFF;
        const ImU32 b = (waveCol >> IM_COL32_B_SHIFT) & 0xFF;
        waveCol = IM_COL32(r, g, b, 92);
    }
    const ImU32 clipRed = IM_COL32(255, 82, 82, isMuted ? 110 : 240);

    // Zero line of each channel
    dl->AddRectFilled(ImVec2(xStart, std::floor(midL)), ImVec2(xEnd, std::floor(midL) + 1.0f), axisColL);
    dl->AddRectFilled(ImVec2(xStart, std::floor(midR)), ImVec2(xEnd, std::floor(midR) + 1.0f), axisColR);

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
    const float kHeaderWidth = Px(205.0f);
    const float kRulerHeight = Px(55.0f);
    const float kBottomRailH = Px(17.0f);
    const float kVScrollW = Px(28.0f);
    const float kInset = Px(13.0f); // left margin of track headers and rails
    const bool isEmptyTimeline = state.timelineClosed || (!state.sequenceActive && !state.HasAnyClips());
    const std::string tlTitle = isEmptyTimeline
                                    ? "Timeline: (no sequences)###Timeline"
                                    : (state.project.sequence.name + "###Timeline");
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
                state.timelineClosed = false;
                TryAppendAssetWithMismatchCheck(state, assetId, state.HasAnyClips() ? state.project.sequence.Duration() : 0);
            }
            ImGui::EndDragDropTarget();
        }
        const char* prompt = "Drop media here to create a sequence.";
        const ImVec2 pSz = ImGui::CalcTextSize(prompt);
        dl->AddText(ImVec2(origin.x + (totalW - pSz.x) * 0.5f, origin.y + (totalH - pSz.y) * 0.5f), kColTextMuted, prompt);
        ImGui::End();
        ImGui::PopStyleVar();
        return;
    }

    const float paneX = origin.x + kHeaderWidth;
    const float tickOriginX = paneX + kTimelineLeftPad;
    const float paneRightX = origin.x + totalW - kVScrollW;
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
    // The V/A divider rests near the middle; video tracks stack upwards from it.
    const float mixH = Px(41.0f);
    const float kDividerH = Px(4.0f);
    const float zoneH = tracksBotY - tracksTopY;
    float videoH = 0.0f, audioH = 0.0f;
    for (const auto& t : state.project.sequence.videoTracks) videoH += t.heightPx + kTrackGap;
    for (const auto& t : state.project.sequence.audioTracks) audioH += t.heightPx + kTrackGap;
    const float contentH = videoH + kDividerH + audioH + mixH;
    const float topPad = std::round(std::clamp(zoneH * 0.497f - videoH, 0.0f, std::max(0.0f, zoneH - contentH)));
    state.timelineScrollY = std::clamp(state.timelineScrollY, 0.0f, std::max(0.0f, contentH - zoneH));
    float curY = std::round(tracksTopY + topPad - state.timelineScrollY);
    const float firstLineY = curY - 1.0f;
    for (int i = static_cast<int>(state.project.sequence.videoTracks.size()) - 1; i >= 0; --i) {
        Track& tr = state.project.sequence.videoTracks[i];
        slots.push_back({ &tr, i, true, curY, tr.heightPx });
        curY += tr.heightPx + kTrackGap;
    }
    const float vaDividerY = curY;
    curY += kDividerH;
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
    dl->PushClipRect(ImVec2(origin.x, tracksTopY), ImVec2(origin.x + totalW, tracksBotY), true);
    if (!slots.empty()) dl->AddRectFilled(ImVec2(origin.x + kInset, firstLineY), ImVec2(paneRightX, firstLineY + 1.0f), kColBorder);
    for (const auto& s : slots) {
        if (s.y + s.h < tracksTopY || s.y > tracksBotY) continue;
        Track& tr = *s.track;
        dl->AddRectFilled(ImVec2(origin.x + kInset, s.y + s.h), ImVec2(paneRightX, s.y + s.h + 1.0f), kColBorder);

        const bool inHeader = hovered && mouse.x >= origin.x && mouse.x < paneX && mouse.y >= s.y && mouse.y <= s.y + s.h && mouse.y >= tracksTopY;
        const bool onResizeEdge = hovered && mouse.x >= origin.x && mouse.x < paneX && std::fabs(mouse.y - (s.y + s.h)) <= 3.0f;
        if (onResizeEdge) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);

        const bool expanded = s.h >= kExpandedTrackH + 8.0f;
        const float cy = std::round(expanded ? s.y + Px(18.0f) : s.y + s.h * 0.5f);
        const float midY = s.y + s.h * 0.5f;
        const float ctlR = Px(10.0f);
        auto hot = [&](float ox) { return inHeader && !onResizeEdge && std::fabs(mouse.x - (origin.x + Px(ox))) <= ctlR && std::fabs(mouse.y - cy) <= ctlR; };
        auto icon = [&](float ox, UiIcon ic, float size, ImU32 col, const char* tip) {
            const bool h = hot(ox);
            DrawUiIcon(dl, state.assets, ic, ImVec2(origin.x + Px(ox), cy), Px(size), h ? kColTextBright : col);
            if (h && state.prefs.showTooltips) ImGui::SetTooltip("%s", tip);
            return h && ImGui::IsMouseClicked(0);
        };
        auto letter = [&](float ox, const char* txt, bool on, ImU32 onCol, const char* tip) {
            const bool h = hot(ox);
            const ImVec2 c(origin.x + Px(ox), cy);
            if (on) dl->AddRectFilled(ImVec2(c.x - Px(8.0f), c.y - Px(8.0f)), ImVec2(c.x + Px(8.0f), c.y + Px(8.0f)), onCol, Px(2.0f));
            DrawTextAt(dl, nullptr, kFontSmall, c.x, c.y, on ? IM_COL32(20, 20, 20, 255) : (h ? kColTextBright : kColTextMuted), txt, 0.5f);
            if (h && state.prefs.showTooltips) ImGui::SetTooltip("%s", tip);
            return h && ImGui::IsMouseClicked(0);
        };
        // Source-patch and track-target columns: a blue pill when on, plain (or no) label when off.
        auto pill = [&](float ox, bool on, bool showOff, const char* tip) {
            const ImVec2 a(origin.x + Px(ox), s.y), b(origin.x + Px(ox + 24.0f), s.y + s.h);
            const bool h = inHeader && !onResizeEdge && mouse.x >= a.x && mouse.x <= b.x;
            if (on) dl->AddRectFilled(a, b, kColTrackBlue, Px(4.0f));
            else if (h) dl->AddRectFilled(a, b, kColBgHover, Px(4.0f));
            if (on || showOff || h) DrawTextAt(dl, on ? state.boldFont : nullptr, kFontSmall, (a.x + b.x) * 0.5f, midY, on ? IM_COL32_WHITE : kColTextDim, tr.name.c_str(), 0.5f);
            if (h && state.prefs.showTooltips) ImGui::SetTooltip("%s", tip);
            return h && ImGui::IsMouseClicked(0);
        };

        if (pill(13.0f, tr.sourcePatch, false, "Source Patching for Inserts and Overwrites")) {
            const bool was = tr.sourcePatch;
            for (auto& t : s.isVideo ? state.project.sequence.videoTracks : state.project.sequence.audioTracks) t.sourcePatch = false;
            tr.sourcePatch = !was;
        }
        if (icon(51.0f, tr.locked ? UiIcon::Lock : UiIcon::Unlock, 16.0f, tr.locked ? kColRubberAmber : kColIcon, "Toggle Track Lock")) tr.locked = !tr.locked;
        if (pill(61.0f, tr.targeted, true, "Toggle Track Targeting")) tr.targeted = !tr.targeted;
        if (icon(98.5f, tr.syncLock ? UiIcon::SyncLock : UiIcon::SyncLockOff, 14.0f, kColIcon, "Toggle Sync Lock")) tr.syncLock = !tr.syncLock;
        if (s.isVideo) {
            if (icon(121.0f, tr.visible ? UiIcon::EyeOn : UiIcon::EyeOff, 14.0f, tr.visible ? IM_COL32(200, 200, 200, 255) : kColTextMuted, "Toggle Track Output")) tr.visible = !tr.visible;
        } else {
            if (letter(121.0f, "M", tr.muted, IM_COL32(64, 170, 88, 255), "Mute Track")) { tr.muted = !tr.muted; state.MarkAudioDirty(); }
            if (letter(145.0f, "S", tr.solo, IM_COL32(218, 178, 42, 255), "Solo Track")) { tr.solo = !tr.solo; state.MarkAudioDirty(); }
            if (icon(169.0f, UiIcon::Mic, 16.0f, IM_COL32(120, 120, 120, 255), "Voice-Over Record")) {
                state.voBannerText = "No microphone found";
                state.voBannerTimer = 3.0;
                state.SetToast("Voice-Over: No microphone found", 2.0, "Warning");
            }
        }
        if (expanded) {
            const std::string& sub = tr.displayName.empty() ? tr.name : tr.displayName;
            DrawTextAt(dl, nullptr, kFontSmall, origin.x + Px(91.0f), cy + Px(20.0f), kColTextDim, sub.c_str());
        }

        if (onResizeEdge && ImGui::IsMouseClicked(0)) {
            state.resizingTrack = true; state.resizeTrackType = tr.type; state.resizeTrackIdx = s.trackIdx;
            state.resizeStartY = mouse.y; state.resizeOrigH = s.h;
        }
        if (inHeader && ImGui::IsMouseClicked(1)) {
            ctxTrackIdx = s.trackIdx; ctxTrackType = tr.type;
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

    dl->AddRectFilled(ImVec2(origin.x, vaDividerY), ImVec2(origin.x + totalW - Px(14.0f), vaDividerY + kDividerH), IM_COL32(45, 45, 45, 255));

    // Master "Mix" row below the last audio track
    if (curY < tracksBotY) {
        const float mixCy = std::round(curY + mixH * 0.5f);
        dl->AddRectFilled(ImVec2(origin.x + kInset, curY + mixH - 1.0f), ImVec2(paneRightX, curY + mixH), IM_COL32(38, 38, 38, 255));
        DrawUiIcon(dl, state.assets, UiIcon::Unlock, ImVec2(origin.x + Px(51.0f), mixCy), Px(16.0f), kColIcon);
        DrawTextAt(dl, nullptr, kFontSmall, origin.x + Px(65.0f), mixCy, kColTextDim, "Mix");
        char mixDb[16];
        std::snprintf(mixDb, sizeof(mixDb), "%.1f", state.masterVolumeDb);
        DrawTextAt(dl, nullptr, kFontSmall, origin.x + Px(126.0f), mixCy, kColAccentBright, mixDb);
        const ImVec2 mixC(origin.x + Px(194.0f), mixCy);
        DrawUiIcon(dl, state.assets, UiIcon::MixCollapse, mixC, Px(12.0f), state.masterMuted ? kColMeterRed : kColIcon);
        if (inCircle(mixC, Px(9.0f))) {
            ImGui::SetTooltip("Mute Master Audio");
            if (ImGui::IsMouseClicked(0)) state.masterMuted = !state.masterMuted;
        }
    }
    dl->PopClipRect();

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
    const bool trackCtxOpen = ImGui::BeginPopup("##TrackCtx");
    ImGui::PopStyleVar();
    if (trackCtxOpen) {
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
            const float y0 = s.y;
            const float y1 = s.y + s.h;
            const bool expanded = s.h >= kExpandedTrackH;
            const bool sel = (state.selectedClipIds.count(c.id) > 0);
            const bool isLinkedAudio = (!s.isVideo && c.IsLinked());
            const bool isText = (s.isVideo && c.IsTextClip());
            const float clipR = std::min(state.prefs.clipCornerRadius, visW * 0.4f);

            ImU32 bodyCol = c.disabled ? kColClipDisabled
                                       : (isText ? (sel ? kColTextClipSel : kColTextClip)
                                                 : (s.isVideo ? (sel ? kColVideoClipSel : kColVideoClip)
                                                              : (isLinkedAudio ? (sel ? kColAudioLinkedSl : kColAudioLinked)
                                                                               : (sel ? kColAudioClipSel : kColAudioClip))));
            dl->AddRectFilled(ImVec2(visX0, y0), ImVec2(visX1, y1), bodyCol, clipR);

            // For unlinked audio-only clips (green SFX), give a crisp dark header band above waveform!
            const float audioHdrH = (!s.isVideo && !isLinkedAudio && expanded) ? 15.0f : 0.0f;
            if (audioHdrH > 0.0f) {
                dl->AddRectFilled(ImVec2(visX0, y0), ImVec2(visX1, y0 + audioHdrH), kColAudioHeader, clipR, ImDrawFlags_RoundCornersTop);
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
                                           isLinkedAudio ? kColWaveAxisL : IM_COL32(120, 176, 98, 255),
                                           isLinkedAudio ? kColWaveAxisR : IM_COL32(86, 136, 70, 255));
                }
            }

            if (expanded && (s.isVideo ? state.showClipKeyframes : state.showAudioKeyframes)) {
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

            // Video clip: name on the first line, poster frame flush left underneath
            const float videoHdrH = (s.isVideo && (y1 - y0) >= 34.0f) ? Px(16.0f) : 0.0f;
            if (videoHdrH > 0.0f && !isText && state.showVideoThumbnails && visW >= 54.0f) {
                auto tit = state.thumbSrvs.find(c.assetId);
                if (tit != state.thumbSrvs.end() && tit->second) {
                    const float ty0 = y0 + videoHdrH;
                    const float ty1 = y1 - 1.0f;
                    const float tw = std::min(visW - 2.0f, (ty1 - ty0) * 1.777f);
                    dl->AddImage(reinterpret_cast<ImTextureID>(tit->second.Get()), ImVec2(std::round(visX0), ty0), ImVec2(std::round(visX0 + tw), ty1));
                }
            }

            // Clip label (razor-clean contrast on video header strip and green audio headers)
            if (visW >= 34.0f && ((s.isVideo && state.showVideoNames) || audioHdrH > 0.0f)) {
                float textX = visX0 + Px(8.0f);
                const float hdrTop = y0;
                const float hdrH = (audioHdrH > 0.0f) ? audioHdrH : (videoHdrH > 0.0f ? videoHdrH : (y1 - y0));
                if (s.isVideo && state.showFxBadges && visW >= 54.0f && c.HasActiveEffects()) {
                    icons::DrawFxBadge(dl, ImVec2(visX0 + 3.0f, hdrTop + 1.0f), ImVec2(visX0 + 17.0f, hdrTop + 12.0f), true);
                    textX = visX0 + 21.0f;
                }
                dl->PushClipRect(ImVec2(textX, hdrTop), ImVec2(visX1 - 3.0f, hdrTop + hdrH), true);
                std::string label = isText ? (std::string("T  ") + (c.text.text.empty() ? "Text" : c.text.text))
                                           : (c.name + (s.isVideo && c.IsLinked() ? " [V]" : ""));
                if (c.reverseSpeed) label += " [R]";
                DrawTextAt(dl, nullptr, kFontSmall, textX, hdrTop + hdrH * 0.5f, IM_COL32(224, 232, 240, 255), label.c_str());
                dl->PopClipRect();
            } else if (!s.isVideo && visW >= 42.0f && expanded) {
                if (const MediaAsset* asset = state.project.FindAsset(c.assetId); asset && asset->audioStreamCount > 1) {
                    const std::string tag = "A" + std::to_string(c.audioStreamIndex + 1);
                    const ImVec2 tsz = ImGui::CalcTextSize(tag.c_str());
                    dl->AddRectFilled(ImVec2(visX0 + 3.0f, y0 + 2.0f), ImVec2(visX0 + 7.0f + tsz.x, y0 + 3.0f + tsz.y), IM_COL32(8, 24, 42, 195), 2.0f);
                    dl->AddText(ImVec2(visX0 + 5.0f, y0 + 2.5f), IM_COL32(214, 232, 255, 235), tag.c_str());
                }
            }

            if (sel) dl->AddRect(ImVec2(visX0, y0), ImVec2(visX1, y1), IM_COL32(236, 240, 244, 255), clipR);
            else dl->AddRectFilled(ImVec2(visX1 - 1.0f, y0), ImVec2(visX1, y1), IM_COL32(8, 24, 40, 200)); // visible cut between adjacent clips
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
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 6.0f));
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
            if (ImGui::MenuItem("Copy", "Ctrl+C")) state.clipboard = CopyClips(state.project, { state.selectedClipIds.begin(), state.selectedClipIds.end() });
            if (ImGui::MenuItem("Delete", "Del")) { state.history.PushSnapshot(state.project); DeleteClips(state.project, { state.selectedClipIds.begin(), state.selectedClipIds.end() }, state.linkedSelection); state.SelectSingleClip(0); state.MarkAudioDirty(); }
            if (ImGui::MenuItem("Ripple Delete", "Shift+Del")) { state.history.PushSnapshot(state.project); RippleDeleteClips(state.project, { state.selectedClipIds.begin(), state.selectedClipIds.end() }, state.linkedSelection); state.SelectSingleClip(0); state.MarkAudioDirty(); }
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);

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
            Clip* hitClip = nullptr; bool hitIsVideo = true; int hitTrackIdx = 0; float hitY0 = 0.0f, hitY1 = 0.0f; bool hitLeft = false, hitRight = false;
            for (const auto& s : slots) {
                if (mouse.y < s.y || mouse.y > s.y + s.h || s.track->locked) continue;
                const int idx = s.track->FindClipAt(clickT);
                if (idx >= 0) {
                    hitClip = &s.track->clips[idx]; hitIsVideo = s.isVideo; hitTrackIdx = s.trackIdx; hitY0 = s.y + 2.0f; hitY1 = s.y + s.h - 2.0f;
                    const float cx0 = TickToX(hitClip->timelineStart, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
                    const float cx1 = TickToX(hitClip->TimelineEnd(), state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
                    if (std::fabs(mouse.x - cx0) <= kEdgeGrabPx) hitLeft = true;
                    else if (std::fabs(mouse.x - cx1) <= kEdgeGrabPx) hitRight = true;
                    break;
                }
            }
            if (hitClip) {
                state.dragPendingSingleSelect = false;
                const bool useLink = (state.linkedSelection && !io.KeyAlt);
                if (io.KeyShift) {
                    const std::vector<EntityId> grp = useLink ? state.project.sequence.GetLinkedGroup(hitClip->id) : std::vector<EntityId>{ hitClip->id };
                    const bool removing = (state.selectedClipIds.count(hitClip->id) > 0);
                    for (EntityId gid : grp) {
                        if (removing) state.selectedClipIds.erase(gid);
                        else state.selectedClipIds.insert(gid);
                    }
                    state.primarySelectedClipId = removing ? (state.selectedClipIds.empty() ? 0 : *state.selectedClipIds.begin()) : hitClip->id;
                } else if (state.selectedClipIds.count(hitClip->id) > 0 && state.selectedClipIds.size() > 1) {
                    // Preserve multi-selection so dragging moves all selected clips together.
                    state.primarySelectedClipId = hitClip->id;
                    state.dragPendingSingleSelect = true;
                } else if (useLink) {
                    state.SelectClipGroup(hitClip->id);
                } else {
                    state.SelectSingleClip(hitClip->id);
                }
                state.activeClipId = hitClip->id; state.dragOrigStart = hitClip->timelineStart; state.dragOrigEnd = hitClip->TimelineEnd();
                state.dragOrigSourceIn = hitClip->sourceIn; state.dragGrabOffset = clickT - hitClip->timelineStart;
                state.dragOrigTrackIdx = hitTrackIdx;
                state.dragOrigTrackType = hitIsVideo ? TrackType::Video : TrackType::Audio;
                state.dragLastAppliedDelta = 0;
                state.dragLastVideoTrackDelta = 0;
                state.dragLastAudioTrackDelta = 0;
                state.dragSnapshotPushed = false; state.liveEditTooltip.clear();
                state.dragMouseDownX = mouse.x; state.dragMouseDownY = mouse.y;
                state.multiDragItems.clear();
                for (EntityId sid : state.selectedClipIds) {
                    Track* st = nullptr;
                    if (Clip* sc = state.project.sequence.FindClipById(sid, &st); sc && st) {
                        const auto& trList = (st->type == TrackType::Video) ? state.project.sequence.videoTracks : state.project.sequence.audioTracks;
                        int sti = 0;
                        for (size_t k = 0; k < trList.size(); ++k) { if (trList[k].id == st->id) { sti = static_cast<int>(k); break; } }
                        state.multiDragItems.push_back({ sid, st->type, sti, sc->timelineStart });
                    }
                }
                const float rbY = RubberbandY(*hitClip, hitIsVideo, hitY0, hitY1);
                if (state.tool == ToolMode::Select && !hitLeft && !hitRight && state.showClipKeyframes &&
                    hitClip->overlayMode != ClipOverlayMode::None && (hitY1 - hitY0) >= kExpandedTrackH - 4.0f && std::fabs(mouse.y - rbY) <= 4.0f) state.draggingRubberband = true;
                else if (state.tool == ToolMode::Slip) state.slippingClip = true;
                else if (hitLeft || hitRight) { state.trimmingLeft = hitLeft; state.trimmingRight = hitRight; }
                else state.draggingClip = true;
            } else {
                if (!io.KeyShift) state.SelectSingleClip(0);
                state.marqueeBaseSelection = io.KeyShift ? state.selectedClipIds : std::unordered_set<EntityId>{};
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
                    const TickTime newAnchor = snapFn(std::max<TickTime>(0, curT - state.dragGrabOffset));
                    const TickTime wantDelta = newAnchor - state.dragOrigStart;
                    int wantTrackDelta = 0;
                    for (const auto& s : slots) {
                        if (s.track->type == state.dragOrigTrackType && mouse.y >= s.y && mouse.y <= s.y + s.h) {
                            wantTrackDelta = s.trackIdx - state.dragOrigTrackIdx;
                            break;
                        }
                    }
                    const int wantVDelta = (state.dragOrigTrackType == TrackType::Video) ? wantTrackDelta : wantTrackDelta;
                    const int wantADelta = (state.dragOrigTrackType == TrackType::Audio) ? wantTrackDelta : wantTrackDelta;
                    const TickTime incTick = wantDelta - state.dragLastAppliedDelta;
                    const int incV = wantVDelta - state.dragLastVideoTrackDelta;
                    const int incA = wantADelta - state.dragLastAudioTrackDelta;
                    if (incTick != 0 || incV != 0 || incA != 0) {
                        std::vector<EntityId> moveIds(state.selectedClipIds.begin(), state.selectedClipIds.end());
                        if (moveIds.empty()) moveIds.push_back(state.activeClipId);
                        if (MoveClips(state.project, moveIds, incTick, incV, incA, state.linkedSelection && !io.KeyAlt)) {
                            state.dragLastAppliedDelta += incTick;
                            state.dragLastVideoTrackDelta += incV;
                            state.dragLastAudioTrackDelta += incA;
                        }
                    }
                }
                state.MarkAudioDirty();
            }
        } else {
            if (state.dragPendingSingleSelect && !state.dragSnapshotPushed && state.activeClipId != 0) {
                if (state.linkedSelection && !io.KeyAlt) state.SelectClipGroup(state.activeClipId);
                else state.SelectSingleClip(state.activeClipId);
            }
            state.dragPendingSingleSelect = false;
            state.draggingClip = state.trimmingLeft = state.trimmingRight = state.slippingClip = state.draggingRubberband = false;
            state.activeClipId = 0; state.dragSnapshotPushed = false;
            state.multiDragItems.clear();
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
            state.selectedClipIds = state.marqueeBaseSelection;
            const bool useLink = (state.linkedSelection && !io.KeyAlt);
            for (const auto& s : slots) {
                if (s.y + s.h < y0 || s.y > y1) continue;
                const auto [ib, ie] = s.track->FindVisibleRange(t0, t1);
                for (size_t i = ib; i < ie; ++i) {
                    const EntityId cid = s.track->clips[i].id;
                    if (useLink) {
                        for (EntityId gid : state.project.sequence.GetLinkedGroup(cid)) state.selectedClipIds.insert(gid);
                    } else {
                        state.selectedClipIds.insert(cid);
                    }
                    state.primarySelectedClipId = cid;
                }
            }
        } else {
            state.marqueeActive = false;
            state.marqueeBaseSelection.clear();
        }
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
    dl->AddRectFilled(origin, ImVec2(origin.x + totalW, tracksTopY), kColBgHeader);
    dl->AddRectFilled(ImVec2(origin.x + kInset, origin.y + Px(52.0f)), ImVec2(paneX, origin.y + Px(52.0f) + 1.0f), kColBorder);

    // Blue timecode above the toolbar
    DrawTextAt(dl, state.boldFont, kFontTc, origin.x + Px(17.0f), origin.y + Px(14.0f), kColAccentBright,
               FormatTimecode(state.playhead, state.project.sequence.fps).c_str());
    if (state.prefs.showTooltips && inRect(ImVec2(origin.x + Px(13.0f), origin.y + Px(3.0f)), ImVec2(origin.x + Px(100.0f), origin.y + Px(23.0f)))) {
        ImGui::SetTooltip("Playhead Position");
    }

    auto tbIcon = [&](int slot, const char* tip, bool active, UiIcon ic) -> bool {
        const ImVec2 c(origin.x + Px(25.0f + 32.0f * static_cast<float>(slot)), origin.y + Px(37.0f));
        const ImVec2 b0(c.x - Px(12.0f), c.y - Px(12.0f));
        const ImVec2 b1(c.x + Px(12.0f), c.y + Px(12.0f));
        const bool inB = inRect(b0, b1);
        if (active) dl->AddRectFilled(b0, b1, inB ? IM_COL32(88, 88, 88, 255) : kColBtnActive, Px(4.0f));
        else if (inB) dl->AddRectFilled(b0, b1, kColBgHover, Px(4.0f));
        DrawUiIcon(dl, state.assets, ic, c, Px(16.0f), (active || inB) ? IM_COL32(222, 222, 222, 255) : kColIcon);
        if (inB && tip && state.prefs.showTooltips) ImGui::SetTooltip("%s", tip);
        return inB && ImGui::IsMouseClicked(0);
    };
    static bool s_insertAsNest = true;
    if (tbIcon(0, "Insert and Overwrite Sequences as Nests or Individual Clips", s_insertAsNest, UiIcon::NestSequence)) s_insertAsNest = !s_insertAsNest;
    if (tbIcon(1, "Snap in Timeline (S)", state.snapEnabled, UiIcon::Snap)) state.snapEnabled = !state.snapEnabled;
    if (tbIcon(2, "Linked Selection", state.linkedSelection, UiIcon::LinkedSelection)) state.linkedSelection = !state.linkedSelection;
    if (tbIcon(3, "Caption Track Options", false, UiIcon::CaptionTracks)) state.SetToast("Caption tracks aren't available in Kinetik yet", 2.0);
    if (tbIcon(4, "Add Marker (M)", false, UiIcon::AddMarker)) { state.history.PushSnapshot(state.project); AddOrToggleMarker(state.project, state.playhead); }
    if (tbIcon(5, "Timeline Display Settings", false, UiIcon::Wrench) || state.openTimelinePanelMenu) {
        state.openTimelinePanelMenu = false;
        ImGui::OpenPopup("##TlDisplayMenu");
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 6.0f));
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
            for (auto& t : state.project.sequence.videoTracks) t.heightPx = 40.0f;
            for (auto& t : state.project.sequence.audioTracks) t.heightPx = 40.0f;
        }
        if (ImGui::MenuItem("Expand All Tracks")) {
            for (auto& t : state.project.sequence.videoTracks) t.heightPx = 68.0f;
            for (auto& t : state.project.sequence.audioTracks) t.heightPx = 68.0f;
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);

    // Adaptive major + dense minor ruler ticks (ticks sit ABOVE the 2px flush yellow render bar)
    const double rawStepSec = std::max(0.05, state.timelineSecPerPx * Px(72.0f));
    const double choices[] = { 0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0, 900.0, 1200.0, 1800.0, 3600.0 };
    double majorSec = 3600.0;
    for (double cs : choices) { if (cs >= rawStepSec) { majorSec = cs; break; } }
    while (majorSec < rawStepSec && majorSec < 86400.0) majorSec *= 2.0;
    const double startSec = std::floor(TicksToSeconds(visStart) / majorSec) * majorSec;
    const double endSec = TicksToSeconds(visEnd) + majorSec;
    const float majorPx = static_cast<float>(majorSec / state.timelineSecPerPx);
    int minorDiv = 5;
    for (int d : { 20, 15, 10 }) { if (majorPx / static_cast<float>(d) >= 5.0f) { minorDiv = d; break; } }
    const float tickBot = tracksTopY - Px(3.0f);
    dl->PushClipRect(ImVec2(paneX, origin.y), ImVec2(paneRightX, tracksTopY), true);
    int rulerGuard = 0;
    for (double s = startSec; s <= endSec && rulerGuard < 2000; s += majorSec, ++rulerGuard) {
        const float tx = TickToX(SecondsToTicks(s), state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
        if (tx >= paneX - Px(40.0f) && tx <= paneRightX + Px(40.0f)) {
            const float rx = std::floor(tx);
            dl->AddRectFilled(ImVec2(rx, tickBot - Px(11.0f)), ImVec2(rx + 1.0f, tickBot), IM_COL32(150, 150, 150, 255));
            DrawTextAt(dl, nullptr, kFontSmall, tx, origin.y + Px(33.0f), kColTextDim, FormatTimecode(SecondsToTicks(s), state.project.sequence.fps).c_str(), 0.5f);
        }
        for (int m = 1; m < minorDiv; ++m) {
            const float mx = std::floor(tx + majorPx * static_cast<float>(m) / static_cast<float>(minorDiv));
            if (mx >= paneX && mx <= paneRightX) dl->AddRectFilled(ImVec2(mx, tickBot - Px(5.0f)), ImVec2(mx + 1.0f, tickBot), IM_COL32(138, 138, 138, 255));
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

    // Unified pentagon/shield playhead cap + stem sharing exact phX (never separates)
    const float phX = TickToX(state.playhead, state.timelineScrollTick, state.timelineSecPerPx, tickOriginX);
    if (phX >= paneX - 6.0f && phX <= paneRightX + 6.0f) {
        dl->PushClipRect(ImVec2(paneX, origin.y), ImVec2(paneRightX, tracksBotY), true);
        const float px = std::floor(phX);
        const float capT = tracksTopY - Px(14.0f);
        dl->AddRectFilled(ImVec2(px, tracksTopY - Px(3.0f)), ImVec2(px + 1.0f, tracksBotY), IM_COL32(60, 141, 219, 255));
        const float cxp = px + 0.5f;
        const ImVec2 phCap[7] = {
            { cxp - Px(6.0f), capT }, { cxp + Px(6.0f), capT }, { cxp + Px(6.0f), capT + Px(6.0f) },
            { cxp + Px(3.0f), capT + Px(11.0f) }, { cxp, capT + Px(13.0f) },
            { cxp - Px(3.0f), capT + Px(11.0f) }, { cxp - Px(6.0f), capT + Px(6.0f) },
        };
        dl->AddConvexPolyFilled(phCap, 7, kColPlayhead);
        dl->PopClipRect();
    }

    // Two vertical hollow-circle scrollbars (16px wide: Video zone + Audio zone)
    const float sbX = origin.x + totalW - kVScrollW;
    const float sbCx = std::round(origin.x + totalW - Px(22.0f));
    static int s_vScrollDrag = 0;
    static float s_vScrollStartY = 0.0f;
    static float s_vScrollOrig = 0.0f;
    auto drawVScroll = [&](float y0, float y1, int zoneId) {
        if (y1 - y0 < 28.0f) return;
        const float ty0 = y0 + Px(zoneId == 1 ? 15.0f : 8.0f);
        const float ty1 = y1 - Px(zoneId == 1 ? 12.0f : 15.0f);
        const bool hovZone = ImGui::IsMouseHoveringRect(ImVec2(sbX, y0), ImVec2(origin.x + totalW, y1));
        if (hovZone && ImGui::IsMouseClicked(0)) {
            s_vScrollDrag = zoneId;
            s_vScrollStartY = mouse.y;
            s_vScrollOrig = state.timelineScrollY;
        }
        const bool act = (s_vScrollDrag == zoneId);
        dl->AddRectFilled(ImVec2(sbCx - 6.0f, y0 + Px(3.0f)), ImVec2(sbCx + 6.0f, y1 - Px(3.0f)), kColRailGroove);
        dl->AddRectFilled(ImVec2(sbCx - 6.0f, ty0), ImVec2(sbCx + 6.0f, ty1), (act || hovZone) ? IM_COL32(92, 92, 92, 255) : kColRailThumb);
        icons::DrawRailHandle(dl, ImVec2(sbCx, ty0), act || hovZone);
        icons::DrawRailHandle(dl, ImVec2(sbCx, ty1), act || hovZone);
    };
    const float splitY = std::clamp(vaDividerY, tracksTopY, tracksBotY);
    drawVScroll(tracksTopY, splitY, 1);
    drawVScroll(std::min(splitY + kDividerH, tracksBotY), tracksBotY, 2);
    if (s_vScrollDrag != 0) {
        if (ImGui::IsMouseDown(0)) {
            state.timelineScrollY = std::max(0.0f, s_vScrollOrig + (mouse.y - s_vScrollStartY) * 1.5f);
        } else {
            s_vScrollDrag = 0;
        }
    }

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


    dl->AddRectFilled(ImVec2(paneX - 1.0f, origin.y + Px(52.0f)), ImVec2(paneX, tracksBotY), IM_COL32(49, 49, 49, 255));

    // Bottom zoom/scroll rail
    dl->AddRectFilled(ImVec2(origin.x, tracksBotY), ImVec2(origin.x + totalW, origin.y + totalH), kColBgHeader);
    icons::DrawZoomScrollRail(
        "tlRail", dl, ImVec2(origin.x + Px(12.0f), tracksBotY), totalW - Px(34.0f), kBottomRailH,
        std::max<TickTime>(kTicksPerSecond * 15, state.project.sequence.Duration() + kTicksPerSecond * 3),
        state.timelineScrollTick, state.timelineSecPerPx, viewPaneW, maxSecPerPx,
        state.tlRailDragMode, state.tlRailDragStartX, state.tlRailOrigScroll, state.tlRailOrigSecPerPx,
        state.tlRailOrigTotalSec);

    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace kinetik::ui

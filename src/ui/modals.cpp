#include "ui/icons.h"
#include "ui/keybind_imgui.h"
#include "ui/modals.h"
#include "ui/theme.h"

#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace kinetik::ui {

namespace {

bool ContainsCI(const char* haystack, const char* needle) {
    if (!needle || needle[0] == '\0') return true;
    std::string a = haystack ? haystack : "";
    std::string b = needle;
    std::transform(a.begin(), a.end(), a.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(b.begin(), b.end(), b.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return a.find(b) != std::string::npos;
}

bool AppendNow(AppState& state, EntityId assetId, TickTime dropTick, int targetV, int targetA) {
    const MediaAsset* asset = state.project.FindAsset(assetId);
    if (!asset) return false;
    state.history.PushSnapshot(state.project);
    const EntityId cid = AppendAssetToTimeline(state.project, assetId, dropTick, targetV, targetA);
    state.sequenceActive = true;
    state.SelectClipsWithLink(cid);
    state.MarkAudioDirty();
    state.SetToast("Added " + asset->name);
    return true;
}

} // namespace

bool TryAppendAssetWithMismatchCheck(AppState& state, EntityId assetId, TickTime dropTick,
                                     int targetVideoTrack, int targetAudioTrack) {
    const MediaAsset* asset = state.project.FindAsset(assetId);
    if (!asset) return false;
    Sequence& seq = state.project.sequence;

    if (!state.sequenceActive && !state.HasAnyClips()) {
        if (asset->hasVideo && asset->width > 0 && asset->height > 0) {
            seq.width = asset->width;
            seq.height = asset->height;
            if (asset->fps.num > 0 && asset->fps.den > 0) seq.fps = asset->fps;
            seq.name = asset->name;
        }
        const bool ok = AppendNow(state, assetId, dropTick, targetVideoTrack, targetAudioTrack);
        if (ok) state.requestTimelineFit = true;
        return ok;
    }

    if (state.warnOnClipMismatch && asset->hasVideo && asset->width > 0 && asset->height > 0) {
        const bool dimMismatch = (asset->width != seq.width || asset->height != seq.height);
        const bool fpsMismatch = (std::fabs(asset->fps.ToDouble() - seq.fps.ToDouble()) > 0.15);
        if (dimMismatch || fpsMismatch) {
            state.pendingMismatchAssetId = assetId;
            state.pendingMismatchTick = dropTick;
            state.pendingMismatchVTrack = targetVideoTrack;
            state.pendingMismatchATrack = targetAudioTrack;
            state.showClipMismatchModal = true;
            return false;
        }
    }

    return AppendNow(state, assetId, dropTick, targetVideoTrack, targetAudioTrack);
}

void OpenSpeedDurationModal(AppState& state, EntityId clipId) {
    Clip* c = state.project.sequence.FindClipById(clipId);
    if (!c) return;
    state.modalTargetClipId = clipId;
    state.modalSpeedPct = static_cast<float>(c->IsTimeRemapActive() ? c->ActiveSpeedParam().defaultValue : 100.0);
    state.modalReverse = c->reverseSpeed;
    state.modalMaintainPitch = c->audio.maintainPitch;
    state.modalRippleEdit = false;
    state.showSpeedDurationModal = true;
}

void OpenAudioGainModal(AppState& state, EntityId clipId) {
    Clip* c = state.project.sequence.FindClipById(clipId);
    if (!c) return;
    state.modalTargetClipId = clipId;
    state.modalGainDb = static_cast<float>(c->audio.clipGainDb);
    state.modalGainRelative = false;
    state.showAudioGainModal = true;
}

void DrawModals(AppState& state) {
    // ---------- Clip Speed / Duration (Ctrl+R) ----------
    if (state.showSpeedDurationModal) {
        ImGui::OpenPopup("Clip Speed / Duration");
    }
    if (ImGui::BeginPopupModal("Clip Speed / Duration", &state.showSpeedDurationModal, ImGuiWindowFlags_AlwaysAutoResize)) {
        Clip* c = state.project.sequence.FindClipById(state.modalTargetClipId);
        if (!c) {
            state.showSpeedDurationModal = false;
            ImGui::CloseCurrentPopup();
        } else {
            const double curSpd = c->IsTimeRemapActive() ? c->ActiveSpeedParam().defaultValue : 100.0;
            const double mediaDurSec = TicksToSeconds(c->duration) * (curSpd / 100.0);
            float estDurSec = static_cast<float>(mediaDurSec * (100.0 / std::max(5.0, static_cast<double>(state.modalSpeedPct))));

            ImGui::TextDisabled("Clip: %s", c->name.c_str());
            ImGui::Separator();
            ImGui::SetNextItemWidth(130.0f);
            ImGui::DragFloat("Speed (%)", &state.modalSpeedPct, 1.0f, 5.0f, 1000.0f, "%.1f%%");
            ImGui::SetNextItemWidth(130.0f);
            if (ImGui::DragFloat("Duration (s)", &estDurSec, 0.05f, 0.1f, 36000.0f, "%.2f s")) {
                state.modalSpeedPct = static_cast<float>(std::clamp((mediaDurSec / std::max(0.05, static_cast<double>(estDurSec))) * 100.0, 5.0, 1000.0));
            }
            ImGui::Checkbox("Reverse Speed", &state.modalReverse);
            ImGui::Checkbox("Maintain Audio Pitch (WSOLA)", &state.modalMaintainPitch);
            ImGui::Checkbox("Ripple Edit (shifting trailing clips)", &state.modalRippleEdit);
            ImGui::Separator();
            if (ImGui::Button("OK", ImVec2(96.0f, 0.0f))) {
                state.history.PushSnapshot(state.project);
                SetClipSpeedDuration(state.project, state.modalTargetClipId,
                                     state.modalSpeedPct, state.modalReverse,
                                     state.modalMaintainPitch, state.modalRippleEdit);
                state.MarkAudioDirty();
                state.SetToast("Updated Clip Speed/Duration");
                state.showSpeedDurationModal = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(96.0f, 0.0f))) {
                state.showSpeedDurationModal = false;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }

    // ---------- Audio Gain (G) ----------
    if (state.showAudioGainModal) {
        ImGui::OpenPopup("Audio Gain");
    }
    if (ImGui::BeginPopupModal("Audio Gain", &state.showAudioGainModal, ImGuiWindowFlags_AlwaysAutoResize)) {
        Clip* c = state.project.sequence.FindClipById(state.modalTargetClipId);
        if (!c) {
            state.showAudioGainModal = false;
            ImGui::CloseCurrentPopup();
        } else {
            ImGui::TextDisabled("Clip: %s  (Current: %.1f dB)", c->name.c_str(), c->audio.clipGainDb);
            ImGui::Separator();
            ImGui::Checkbox("Adjust Gain by (relative)", &state.modalGainRelative);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::DragFloat("Gain (dB)", &state.modalGainDb, 0.25f, -48.0f, 24.0f, "%.1f dB");
            ImGui::Separator();
            if (ImGui::Button("OK", ImVec2(96.0f, 0.0f))) {
                state.history.PushSnapshot(state.project);
                const double nextGain = std::clamp(
                    state.modalGainRelative ? (c->audio.clipGainDb + state.modalGainDb) : state.modalGainDb,
                    -48.0, 24.0);
                c->audio.clipGainDb = nextGain;
                if (state.selectedClipIds.size() > 1) {
                    for (EntityId sid : state.selectedClipIds) {
                        Track* str = nullptr;
                        if (Clip* sc = state.project.sequence.FindClipById(sid, &str); sc && str && str->type == TrackType::Audio) {
                            sc->audio.clipGainDb = nextGain;
                        }
                    }
                } else if (c->IsLinked()) {
                    for (EntityId gid : state.project.sequence.GetLinkedGroup(c->id)) {
                        if (gid == c->id) continue;
                        if (Clip* lc = state.project.sequence.FindClipById(gid)) lc->audio.clipGainDb = nextGain;
                    }
                }
                state.MarkAudioDirty();
                state.SetToast("Updated Audio Gain");
                state.showAudioGainModal = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(96.0f, 0.0f))) {
                state.showAudioGainModal = false;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }

    // ---------- Sequence Settings ----------
    if (state.showSequenceSettingsModal) {
        ImGui::OpenPopup("Sequence Settings");
    }
    if (ImGui::BeginPopupModal("Sequence Settings", &state.showSequenceSettingsModal, ImGuiWindowFlags_AlwaysAutoResize)) {
        static int seqW = 1920, seqH = 1080, fpsIdx = 3;
        const char* fpsLabels[] = { "23.976", "24", "25", "29.97", "30", "60" };
        const Rational fpsVals[] = { {24000, 1001}, {24, 1}, {25, 1}, {30000, 1001}, {30, 1}, {60, 1} };
        if (ImGui::IsWindowAppearing()) {
            seqW = state.project.sequence.width;
            seqH = state.project.sequence.height;
            fpsIdx = 4;
            for (int i = 0; i < 6; ++i) {
                if (std::fabs(state.project.sequence.fps.ToDouble() - fpsVals[i].ToDouble()) < 0.05) fpsIdx = i;
            }
        }
        ImGui::InputInt("Frame Width", &seqW);
        ImGui::InputInt("Frame Height", &seqH);
        ImGui::Combo("Timebase (FPS)", &fpsIdx, fpsLabels, 6);
        ImGui::Separator();
        if (ImGui::Button("OK", ImVec2(96.0f, 0.0f))) {
            state.history.PushSnapshot(state.project);
            state.project.sequence.width = std::clamp(seqW, 320, 7680);
            state.project.sequence.height = std::clamp(seqH, 240, 4320);
            state.project.sequence.fps = fpsVals[fpsIdx];
            state.sequenceActive = true;
            state.SetToast("Updated Sequence Settings");
            state.showSequenceSettingsModal = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(96.0f, 0.0f))) {
            state.showSequenceSettingsModal = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // ---------- Clip Mismatch Warning ----------
    if (state.showClipMismatchModal) {
        ImGui::OpenPopup("Clip Mismatch Warning");
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 14.0f));
    if (ImGui::BeginPopupModal("Clip Mismatch Warning", &state.showClipMismatchModal, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize)) {
        const MediaAsset* asset = state.project.FindAsset(state.pendingMismatchAssetId);
        if (!asset) {
            state.showClipMismatchModal = false;
            ImGui::CloseCurrentPopup();
        } else {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 ip = ImGui::GetCursorScreenPos();
            dl->AddTriangleFilled(ImVec2(ip.x + 12.0f, ip.y + 2.0f), ImVec2(ip.x + 2.0f, ip.y + 20.0f), ImVec2(ip.x + 22.0f, ip.y + 20.0f), kColRubberAmber);
            dl->AddText(ImVec2(ip.x + 10.0f, ip.y + 5.0f), IM_COL32(20, 20, 20, 255), "!");
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 30.0f);
            ImGui::TextUnformatted("This clip does not match the sequence's settings.");
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 30.0f);
            ImGui::TextDisabled("Change sequence to match the clip's settings?");
            ImGui::Spacing();
            ImGui::Text("Clip:     %d x %d  @  %.2f fps", asset->width, asset->height, asset->fps.ToDouble());
            ImGui::Text("Sequence: %d x %d  @  %.2f fps", state.project.sequence.width, state.project.sequence.height, state.project.sequence.fps.ToDouble());
            ImGui::Spacing();
            ImGui::Checkbox("Always ask", &state.warnOnClipMismatch);
            ImGui::Separator();
            if (ImGui::Button("Change sequence settings", ImVec2(170.0f, 26.0f))) {
                state.project.sequence.width = asset->width;
                state.project.sequence.height = asset->height;
                if (asset->fps.num > 0 && asset->fps.den > 0) state.project.sequence.fps = asset->fps;
                AppendNow(state, state.pendingMismatchAssetId, state.pendingMismatchTick, state.pendingMismatchVTrack, state.pendingMismatchATrack);
                state.showClipMismatchModal = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.024f, 0.424f, 0.906f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
            if (ImGui::Button("Keep existing settings", ImVec2(160.0f, 26.0f))) {
                AppendNow(state, state.pendingMismatchAssetId, state.pendingMismatchTick, state.pendingMismatchVTrack, state.pendingMismatchATrack);
                state.showClipMismatchModal = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopStyleColor(2);
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(72.0f, 26.0f))) {
                state.showClipMismatchModal = false;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);

    // ---------- Editable Visual Keyboard Shortcuts Modal ----------
    static bool s_draftLoaded = false;
    static ShortcutMap s_draft;
    static ShortcutMap s_prevDraft;
    static bool s_hasUndo = false;
    static bool s_capturing = false;
    static ShortcutAction s_capturingAction = ShortcutAction::PlayPause;
    static bool s_fCtrl = false, s_fShift = false, s_fAlt = false;
    static char s_search[128]{};
    static std::string s_selKey;
    static std::string s_notice;
    static bool s_noticeWarn = false;

    if (state.showKeyboardShortcutsModal) {
        if (!s_draftLoaded) {
            s_draft = state.shortcuts;
            s_draftLoaded = true;
            s_capturing = false;
            s_hasUndo = false;
            s_notice.clear();
            s_noticeWarn = false;
            s_selKey.clear();
        }
        ImGui::OpenPopup("Keyboard Shortcuts");
    } else {
        s_draftLoaded = false;
        s_capturing = false;
    }

    ImGui::SetNextWindowSize(ImVec2(900.0f, 590.0f), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("Keyboard Shortcuts", &state.showKeyboardShortcutsModal, ImGuiWindowFlags_NoScrollbar)) {
        const ImGuiIO& io = ImGui::GetIO();
        int presetIdx = std::clamp(s_draft.PresetIndex(), 0, 2);
        const char* presets[] = { "Kinetik Default", "Kinetik Fast Edit", "Custom" };

        auto assignChord = [&](ShortcutAction act, const KeyChord& chord) {
            s_prevDraft = s_draft;
            std::vector<std::string> replaced;
            if (s_draft.AddBinding(act, chord, /*replaceConflicts=*/true, &replaced)) {
                s_hasUndo = true;
                const ShortcutCommand* tgt = s_draft.Find(act);
                const std::string tgtName = tgt ? tgt->label : "Command";
                if (!replaced.empty()) {
                    s_notice = "Reassigned '" + chord.Format() + "' from " + replaced.front() + " to " + tgtName + ".";
                    s_noticeWarn = true;
                } else {
                    s_notice = "Bound '" + chord.Format() + "' to " + tgtName + ".";
                    s_noticeWarn = false;
                }
            }
            s_capturing = false;
        };

        // Live key capture while recording a shortcut
        if (s_capturing && !io.WantTextInput) {
            KeyChord captured;
            bool cancelled = false;
            if (CaptureNextKeyChord(&captured, &cancelled)) {
                assignChord(s_capturingAction, captured);
            } else if (cancelled) {
                s_capturing = false;
                s_notice = "Shortcut capture cancelled.";
                s_noticeWarn = false;
            }
        }

        // Top toolbar
        ImGui::SetNextItemWidth(220.0f);
        if (ImGui::Combo("Preset", &presetIdx, presets, 3)) {
            if (presetIdx == 0 || presetIdx == 1) {
                s_prevDraft = s_draft;
                s_hasUndo = true;
                s_draft.LoadPreset(presetIdx);
                s_capturing = false;
                s_notice = std::string("Loaded preset: ") + presets[presetIdx];
                s_noticeWarn = false;
            }
        }
        ImGui::SameLine(0.0f, 14.0f);
        auto modPill = [&](const char* lbl, bool& flag) {
            ImGui::PushStyleColor(ImGuiCol_Button, flag ? ImVec4(0.024f, 0.424f, 0.906f, 1.0f) : ImVec4(0.169f, 0.169f, 0.169f, 1.0f));
            if (ImGui::Button(lbl, ImVec2(48.0f, 0.0f))) flag = !flag;
            ImGui::PopStyleColor();
        };
        modPill("Ctrl", s_fCtrl); ImGui::SameLine(0.0f, 4.0f);
        modPill("Shift", s_fShift); ImGui::SameLine(0.0f, 4.0f);
        modPill("Alt", s_fAlt);
        ImGui::SameLine(0.0f, 14.0f);
        ImGui::SetNextItemWidth(210.0f);
        ImGui::InputTextWithHint("##ksSearch", "Search commands or keys...", s_search, sizeof(s_search));
        if (!s_selKey.empty()) {
            ImGui::SameLine();
            if (ImGui::SmallButton(("Clear [" + s_selKey + "]").c_str())) s_selKey.clear();
        }
        ImGui::Spacing();

        // Color-coded interactive QWERTY keyboard layout (driven live by s_draft)
        struct KeyCap { const char* label; float w; bool isMod; };
        const KeyCap row0[] = { {"`",1,false},{"1",1,false},{"2",1,false},{"3",1,false},{"4",1,false},{"5",1,false},{"6",1,false},{"7",1,false},{"8",1,false},{"9",1,false},{"0",1,false},{"-",1,false},{"=",1,false},{"Backspace",2.0f,false} };
        const KeyCap row1[] = { {"Tab",1.5f,false},{"Q",1,false},{"W",1,false},{"E",1,false},{"R",1,false},{"T",1,false},{"Y",1,false},{"U",1,false},{"I",1,false},{"O",1,false},{"P",1,false},{"[",1,false},{"]",1,false},{"\\",1.5f,false} };
        const KeyCap row2[] = { {"Caps",1.75f,true},{"A",1,false},{"S",1,false},{"D",1,false},{"F",1,false},{"G",1,false},{"H",1,false},{"J",1,false},{"K",1,false},{"L",1,false},{";",1,false},{"'",1,false},{"Enter",2.25f,false} };
        const KeyCap row3[] = { {"Shift",2.25f,true},{"Z",1,false},{"X",1,false},{"C",1,false},{"V",1,false},{"B",1,false},{"N",1,false},{"M",1,false},{",",1,false},{".",1,false},{"/",1,false},{"Shift",2.75f,true} };
        const KeyCap row4[] = { {"Ctrl",1.5f,true},{"Alt",1.25f,true},{"Space",6.5f,false},{"Alt",1.25f,true},{"Ctrl",1.5f,true},{"Left",1.0f,false},{"Right",1.0f,false},{"Del",1.0f,false},{"Home",1.0f,false},{"End",1.0f,false} };

        const ImVec2 kb0 = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float unitW = 48.0f, keyH = 34.0f, gap = 3.0f;
        const float kbH = 5.0f * (keyH + gap) + 6.0f;
        dl->AddRectFilled(kb0, ImVec2(kb0.x + 872.0f, kb0.y + kbH), IM_COL32(20, 20, 22, 255), 5.0f);

        auto inspectKey = [&](const char* keyLabel, bool& hasApp, bool& hasPanel, std::string& tip) {
            hasApp = false; hasPanel = false; tip.clear();
            const std::string norm = ShortcutMap::NormalizeKeyName(keyLabel);
            for (const auto& cmd : s_draft.Commands()) {
                for (const auto& b : cmd.bindings) {
                    if (b.ctrl != s_fCtrl || b.shift != s_fShift || b.alt != s_fAlt) continue;
                    if (ShortcutMap::NormalizeKeyName(b.key) == norm) {
                        if (cmd.isApp) hasApp = true;
                        else hasPanel = true;
                        if (!tip.empty()) tip += "\n";
                        tip += cmd.label + " (" + b.Format() + ")";
                    }
                }
            }
        };

        auto drawRow = [&](const KeyCap* row, size_t n, int rIdx) {
            float x = kb0.x + 8.0f;
            const float y = kb0.y + 6.0f + rIdx * (keyH + gap);
            for (size_t i = 0; i < n; ++i) {
                const float kw = row[i].w * unitW + (row[i].w - 1.0f) * gap;
                const ImVec2 p0(x, y), p1(x + kw, y + keyH);
                bool hasApp = false, hasPanel = false;
                std::string tip;
                if (!row[i].isMod) inspectKey(row[i].label, hasApp, hasPanel, tip);
                const bool isSel = (s_selKey == row[i].label);

                ImU32 fill = IM_COL32(43, 43, 45, 255);
                if (row[i].isMod) {
                    if (std::strcmp(row[i].label, "Ctrl") == 0 && s_fCtrl) fill = IM_COL32(6, 108, 231, 255);
                    else if (std::strcmp(row[i].label, "Shift") == 0 && s_fShift) fill = IM_COL32(6, 108, 231, 255);
                    else if (std::strcmp(row[i].label, "Alt") == 0 && s_fAlt) fill = IM_COL32(6, 108, 231, 255);
                } else if (hasApp && !hasPanel) fill = IM_COL32(126, 78, 178, 255);
                else if (hasPanel) fill = IM_COL32(58, 146, 86, 255);

                char bid[32];
                std::snprintf(bid, sizeof(bid), "##kb_%d_%zu", rIdx, i);
                ImGui::SetCursorScreenPos(p0);
                if (ImGui::InvisibleButton(bid, ImVec2(kw, keyH))) {
                    if (std::strcmp(row[i].label, "Ctrl") == 0) s_fCtrl = !s_fCtrl;
                    else if (std::strcmp(row[i].label, "Shift") == 0) s_fShift = !s_fShift;
                    else if (std::strcmp(row[i].label, "Alt") == 0) s_fAlt = !s_fAlt;
                    else if (!row[i].isMod && s_capturing) {
                        assignChord(s_capturingAction, { row[i].label, s_fCtrl, s_fShift, s_fAlt });
                    } else if (!row[i].isMod) {
                        s_selKey = (s_selKey == row[i].label) ? "" : row[i].label;
                    }
                }
                const bool hov = ImGui::IsItemHovered();
                dl->AddRectFilled(p0, p1, fill, 3.0f);
                const ImU32 borderCol = isSel ? kColAccentBright : (hov ? IM_COL32_WHITE : IM_COL32(70, 70, 74, 255));
                dl->AddRect(p0, p1, borderCol, 3.0f, 0, isSel ? 2.0f : 1.0f);
                dl->AddText(ImVec2(p0.x + 5.0f, p0.y + 4.0f), IM_COL32(242, 242, 245, 255), row[i].label);
                if (hov && !tip.empty()) {
                    ImGui::SetTooltip("%s", tip.c_str());
                } else if (hov && s_capturing && !row[i].isMod) {
                    const KeyChord preview{ row[i].label, s_fCtrl, s_fShift, s_fAlt };
                    ImGui::SetTooltip("Click to bind %s", preview.Format().c_str());
                }
                x += kw + gap;
            }
        };
        drawRow(row0, sizeof(row0) / sizeof(row0[0]), 0);
        drawRow(row1, sizeof(row1) / sizeof(row1[0]), 1);
        drawRow(row2, sizeof(row2) / sizeof(row2[0]), 2);
        drawRow(row3, sizeof(row3) / sizeof(row3[0]), 3);
        drawRow(row4, sizeof(row4) / sizeof(row4[0]), 4);

        ImGui::SetCursorScreenPos(ImVec2(kb0.x, kb0.y + kbH + 6.0f));
        dl->AddRectFilled(ImVec2(kb0.x + 4.0f, kb0.y + kbH + 9.0f), ImVec2(kb0.x + 16.0f, kb0.y + kbH + 21.0f), IM_COL32(126, 78, 178, 255), 2.0f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 20.0f); ImGui::TextUnformatted("Application");
        ImGui::SameLine(0.0f, 16.0f);
        const ImVec2 lg = ImGui::GetCursorScreenPos();
        dl->AddRectFilled(ImVec2(lg.x, lg.y + 3.0f), ImVec2(lg.x + 12.0f, lg.y + 15.0f), IM_COL32(58, 146, 86, 255), 2.0f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 16.0f); ImGui::TextUnformatted("Panel / Timeline");
        ImGui::SameLine(0.0f, 22.0f);
        if (s_capturing) {
            const ShortcutCommand* capCmd = s_draft.Find(s_capturingAction);
            std::string held;
            if (io.KeyCtrl) held += "Ctrl+";
            if (io.KeyShift) held += "Shift+";
            if (io.KeyAlt) held += "Alt+";
            ImGui::TextColored(ImVec4(0.96f, 0.78f, 0.25f, 1.0f),
                               "Recording [%s]: press a key (%s...) or click keyboard, Esc to cancel",
                               capCmd ? capCmd->label.c_str() : "Command", held.c_str());
        } else {
            ImGui::TextDisabled("Click [+ ] to bind, [x] to remove, or click a key cap to filter.");
        }
        ImGui::Spacing();

        // Editable command table
        ImGui::BeginChild("##KsTblWrap", ImVec2(0.0f, -56.0f), false);
        if (ImGui::BeginTable("##KsTbl", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY)) {
            ImGui::TableSetupColumn("Command", ImGuiTableColumnFlags_WidthStretch, 1.8f);
            ImGui::TableSetupColumn("Shortcuts", ImGuiTableColumnFlags_WidthStretch, 2.2f);
            ImGui::TableSetupColumn("Scope", ImGuiTableColumnFlags_WidthFixed, 95.0f);
            ImGui::TableHeadersRow();

            const std::string selNorm = ShortcutMap::NormalizeKeyName(s_selKey);
            for (const auto& cmd : s_draft.Commands()) {
                if (!selNorm.empty()) {
                    bool keyMatch = false;
                    for (const auto& b : cmd.bindings) {
                        if (ShortcutMap::NormalizeKeyName(b.key) == selNorm) { keyMatch = true; break; }
                    }
                    if (!keyMatch) continue;
                }
                const std::string allTxt = s_draft.AllShortcutsText(cmd.action);
                if (!ContainsCI(cmd.label.c_str(), s_search) && !ContainsCI(allTxt.c_str(), s_search) &&
                    !ContainsCI(cmd.scope.c_str(), s_search)) {
                    continue;
                }

                ImGui::PushID(static_cast<int>(cmd.action));
                ImGui::TableNextRow();

                // Column 0: Command name + right-click menu
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(cmd.label.c_str());
                if (ImGui::BeginPopupContextItem("##ksRowCtx")) {
                    if (ImGui::MenuItem("Add Shortcut...")) {
                        s_capturing = true;
                        s_capturingAction = cmd.action;
                    }
                    if (ImGui::MenuItem("Clear All Shortcuts", nullptr, false, !cmd.bindings.empty())) {
                        s_prevDraft = s_draft;
                        s_hasUndo = true;
                        s_draft.ClearBindings(cmd.action);
                        s_notice = "Cleared shortcuts for " + cmd.label + ".";
                        s_noticeWarn = false;
                    }
                    ImGui::EndPopup();
                }

                // Column 1: Interactive shortcut pills + remove [x] + add [+]
                ImGui::TableSetColumnIndex(1);
                const bool isRec = s_capturing && s_capturingAction == cmd.action;
                int removeIdx = -1;
                for (size_t bi = 0; bi < cmd.bindings.size(); ++bi) {
                    if (bi > 0) ImGui::SameLine(0.0f, 6.0f);
                    ImGui::PushID(static_cast<int>(bi));
                    const std::string txt = cmd.bindings[bi].Format();
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.11f, 0.25f, 0.44f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.14f, 0.34f, 0.58f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.76f, 0.89f, 1.0f, 1.0f));
                    ImGui::SmallButton(txt.c_str());
                    ImGui::PopStyleColor(3);
                    ImGui::SameLine(0.0f, 2.0f);
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.22f, 0.14f, 0.14f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.65f, 0.20f, 0.20f, 1.0f));
                    if (ImGui::SmallButton("x")) removeIdx = static_cast<int>(bi);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Remove %s", txt.c_str());
                    ImGui::PopStyleColor(2);
                    ImGui::PopID();
                }
                if (removeIdx >= 0) {
                    s_prevDraft = s_draft;
                    s_hasUndo = true;
                    s_draft.RemoveBinding(cmd.action, static_cast<size_t>(removeIdx));
                    s_notice = "Removed shortcut from " + cmd.label + ".";
                    s_noticeWarn = false;
                }

                if (!cmd.bindings.empty()) ImGui::SameLine(0.0f, 6.0f);
                if (isRec) {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.82f, 0.55f, 0.10f, 1.0f));
                    if (ImGui::SmallButton("Press keys... (Esc)")) s_capturing = false;
                    ImGui::PopStyleColor();
                } else {
                    const char* addLbl = cmd.bindings.empty() ? "+ Add" : "+";
                    if (ImGui::SmallButton(addLbl)) {
                        s_capturing = true;
                        s_capturingAction = cmd.action;
                        s_notice.clear();
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add shortcut for %s", cmd.label.c_str());
                }

                // Column 2: Scope
                ImGui::TableSetColumnIndex(2);
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("%s", cmd.scope.c_str());

                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::EndChild();

        ImGui::Separator();
        if (!s_notice.empty()) {
            const ImVec4 col = s_noticeWarn ? ImVec4(0.96f, 0.78f, 0.25f, 1.0f) : ImVec4(0.45f, 0.85f, 0.55f, 1.0f);
            ImGui::TextColored(col, "%s", s_notice.c_str());
            if (s_hasUndo) {
                ImGui::SameLine();
                if (ImGui::SmallButton("Undo Change")) {
                    s_draft = s_prevDraft;
                    s_hasUndo = false;
                    s_notice = "Reverted last shortcut change.";
                    s_noticeWarn = false;
                }
            }
        } else {
            ImGui::Dummy(ImVec2(0.0f, ImGui::GetTextLineHeight()));
        }

        if (ImGui::Button("Reset to Default", ImVec2(126.0f, 0.0f))) {
            s_prevDraft = s_draft;
            s_hasUndo = true;
            s_draft.LoadPreset(0);
            s_capturing = false;
            s_notice = "Reset draft to Kinetik Default.";
            s_noticeWarn = false;
        }
        ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 178.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.024f, 0.424f, 0.906f, 1.0f));
        if (ImGui::Button("OK", ImVec2(84.0f, 0.0f))) {
            state.shortcuts = s_draft;
            if (!state.shortcutsFilePath.empty()) {
                if (state.shortcuts.SaveToFile(state.shortcutsFilePath)) {
                    state.SetToast("Saved keyboard shortcuts");
                } else {
                    state.SetToast("Failed to save shortcuts file", 3.5, "Error");
                }
            }
            s_draftLoaded = false;
            s_capturing = false;
            state.showKeyboardShortcutsModal = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(84.0f, 0.0f))) {
            s_draftLoaded = false;
            s_capturing = false;
            state.showKeyboardShortcutsModal = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // ---------- Preferences Modal (Ctrl+,) ----------
    static bool s_prefsLoaded = false;
    static Preferences s_prefsDraft;
    static int s_prefsCategory = 0;
    if (state.showPreferencesModal) {
        if (!s_prefsLoaded) {
            s_prefsDraft = state.prefs;
            s_prefsLoaded = true;
        }
        ImGui::OpenPopup("Preferences");
    } else {
        s_prefsLoaded = false;
    }

    ImGui::SetNextWindowSize(ImVec2(760.0f, 520.0f), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 12.0f));
    if (ImGui::BeginPopupModal("Preferences", &state.showPreferencesModal, ImGuiWindowFlags_NoResize)) {
        const char* kCats[] = { "General", "Appearance", "Audio", "Playback", "Timeline", "Auto Save", "Memory" };
        const float sideW = 164.0f;
        const float bodyH = 428.0f;

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.086f, 0.086f, 0.094f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 6.0f));
        ImGui::BeginChild("##PrefsSide", ImVec2(sideW, bodyH), true);
        for (int i = 0; i < 7; ++i) {
            const bool active = (s_prefsCategory == i);
            ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.024f, 0.424f, 0.906f, 0.95f));
            if (ImGui::Selectable(kCats[i], active, 0, ImVec2(0.0f, 26.0f))) s_prefsCategory = i;
            ImGui::PopStyleColor();
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        ImGui::SameLine(0.0f, 12.0f);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.114f, 0.114f, 0.120f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 12.0f));
        ImGui::BeginChild("##PrefsBody", ImVec2(0.0f, bodyH), true);
        ImGui::TextUnformatted(kCats[s_prefsCategory]);
        ImGui::Separator();
        ImGui::Spacing();

        auto rowLabel = [](const char* lbl) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(lbl);
            ImGui::SameLine(230.0f);
        };

        switch (s_prefsCategory) {
        case 0: // General
            rowLabel("Still / Text Default Duration (s)");
            ImGui::SetNextItemWidth(160.0f);
            ImGui::DragFloat("##pStillDur", &s_prefsDraft.defaultStillDurationSec, 0.5f, 0.5f, 120.0f, "%.1f s");
            rowLabel("Default Transition Duration");
            ImGui::SetNextItemWidth(160.0f);
            ImGui::DragInt("##pTransFr", &s_prefsDraft.defaultTransitionFrames, 1.0f, 1, 300, "%d frames");
            ImGui::Spacing();
            ImGui::Checkbox("Show Tooltips", &s_prefsDraft.showTooltips);
            break;
        case 1: { // Appearance
            const char* accents[] = { "Studio Blue", "Cyan", "Violet" };
            rowLabel("Accent Highlight");
            icons::DrawStudioCombo("##pAccent", &s_prefsDraft.accentPreset, accents, 3, 180.0f);
            rowLabel("Timeline Clip Corner Radius");
            ImGui::SetNextItemWidth(180.0f);
            ImGui::SliderFloat("##pClipR", &s_prefsDraft.clipCornerRadius, 0.0f, 8.0f, "%.1f px");
            rowLabel("Scrollbar Thickness");
            ImGui::SetNextItemWidth(180.0f);
            ImGui::SliderFloat("##pScrollSz", &s_prefsDraft.scrollbarSize, 8.0f, 20.0f, "%.0f px");
            break;
        }
        case 2: // Audio
            ImGui::Checkbox("Play audio while scrubbing", &s_prefsDraft.audioScrubbing);
            ImGui::Spacing();
            rowLabel("Default Audio Fade Length");
            ImGui::SetNextItemWidth(160.0f);
            ImGui::DragInt("##pFadeFr", &s_prefsDraft.defaultAudioFadeFrames, 1.0f, 1, 240, "%d frames");
            rowLabel("Master Output Gain (dB)");
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("##pMasterDb", &s_prefsDraft.masterVolumeDb, -48.0f, 12.0f, "%.1f dB");
            break;
        case 3: { // Playback
            const char* resItems[] = { "Full", "1/2", "1/4" };
            int resIdx = (s_prefsDraft.defaultPlaybackDownsample == 2) ? 1 : (s_prefsDraft.defaultPlaybackDownsample == 4 ? 2 : 0);
            rowLabel("Default Playback Resolution");
            if (icons::DrawStudioCombo("##pPbRes", &resIdx, resItems, 3, 160.0f)) {
                s_prefsDraft.defaultPlaybackDownsample = (resIdx == 1) ? 2 : (resIdx == 2 ? 4 : 1);
            }
            ImGui::Spacing();
            ImGui::Checkbox("Loop Playback by Default", &s_prefsDraft.loopPlayback);
            ImGui::Checkbox("High Quality Playback", &s_prefsDraft.highQualityPlayback);
            ImGui::Checkbox("Show Dropped Frame Indicator", &s_prefsDraft.showDroppedFrameIndicator);
            break;
        }
        case 4: // Timeline
            rowLabel("Default Video Track Height");
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("##pVTrackH", &s_prefsDraft.defaultVideoTrackH, 24.0f, 120.0f, "%.0f px");
            rowLabel("Default Audio Track Height");
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("##pATrackH", &s_prefsDraft.defaultAudioTrackH, 28.0f, 140.0f, "%.0f px");
            ImGui::Spacing();
            ImGui::Checkbox("Snap in Timeline by Default", &s_prefsDraft.snapEnabled);
            ImGui::Checkbox("Linked Selection by Default", &s_prefsDraft.linkedSelection);
            ImGui::Checkbox("Show Video Thumbnails", &s_prefsDraft.showVideoThumbnails);
            ImGui::Checkbox("Show Audio Waveforms", &s_prefsDraft.showAudioWaveforms);
            ImGui::Checkbox("Show FX Badges", &s_prefsDraft.showFxBadges);
            break;
        case 5: // Auto Save
            ImGui::Checkbox("Automatically save projects", &s_prefsDraft.autoSaveEnabled);
            ImGui::Spacing();
            rowLabel("Automatically Save Every");
            ImGui::SetNextItemWidth(160.0f);
            ImGui::DragInt("##pAsMin", &s_prefsDraft.autoSaveIntervalMin, 1.0f, 1, 60, "%d min");
            rowLabel("Maximum Project Versions");
            ImGui::SetNextItemWidth(160.0f);
            ImGui::DragInt("##pAsMax", &s_prefsDraft.maxAutoSaveVersions, 1.0f, 1, 50, "%d");
            break;
        case 6: // Memory
            rowLabel("Decoder Frame Cache Size");
            ImGui::SetNextItemWidth(180.0f);
            ImGui::SliderInt("##pCacheFr", &s_prefsDraft.decoderCacheFrames, 32, 512, "%d frames");
            ImGui::Spacing();
            ImGui::TextDisabled("Changes apply immediately to UI theme and editing defaults.");
            break;
        default: break;
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        ImGui::Spacing();
        if (ImGui::Button("Reset Defaults", ImVec2(120.0f, 26.0f))) {
            s_prefsDraft = Preferences{};
        }
        ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 180.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.024f, 0.424f, 0.906f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        if (ImGui::Button("OK", ImVec2(84.0f, 26.0f))) {
            state.prefs = s_prefsDraft;
            state.ApplyPreferences();
            ApplyKinetikTheme(1.0f, state.prefs.scrollbarSize, state.prefs.accentPreset);
            if (!state.prefsFilePath.empty()) {
                SavePreferencesToFile(state.prefsFilePath, state.prefs);
            }
            state.SetToast("Preferences saved");
            s_prefsLoaded = false;
            state.showPreferencesModal = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(84.0f, 26.0f))) {
            s_prefsLoaded = false;
            state.showPreferencesModal = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}

} // namespace kinetik::ui

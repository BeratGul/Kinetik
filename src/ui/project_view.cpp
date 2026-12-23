#include "ui/project_view.h"
#include "ui/icons.h"
#include "ui/modals.h"
#include "ui/theme.h"

#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cstdio>

namespace kinetik::ui {

namespace {

bool MatchesSearch(const std::string& name, const char* query) {
    if (!query || query[0] == '\0') return true;
    std::string a = name, b = query;
    std::transform(a.begin(), a.end(), a.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(b.begin(), b.end(), b.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return a.find(b) != std::string::npos;
}

int CompareNameCI(const std::string& a, const std::string& b) {
    const size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        const unsigned char ca = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(a[i])));
        const unsigned char cb = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(b[i])));
        if (ca < cb) return -1;
        if (ca > cb) return 1;
    }
    return (a.size() < b.size()) ? -1 : ((a.size() > b.size()) ? 1 : 0);
}

UiIcon PickAssetIcon(const MediaAsset& a) {
    if (a.isStill) return UiIcon::MediaStill;
    if (a.hasVideo && a.hasAudio) return UiIcon::MediaAV;
    if (a.hasVideo) return UiIcon::MediaVideo;
    return UiIcon::MediaAudio;
}

void DrawLabelSwatch(ImDrawList* dl, ImVec2 center, bool isSeq, bool isBin, const MediaAsset* a) {
    ImU32 fill = kColSwatchBlue;
    ImU32 border = IM_COL32(26, 96, 150, 255);
    if (isSeq) {
        fill = kColSwatchGreen;
        border = IM_COL32(28, 122, 60, 255);
    } else if (isBin) {
        fill = IM_COL32(150, 98, 24, 255);
        border = IM_COL32(186, 130, 44, 255);
    } else if (a && a->isStill) {
        fill = IM_COL32(132, 58, 118, 255);
        border = IM_COL32(170, 84, 152, 255);
    } else if (a && !a->hasVideo) {
        fill = IM_COL32(48, 92, 42, 255);
        border = IM_COL32(74, 130, 66, 255);
    }
    const ImVec2 p0(std::round(center.x - Px(6.0f)), std::round(center.y - Px(6.0f)));
    const ImVec2 p1(p0.x + Px(12.0f), p0.y + Px(12.0f));
    dl->AddRectFilled(p0, p1, fill, 2.0f);
    dl->AddRect(p0, p1, border, 2.0f);
}

int CountAssetUses(const std::vector<Track>& tracks, EntityId assetId) {
    int n = 0;
    for (const auto& t : tracks) for (const auto& c : t.clips) if (c.assetId == assetId) ++n;
    return n;
}

const char* FindCurrentBinName(const Project& project, EntityId binId) {
    if (binId == 0) return nullptr;
    for (const auto& b : project.bins) {
        if (b.id == binId) return b.name.c_str();
    }
    return nullptr;
}

} // namespace

void DrawProjectView(AppState& state) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Px(17.0f), 0.0f));
    static bool s_projVisible = true;
    const std::string winTitle = "Project: " + state.project.name + "###Project";
    s_projVisible = ImGui::Begin(winTitle.c_str(), nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    if (!s_projVisible) {
        ImGui::End();
        ImGui::PopStyleVar();
        return;
    }

    ImDrawList* pdl = ImGui::GetWindowDrawList();
    const Sequence& seq = state.project.sequence;
    const MediaAsset* selAsset = (state.selectedAssetId != 0) ? state.project.FindAsset(state.selectedAssetId) : nullptr;
    const bool isEmptyProject = state.project.assets.empty() && state.project.bins.empty() &&
                                !state.sequenceActive && !state.HasAnyClips();
    const float fontSz = ImGui::GetFontSize();

    // Open project panel menu when user clicks the S_TabMenu SVG on the active Project tab.
    if (state.openProjectPanelMenu) {
        state.openProjectPanelMenu = false;
        ImGui::OpenPopup("##ProjectPanelMenu");
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
    if (ImGui::BeginPopup("##ProjectPanelMenu")) {
        ImGui::MenuItem("Preview Area", nullptr, &state.projectShowPreviewArea);
        ImGui::Separator();
        if (ImGui::MenuItem("List", nullptr, !state.projectIconView && !state.projectFreeformView)) {
            state.projectIconView = false;
            state.projectFreeformView = false;
        }
        if (ImGui::MenuItem("Icon", nullptr, state.projectIconView && !state.projectFreeformView)) {
            state.projectIconView = true;
            state.projectFreeformView = false;
        }
        if (ImGui::MenuItem("Freeform", nullptr, state.projectFreeformView)) {
            state.projectIconView = true;
            state.projectFreeformView = true;
            state.SetToast("Freeform layout uses resizable Icon cards");
        }
        ImGui::Separator();
        ImGui::MenuItem("Thumbnails", nullptr, &state.projectShowThumbnails);
        ImGui::MenuItem("Hover Scrub", nullptr, &state.projectHoverScrub);
        ImGui::MenuItem("Bins Always on Top", nullptr, &state.binsAlwaysOnTop);
        ImGui::Separator();
        if (ImGui::MenuItem("Reset Panel Layout")) state.requestDockReset = true;
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();

    const ImVec2 org = ImGui::GetCursorScreenPos();
    const float availW = ImGui::GetContentRegionAvail().x;
    const bool hasSequence = state.sequenceActive || state.HasAnyClips();
    const size_t totalItems = (hasSequence ? 1 : 0) + state.project.assets.size() + state.project.bins.size();
    float headY = org.y;

    // ---------- Preview area: poster frame + clip metadata ----------
    if (state.projectShowPreviewArea && !isEmptyProject) {
        const ImVec2 b0(org.x, org.y + Px(17.0f));
        const ImVec2 b1(b0.x + Px(107.0f), b0.y + Px(72.0f));
        pdl->AddRectFilled(b0, b1, kColBgElevated);
        const ImVec2 v0(b0.x + Px(26.0f), b0.y + Px(4.0f));
        const ImVec2 v1(b1.x - 1.0f, v0.y + Px(58.0f));
        pdl->AddRectFilled(v0, v1, IM_COL32(74, 74, 74, 255));
        EntityId posterId = selAsset ? selAsset->id : 0;
        if (!selAsset && hasSequence) {
            for (const auto& t : seq.videoTracks) if (posterId == 0 && !t.clips.empty()) posterId = t.clips.front().assetId;
        }
        if (auto tit = state.thumbSrvs.find(posterId); posterId != 0 && tit != state.thumbSrvs.end() && tit->second) {
            const float ih = std::round((v1.x - v0.x) * 9.0f / 16.0f);
            const float iy = std::round((v0.y + v1.y - ih) * 0.5f);
            pdl->AddImage(reinterpret_cast<ImTextureID>(tit->second.Get()), ImVec2(v0.x, iy), ImVec2(v1.x, iy + ih));
        }
        DrawUiIcon(pdl, state.assets, UiIcon::Snapshot, ImVec2(b0.x + Px(12.0f), b0.y + Px(35.0f)), Px(14.0f), kColIcon);
        DrawUiIcon(pdl, state.assets, UiIcon::Play, ImVec2(b0.x + Px(12.0f), b0.y + Px(57.0f)), Px(12.0f), kColIcon);
        const float sy = b1.y - Px(4.5f);
        pdl->AddLine(ImVec2(v0.x + Px(6.0f), sy), ImVec2(v1.x - Px(3.0f), sy), IM_COL32(84, 84, 84, 255), 1.0f);
        pdl->AddCircleFilled(ImVec2(v0.x + Px(3.0f), sy), 3.5f, kColBgElevated, 12);
        pdl->AddCircle(ImVec2(v0.x + Px(3.0f), sy), 3.0f, kColIcon, 12, 1.5f);

        const float mx = org.x + Px(124.0f);
        const float my = org.y + Px(15.5f);
        const float lineH = Px(14.0f);
        auto usedText = [](const char* what, int n) {
            return std::string(", ") + what + " used " + std::to_string(n) + (n == 1 ? " time" : " times");
        };
        auto lineWithChevron = [&](int row, const std::string& left, const std::string& right) {
            const float y = my + lineH * static_cast<float>(row);
            const ImVec2 lsz = DrawTextAt(pdl, nullptr, kFontSmall, mx, y, kColTextDim, left.c_str());
            if (right.empty()) return;
            DrawUiIcon(pdl, state.assets, UiIcon::ChevronDown, ImVec2(mx + lsz.x + Px(13.0f), y), Px(10.0f), kColIcon);
            DrawTextAt(pdl, nullptr, kFontSmall, mx + lsz.x + Px(19.0f), y, kColTextDim, right.c_str());
        };
        char buf[128];
        if (selAsset) {
            const char* chName = selAsset->channels == 1 ? "Mono" : "Stereo";
            DrawTextAt(pdl, state.boldFont, kFontSmall, mx, my, kColText, selAsset->name.c_str());
            int row = 1;
            if (selAsset->hasVideo) {
                std::snprintf(buf, sizeof(buf), "%s, %d x %d (1.0)", selAsset->isStill ? "Still Image" : "Movie", selAsset->width, selAsset->height);
                lineWithChevron(row++, buf, usedText("video", CountAssetUses(seq.videoTracks, selAsset->id)));
                std::snprintf(buf, sizeof(buf), "%s, %.2fp", FormatTimecode(selAsset->duration, selAsset->fps).c_str(), selAsset->fps.ToDouble());
                lineWithChevron(row++, buf, "");
            }
            if (selAsset->hasAudio) {
                if (selAsset->audioStreamCount > 1) std::snprintf(buf, sizeof(buf), "%d Hz - Compressed - %d %s", selAsset->sampleRate, selAsset->audioStreamCount, chName);
                else std::snprintf(buf, sizeof(buf), "%d Hz - Compressed - %s", selAsset->sampleRate, chName);
                lineWithChevron(row++, buf, usedText("audio", CountAssetUses(seq.audioTracks, selAsset->id)));
            }
        } else if (hasSequence) {
            DrawTextAt(pdl, state.boldFont, kFontSmall, mx, my, kColText, seq.name.c_str());
            std::snprintf(buf, sizeof(buf), "Sequence, %d x %d (1.0)", seq.width, seq.height);
            lineWithChevron(1, buf, "");
            std::snprintf(buf, sizeof(buf), "%s, %.2fp", FormatTimecode(seq.Duration(), seq.fps).c_str(), seq.fps.ToDouble());
            lineWithChevron(2, buf, "");
            std::snprintf(buf, sizeof(buf), "%d Hz - Stereo", seq.sampleRate);
            lineWithChevron(3, buf, "");
        }
        headY += Px(95.0f);
    }

    if (!isEmptyProject) {
        // ---------- Breadcrumb row ----------
        const bool insideBin = (state.selectedBinId != 0);
        const char* binName = FindCurrentBinName(state.project, state.selectedBinId);
        const std::string crumbText = insideBin && binName ? std::string(binName) : (state.project.name + ".kproj");
        const float crumbY = headY + Px(14.5f);
        ImGui::SetCursorScreenPos(ImVec2(org.x, crumbY - Px(10.0f)));
        if (ImGui::InvisibleButton("##projUpBin", ImVec2(Px(24.0f), Px(20.0f))) && insideBin) state.selectedBinId = 0;
        const bool upHov = ImGui::IsItemHovered() && insideBin;
        DrawUiIcon(pdl, state.assets, UiIcon::FolderBreadcrumb, ImVec2(org.x + Px(12.0f), crumbY), Px(16.0f),
                   upHov ? kColTextBright : (insideBin ? kColIcon : IM_COL32(120, 120, 120, 255)));
        if (upHov) ImGui::SetTooltip("Navigate to Parent Bin");
        DrawTextAt(pdl, nullptr, kFontUi, org.x + Px(30.0f), crumbY, kColTextDim, crumbText.c_str());

        // ---------- Search row ----------
        const float searchY = headY + Px(47.0f);
        const float boxW = std::min(Px(200.0f), std::max(Px(100.0f), availW - Px(190.0f)));
        const float boxH = Px(24.0f);
        const ImVec2 sp(org.x, searchY - boxH * 0.5f);
        ImGui::SetCursorScreenPos(sp);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, Px(4.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(Px(28.0f), (boxH - fontSz) * 0.5f));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, kColBgInput);
        ImGui::PushStyleColor(ImGuiCol_Border, kColBorderInput);
        ImGui::SetNextItemWidth(boxW);
        ImGui::InputTextWithHint("##projSearch", "", state.projectSearch, sizeof(state.projectSearch));
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(3);
        DrawUiIcon(pdl, state.assets, UiIcon::Search, ImVec2(sp.x + Px(15.0f), searchY), Px(16.0f), kColIcon);

        const ImVec2 sbC(sp.x + boxW + Px(20.0f), searchY);
        ImGui::SetCursorScreenPos(ImVec2(sbC.x - Px(11.0f), sbC.y - Px(11.0f)));
        if (ImGui::InvisibleButton("##newSearchBin", ImVec2(Px(22.0f), Px(22.0f)))) {
            state.history.PushSnapshot(state.project);
            Bin b;
            b.id = state.project.AllocId();
            b.name = "Search Bin";
            state.project.bins.push_back(std::move(b));
            state.SetToast("Created Search Bin");
        }
        const bool sbHov = ImGui::IsItemHovered();
        if (sbHov) ImGui::SetTooltip("New Search Bin");
        DrawUiIcon(pdl, state.assets, UiIcon::SearchBin, sbC, Px(15.0f), sbHov ? kColTextBright : kColIcon);

        const bool anySelected = selAsset != nullptr || state.selectedBinId != 0 || (hasSequence && state.selectedAssetId == 0);
        char cntBuf[48];
        if (anySelected) std::snprintf(cntBuf, sizeof(cntBuf), "1 of %zu item%s selected", totalItems, totalItems == 1 ? "" : "s");
        else std::snprintf(cntBuf, sizeof(cntBuf), "%zu item%s", totalItems, totalItems == 1 ? "" : "s");
        DrawTextAt(pdl, nullptr, kFontUi, org.x + availW, searchY, kColTextDim, cntBuf, 1.0f);

        headY += Px(69.0f);
    }
    ImGui::SetCursorScreenPos(ImVec2(org.x, headY));

    // Build flat entries sorted respecting Bins Always on Top
    std::vector<ProjectListEntry> entries;
    for (const auto& b : state.project.bins) {
        if (!MatchesSearch(b.name, state.projectSearch)) continue;
        entries.push_back({ true, b.id, b.name, 0 });
    }
    for (const auto& a : state.project.assets) {
        if (state.selectedBinId != 0 && a.binId != state.selectedBinId) continue;
        if (!MatchesSearch(a.name, state.projectSearch)) continue;
        entries.push_back({ false, a.id, a.name, a.duration });
    }
    if (hasSequence && state.selectedBinId == 0 && MatchesSearch(seq.name, state.projectSearch)) {
        entries.push_back({ false, 0, seq.name, seq.Duration() }); // id 0 = the active sequence
    }
    if (state.binsAlwaysOnTop) {
        SortProjectItemsBinsOnTop(entries, state.sortAscending, state.sortByDuration);
    } else {
        std::sort(entries.begin(), entries.end(), [&](const ProjectListEntry& a, const ProjectListEntry& b) {
            if (state.sortByDuration && a.duration != b.duration) {
                return state.sortAscending ? (a.duration < b.duration) : (a.duration > b.duration);
            }
            const int cmp = CompareNameCI(a.name, b.name);
            return cmp != 0 ? (state.sortAscending ? cmp < 0 : cmp > 0) : a.id < b.id;
        });
    }

    const float footerH = Px(41.0f);
    bool anyItemHovered = false;
    bool headerHovered = false;
    float tableHeaderBottomY = 0.0f;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.106f, 0.106f, 0.106f, 1.0f)); // #1B1B1B
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.055f, 0.055f, 0.055f, 1.0f));  // #0E0E0E
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0.106f, 0.106f, 0.106f, 1.0f)); // #1B1B1B
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.286f, 0.286f, 0.286f, 1.0f)); // #494949
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(0.384f, 0.384f, 0.384f, 1.0f)); // #626262
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImVec4(0.580f, 0.580f, 0.600f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const ImVec2 areaRect0 = ImGui::GetCursorScreenPos();
    ImGui::BeginChild("##AssetArea", ImVec2(0.0f, -footerH), false);
    const ImVec2 areaSize = ImGui::GetWindowSize();

    if (isEmptyProject) {
        // ---------- Empty Project CTA ----------
        const ImVec2 areaSz = ImGui::GetContentRegionAvail();
        const ImVec2 a0 = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();

        const float cx = a0.x + areaSz.x * 0.5f;
        const float cy = a0.y + areaSz.y * 0.44f;

        if (!DrawUiIcon(dl, state.assets, UiIcon::MediaAV, ImVec2(cx, cy - 52.0f), 30.0f, kColTextMuted)) {
            dl->AddRect(ImVec2(cx - 14.0f, cy - 64.0f), ImVec2(cx + 14.0f, cy - 40.0f), kColTextMuted, 3.0f, 0, 1.5f);
        }

        if (state.boldFont) ImGui::PushFont(state.boldFont);
        const char* heading = "Add your media";
        const ImVec2 hSz = ImGui::CalcTextSize(heading);
        dl->AddText(ImVec2(cx - hSz.x * 0.5f, cy - 22.0f), kColTextBright, heading);
        if (state.boldFont) ImGui::PopFont();

        const char* sub = "Drag media files or import them to begin";
        const ImVec2 sSz = ImGui::CalcTextSize(sub);
        dl->AddText(ImVec2(cx - sSz.x * 0.5f, cy - 2.0f), kColTextMuted, sub);

        ImGui::SetCursorScreenPos(ImVec2(cx - 58.0f, cy + 26.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 14.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.024f, 0.424f, 0.906f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.298f, 0.620f, 0.961f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.082f, 0.451f, 0.902f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        if (ImGui::Button("Import media", ImVec2(116.0f, 28.0f))) {
            state.requestImportDialog = true;
        }
        anyItemHovered |= ImGui::IsItemHovered();
        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar();

        const char* stockTxt = "Import Media from Stock";
        const ImVec2 stSz = ImGui::CalcTextSize(stockTxt);
        ImGui::SetCursorScreenPos(ImVec2(cx - stSz.x * 0.5f, cy + 64.0f));
        if (ImGui::InvisibleButton("##stockLink", stSz)) {
            state.SetToast("Local-first NLE: import local files via Ctrl+I");
        }
        anyItemHovered |= ImGui::IsItemHovered();
        dl->AddText(ImVec2(cx - stSz.x * 0.5f, cy + 64.0f),
                    ImGui::IsItemHovered() ? kColAccentHover : kColAccentBright, stockTxt);
    } else {
        if (state.selectedBinId != 0) {
            if (ImGui::Selectable("..  (All Media)")) state.selectedBinId = 0;
            anyItemHovered |= ImGui::IsItemHovered();
        }

        if (!state.projectIconView && !state.projectFreeformView) {
            // ---------- 7-COLUMN LIST VIEW ----------
            const float rowH = Px(24.0f);
            const float hdrH = Px(24.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(0.0f, 0.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, Px(12.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 0.0f);
            ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(50, 50, 50, 255));
            ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(42, 42, 42, 255));
            ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32(56, 56, 56, 255));
            const ImGuiTableFlags tblFlags = ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_Resizable |
                                             ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY;
            if (ImGui::BeginTable("##ProjList", 7, tblFlags)) {
                static const char* const kCols[7] = { "Name", "Frame Rate", "Media Start", "Media End", "Media Duration", "Video In Point", "Video Out Point" };
                for (int ci = 0; ci < 7; ++ci) ImGui::TableSetupColumn(kCols[ci], ImGuiTableColumnFlags_WidthFixed, Px(ci == 0 ? 233.0f : (ci < 5 ? 100.0f : 110.0f)));
                ImGui::TableSetupScrollFreeze(0, 1);
                ImDrawList* dl = ImGui::GetWindowDrawList();

                ImGui::TableNextRow(0, hdrH);
                for (int ci = 0; ci < 7; ++ci) {
                    ImGui::TableSetColumnIndex(ci);
                    const ImVec2 hp = ImGui::GetCursorScreenPos();
                    const bool hdrClick = ImGui::InvisibleButton((std::string("##phdr") + std::to_string(ci)).c_str(), ImVec2(std::max(10.0f, ImGui::GetColumnWidth(ci)), hdrH));
                    headerHovered |= ImGui::IsItemHovered();
                    if (hdrClick && (ci == 0 || ci == 4)) {
                        state.sortAscending = !state.sortAscending;
                        state.sortByDuration = (ci == 4);
                    }
                    const float tx = hp.x + (ci == 0 ? Px(32.0f) : 0.0f);
                    const float ty = hp.y + hdrH * 0.5f - Px(1.0f);
                    const ImVec2 tsz = DrawTextAt(dl, nullptr, kFontUi, tx, ty, kColTextDim, kCols[ci]);
                    if (ci == (state.sortByDuration ? 4 : 0)) {
                        DrawUiIcon(dl, state.assets, state.sortAscending ? UiIcon::SortUp : UiIcon::SortDown, ImVec2(tx + tsz.x + Px(10.0f), ty - 1.0f), Px(11.0f), kColIcon);
                    }
                    tableHeaderBottomY = std::max(tableHeaderBottomY, hp.y + hdrH);
                }

                for (const auto& e : entries) {
                    const bool isSeq = !e.isBin && e.id == 0;
                    const MediaAsset* asset = (e.isBin || isSeq) ? nullptr : state.project.FindAsset(e.id);
                    if (!e.isBin && !isSeq && !asset) continue;

                    ImGui::TableNextRow(0, rowH);
                    ImGui::PushID(isSeq ? "active_seq" : "item");
                    ImGui::PushID(static_cast<int>(e.id));
                    ImGui::TableSetColumnIndex(0);
                    const ImVec2 ip = ImGui::GetCursorScreenPos();
                    const float midY = ip.y + (rowH - 1.0f) * 0.5f;
                    const bool sel = e.isBin ? (state.selectedBinId == e.id) : (state.selectedAssetId == e.id);
                    const bool clicked = ImGui::Selectable("##row", sel, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0.0f, rowH));
                    anyItemHovered |= ImGui::IsItemHovered();
                    const bool dbl = clicked && ImGui::IsMouseDoubleClicked(0);

                    if (asset && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
                        EntityId payload = asset->id;
                        ImGui::SetDragDropPayload("KINETIK_ASSET", &payload, sizeof(payload));
                        ImGui::TextUnformatted(asset->name.c_str());
                        ImGui::EndDragDropSource();
                    }
                    if (clicked && e.isBin) {
                        state.selectedBinId = sel ? 0 : e.id;
                    } else if (clicked && isSeq) {
                        state.selectedAssetId = 0;
                        if (dbl) { state.timelineClosed = false; ImGui::SetWindowFocus("###Timeline"); }
                    } else if (clicked) {
                        state.selectedAssetId = asset->id;
                        state.sourceAssetId = asset->id;
                        state.sourcePlayhead = 0;
                        state.sourceIn = -1;
                        state.sourceOut = -1;
                        if (dbl) TryAppendAssetWithMismatchCheck(state, asset->id, state.project.sequence.Duration());
                    }

                    DrawLabelSwatch(dl, ImVec2(ip.x + Px(15.0f), midY), isSeq, e.isBin, asset);
                    DrawUiIcon(dl, state.assets, e.isBin ? UiIcon::Folder : (isSeq ? UiIcon::Sequence : PickAssetIcon(*asset)),
                               ImVec2(ip.x + Px(64.0f), midY), Px(16.0f), e.isBin ? kColIcon : IM_COL32_WHITE);
                    DrawTextAt(dl, nullptr, kFontUi, ip.x + Px(81.0f), midY, kColTextDim, e.name.c_str());

                    auto cell = [&](int ci, const std::string& text, ImU32 col) {
                        if (ImGui::TableSetColumnIndex(ci)) DrawTextAt(dl, nullptr, kFontUi, ImGui::GetCursorScreenPos().x, midY, col, text.c_str());
                    };
                    if (!e.isBin) {
                        const Rational fps = (asset && asset->hasVideo && !asset->isStill) ? asset->fps : seq.fps;
                        const TickTime frame = FrameDurationTicks(fps);
                        const std::string zero = FormatTimecode(0, fps);
                        const std::string last = FormatTimecode(std::max<TickTime>(0, e.duration - frame), fps);
                        char rate[32];
                        if (asset && (!asset->hasVideo || asset->isStill)) std::snprintf(rate, sizeof(rate), "%d Hz", asset->sampleRate);
                        else std::snprintf(rate, sizeof(rate), "%.2f fps", fps.ToDouble());
                        cell(1, rate, kColTextDim);
                        cell(2, zero, kColTextDim);
                        cell(3, last, kColTextDim);
                        cell(4, FormatTimecode(e.duration, fps), kColTextDim);
                        cell(5, zero, kColAccentBright);
                        cell(6, last, kColAccentBright);
                    }
                    ImGui::TableSetColumnIndex(0);
                    const float listX0 = areaRect0.x, listX1 = areaRect0.x + areaSize.x;
                    dl->PushClipRect(ImVec2(listX0, tableHeaderBottomY), ImVec2(listX1, areaRect0.y + areaSize.y), false);
                    dl->AddRectFilled(ImVec2(listX0, ip.y + rowH - 1.0f), ImVec2(listX1, ip.y + rowH), IM_COL32(12, 12, 12, 255));
                    dl->PopClipRect();
                    ImGui::PopID();
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::PopStyleColor(3);
            ImGui::PopStyleVar(4);
        } else {
            // ---------- ICON / FREEFORM VIEW (Real Decoded D3D11 Thumbnails!) ----------
            const float cardW = 96.0f + std::clamp(state.projectThumbScale, 0.0f, 1.0f) * 84.0f;
            const float thumbH = std::round(cardW * 0.54f);
            const float cardH = thumbH + 22.0f;
            const float panelW = std::max(cardW, ImGui::GetContentRegionAvail().x);
            const int cols = std::max(1, static_cast<int>(panelW / (cardW + 6.0f)));
            int col = 0;
            ImDrawList* dl = ImGui::GetWindowDrawList();

            ImGui::SetCursorPos(ImVec2(6.0f, 6.0f));
            for (const auto& e : entries) {
                if (!e.isBin && e.id == 0) continue; // sequences are listed in List View
                ImGui::PushID(static_cast<int>(e.id));
                if (col > 0) ImGui::SameLine(0.0f, 6.0f);
                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const ImVec2 p1(p0.x + cardW, p0.y + cardH);
                const bool clicked = ImGui::InvisibleButton("##card", ImVec2(cardW, cardH));
                const bool hovered = ImGui::IsItemHovered();
                anyItemHovered |= hovered;

                dl->AddRectFilled(p0, p1, kColBgElevated, 3.0f);
                if (e.isBin) {
                    if (!DrawUiIcon(dl, state.assets, UiIcon::Folder, ImVec2(p0.x + cardW * 0.5f, p0.y + thumbH * 0.5f), 32.0f)) {
                        icons::DrawBinFolder(dl, ImVec2(p0.x + cardW * 0.5f, p0.y + thumbH * 0.5f), 18.0f, IM_COL32(236, 188, 66, 255));
                    }
                    if (clicked) state.selectedBinId = (state.selectedBinId == e.id) ? 0 : e.id;
                } else {
                    const MediaAsset* asset = state.project.FindAsset(e.id);
                    if (asset) {
                        auto tit = state.thumbSrvs.find(asset->id);
                        if (state.projectShowThumbnails && tit != state.thumbSrvs.end() && tit->second) {
                            dl->AddImage(reinterpret_cast<ImTextureID>(tit->second.Get()),
                                         ImVec2(p0.x + 2.0f, p0.y + 2.0f), ImVec2(p1.x - 2.0f, p0.y + thumbH));
                        } else {
                            dl->AddRectFilled(ImVec2(p0.x + 2.0f, p0.y + 2.0f), ImVec2(p1.x - 2.0f, p0.y + thumbH),
                                              asset->hasVideo ? kColVideoHeader : kColAudioHeader, 2.0f);
                        }
                        dl->AddRectFilled(ImVec2(p0.x + 3.0f, p0.y + thumbH - 16.0f), ImVec2(p0.x + 19.0f, p0.y + thumbH - 1.0f), IM_COL32(0, 0, 0, 185), 2.0f);
                        if (!DrawUiIcon(dl, state.assets, PickAssetIcon(*asset), ImVec2(p0.x + 11.0f, p0.y + thumbH - 8.5f), 13.0f)) {
                            const ImVec2 ic(p0.x + 11.0f, p0.y + thumbH - 8.5f);
                            if (asset->hasVideo) icons::DrawFilmIcon(dl, ic, 5.2f, IM_COL32(140, 195, 255, 255));
                            else icons::DrawWaveformMiniIcon(dl, ic, 5.2f, IM_COL32(140, 220, 130, 255));
                        }
                        const std::string dur = FormatTimecode(asset->duration, seq.fps);
                        const ImVec2 dsz = ImGui::CalcTextSize(dur.c_str());
                        dl->AddRectFilled(ImVec2(p1.x - dsz.x - 8.0f, p0.y + thumbH - 18.0f), ImVec2(p1.x - 3.0f, p0.y + thumbH - 2.0f), IM_COL32(0, 0, 0, 190), 2.0f);
                        dl->AddText(ImVec2(p1.x - dsz.x - 5.5f, p0.y + thumbH - 17.5f), kColText, dur.c_str());

                        if (clicked) {
                            state.selectedAssetId = asset->id;
                            state.sourceAssetId = asset->id;
                            state.sourcePlayhead = 0;
                        }
                        if (clicked && ImGui::IsMouseDoubleClicked(0)) {
                            TryAppendAssetWithMismatchCheck(state, asset->id, state.project.sequence.Duration());
                        }
                        if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
                            EntityId payload = asset->id;
                            ImGui::SetDragDropPayload("KINETIK_ASSET", &payload, sizeof(payload));
                            ImGui::TextUnformatted(asset->name.c_str());
                            ImGui::EndDragDropSource();
                        }
                    }
                }
                const bool isSel = (!e.isBin && state.selectedAssetId == e.id);
                dl->AddRect(p0, p1, isSel ? kColAccentBright : (hovered ? kColBorderLight : kColBorder), 3.0f, 0, isSel ? 1.8f : 1.0f);
                dl->PushClipRect(ImVec2(p0.x + 3.0f, p0.y + thumbH + 2.0f), ImVec2(p1.x - 3.0f, p1.y), true);
                dl->AddText(ImVec2(p0.x + 4.0f, p0.y + thumbH + (20.0f - fontSz) * 0.5f), kColText, e.name.c_str());
                dl->PopClipRect();

                ImGui::PopID();
                col = (col + 1) % cols;
            }
        }
    }

    // Bulletproof empty-area double-click to Import Media across empty, List, Icon, and Freeform views.
    const bool inBodyBelowHeader = isEmptyProject || state.projectIconView || state.projectFreeformView ||
                                   (ImGui::GetIO().MousePos.y > tableHeaderBottomY);
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
        !anyItemHovered && !headerHovered && inBodyBelowHeader &&
        ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        state.requestImportDialog = true;
    }
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
        !anyItemHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        ImGui::OpenPopup("##ProjectPanelMenu");
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(1);
    ImGui::PopStyleColor(6);

    // Draw clean 1px #0E0E0E border starting cleanly BELOW the seamless #1B1B1B header row.
    if (!isEmptyProject && tableHeaderBottomY > areaRect0.y) {
        pdl->AddRect(ImVec2(areaRect0.x, tableHeaderBottomY),
                     ImVec2(areaRect0.x + areaSize.x, areaRect0.y + areaSize.y),
                     IM_COL32(14, 14, 14, 255), 0.0f, 0, 1.0f);
    }

    // ---------- FOOTER ACTION BAR ----------
    ImDrawList* fdl = ImGui::GetWindowDrawList();
    const ImVec2 winPos = ImGui::GetWindowPos();
    const ImVec2 winSize = ImGui::GetWindowSize();
    const float footY = std::round(winPos.y + winSize.y - Px(21.0f));
    auto footerIconBtn = [&](const char* id, const char* tip, float cx, bool active, bool disabled, UiIcon icon, float iconPx = 16.0f) -> bool {
        const float half = Px(12.0f);
        const ImVec2 p0(std::round(cx) - half, footY - half);
        const ImVec2 p1(p0.x + half * 2.0f, p0.y + half * 2.0f);
        ImGui::SetCursorScreenPos(p0);
        const bool clk = ImGui::InvisibleButton(id, ImVec2(half * 2.0f, half * 2.0f));
        const bool hov = ImGui::IsItemHovered();
        if (active) fdl->AddRectFilled(p0, p1, kColBtnActive, Px(4.0f));
        else if (hov && !disabled) fdl->AddRectFilled(p0, p1, kColBgHover, Px(4.0f));
        const ImU32 tint = (icon == UiIcon::ProjectWritable) ? IM_COL32_WHITE
                           : (active || (hov && !disabled)) ? kColTextBright : kColIcon;
        DrawUiIcon(fdl, state.assets, icon, ImVec2(p0.x + half, footY), Px(iconPx), tint);
        if (hov && tip && state.prefs.showTooltips) ImGui::SetTooltip("%s", tip);
        return clk && !disabled;
    };

    // Left: writable | list | icon | freeform | zoom | sort
    const float fx = winPos.x;
    if (footerIconBtn("##writable", "Project is Writable", fx + Px(28.0f), false, false, UiIcon::ProjectWritable, 15.0f)) state.SetToast("Project is writable");
    if (footerIconBtn("##listv", "List View", fx + Px(61.0f), !state.projectIconView && !state.projectFreeformView, false, UiIcon::ListView)) {
        state.projectIconView = false;
        state.projectFreeformView = false;
    }
    if (footerIconBtn("##iconv", "Icon View", fx + Px(93.0f), state.projectIconView && !state.projectFreeformView, false, UiIcon::IconView, 14.0f)) {
        state.projectIconView = true;
        state.projectFreeformView = false;
    }
    if (footerIconBtn("##freev", "Freeform View", fx + Px(125.0f), state.projectFreeformView, false, UiIcon::FreeformView, 19.0f)) {
        state.projectIconView = true;
        state.projectFreeformView = true;
    }
    {
        const float x0 = fx + Px(157.0f);
        const float x1 = fx + Px(227.0f);
        ImGui::SetCursorScreenPos(ImVec2(x0 - Px(6.0f), footY - Px(10.0f)));
        ImGui::InvisibleButton("##projZoom", ImVec2(x1 - x0 + Px(12.0f), Px(20.0f)));
        if (ImGui::IsItemActive()) state.projectThumbScale = std::clamp((ImGui::GetIO().MousePos.x - x0) / (x1 - x0), 0.0f, 1.0f);
        const float knobX = std::round(x0 + std::clamp(state.projectThumbScale, 0.0f, 1.0f) * (x1 - x0));
        const float gap = Px(9.0f);
        const ImU32 lineCol = IM_COL32(84, 84, 84, 255);
        if (knobX - gap > x0) fdl->AddRectFilled(ImVec2(x0, footY - 1.0f), ImVec2(knobX - gap, footY + 1.0f), lineCol);
        if (knobX + gap < x1) fdl->AddRectFilled(ImVec2(knobX + gap, footY - 1.0f), ImVec2(x1, footY + 1.0f), lineCol);
        fdl->AddCircle(ImVec2(knobX, footY), 4.5f, kColIcon, 18, 2.0f);
    }
    if (footerIconBtn("##sortord", "Sort Icons", fx + Px(253.0f), false, false, UiIcon::SortOrder, 14.0f)) {
        state.sortAscending = !state.sortAscending;
        state.SetToast(state.sortAscending ? "Sorted ascending" : "Sorted descending");
    }

    // Right: automate to sequence | new bin | new item | clear
    const float fr = std::max(winPos.x + winSize.x, fx + Px(410.0f));
    const bool hasAssetSel = (state.selectedAssetId != 0 && selAsset != nullptr);
    if (footerIconBtn("##autoSeq", "Automate to Sequence", fr - Px(125.0f), false, !hasAssetSel, UiIcon::AutomateToSeq)) {
        TryAppendAssetWithMismatchCheck(state, state.selectedAssetId, state.project.sequence.Duration());
    }
    if (footerIconBtn("##newbin", "New Bin", fr - Px(93.0f), false, false, UiIcon::NewBin, 15.0f)) {
        state.history.PushSnapshot(state.project);
        Bin b;
        b.id = state.project.AllocId();
        b.name = "Bin " + std::to_string(state.project.bins.size() + 1);
        state.project.bins.push_back(std::move(b));
    }
    if (footerIconBtn("##newseq", "New Item / Sequence Settings", fr - Px(61.0f), false, false, UiIcon::NewItem, 15.0f)) {
        state.showSequenceSettingsModal = true;
    }
    if (footerIconBtn("##del", "Clear", fr - Px(29.0f), false, !hasAssetSel, UiIcon::Trash, 14.0f)) {
        state.history.PushSnapshot(state.project);
        auto& as = state.project.assets;
        as.erase(std::remove_if(as.begin(), as.end(), [&](const MediaAsset& a) { return a.id == state.selectedAssetId; }), as.end());
        state.selectedAssetId = 0;
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace kinetik::ui

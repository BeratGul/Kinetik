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

void DrawLabelSwatch(ImDrawList* dl, ImVec2 p0, bool isSeq, bool isBin, const MediaAsset* a) {
    ImU32 fill = IM_COL32(110, 157, 201, 255);
    ImU32 border = 0;
    if (isSeq) {
        fill = IM_COL32(29, 104, 53, 255);     // #1D6835 sequence green
        border = IM_COL32(54, 168, 82, 255);   // #36A852 crisp border
    } else if (isBin) {
        fill = IM_COL32(200, 148, 60, 255);    // #C8943C amber
    } else if (a) {
        if (a->isStill) fill = IM_COL32(210, 130, 200, 255);            // #D282C8 pink
        else if (a->hasVideo && a->hasAudio) fill = IM_COL32(110, 157, 201, 255); // #6E9DC9 iris/cerulean
        else if (a->hasVideo) fill = IM_COL32(166, 144, 224, 255);      // #A690E0 lavender
        else fill = IM_COL32(41, 184, 100, 255);                        // #29B864 green audio
    }
    const ImVec2 p1(p0.x + 11.0f, p0.y + 11.0f);
    dl->AddRectFilled(p0, p1, fill, 2.0f);
    if (border != 0) dl->AddRect(p0, p1, border, 2.0f, 0, 1.0f);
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
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
    static bool s_projVisible = true;
    const std::string winTitle = "  Project: " + state.project.name + (s_projVisible ? "      " : "  ") + "###Project";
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

    const float availTopW = ImGui::GetContentRegionAvail().x;

    // ---------- Optional Top Preview Thumbnail + Metadata Header (default OFF) ----------
    if (state.projectShowPreviewArea && !isEmptyProject) {
        const ImVec2 hp0 = ImGui::GetCursorScreenPos();
        const float thumbW = 70.0f;
        const float thumbH = 44.0f;
        pdl->AddRectFilled(hp0, ImVec2(hp0.x + thumbW, hp0.y + thumbH), IM_COL32(0, 0, 0, 255));
        if (selAsset && selAsset->hasVideo) {
            auto tit = state.thumbSrvs.find(selAsset->id);
            if (tit != state.thumbSrvs.end() && tit->second) {
                pdl->AddImage(reinterpret_cast<ImTextureID>(tit->second.Get()),
                              ImVec2(hp0.x + 1.0f, hp0.y + 1.0f), ImVec2(hp0.x + thumbW - 1.0f, hp0.y + thumbH - 1.0f));
            }
        }
        pdl->AddRect(hp0, ImVec2(hp0.x + thumbW, hp0.y + thumbH), kColBorder);
        if (!DrawUiIcon(pdl, state.assets, UiIcon::Snapshot, ImVec2(hp0.x + 8.0f, hp0.y + thumbH + 9.0f), 12.0f, kColTextMuted)) {
            icons::DrawCamera(pdl, ImVec2(hp0.x + 8.0f, hp0.y + thumbH + 9.0f), 5.0f, kColTextMuted);
        }

        const float metaX = hp0.x + thumbW + 10.0f;
        char line1[128], line2[128], line3[128];
        if (selAsset) {
            std::snprintf(line1, sizeof(line1), "%s, %d x %d (1.0)", selAsset->hasVideo ? "Video" : "Audio", selAsset->width, selAsset->height);
            std::snprintf(line2, sizeof(line2), "%s, %.2f fps", FormatTimecode(selAsset->duration, seq.fps).c_str(), selAsset->fps.ToDouble());
            if (selAsset->audioStreamCount > 1) {
                std::snprintf(line3, sizeof(line3), "%d Hz - %s (%d tracks)", selAsset->sampleRate, selAsset->channels == 1 ? "Mono" : "Stereo", selAsset->audioStreamCount);
            } else {
                std::snprintf(line3, sizeof(line3), "%d Hz - %s", selAsset->sampleRate, selAsset->channels == 1 ? "Mono" : "Stereo");
            }
            pdl->AddText(ImVec2(metaX, hp0.y - 1.0f), kColText, selAsset->name.c_str());
        } else {
            std::snprintf(line1, sizeof(line1), "Sequence, %d x %d (1.0)", seq.width, seq.height);
            std::snprintf(line2, sizeof(line2), "%s, %.2f fps", FormatTimecode(seq.Duration(), seq.fps).c_str(), seq.fps.ToDouble());
            std::snprintf(line3, sizeof(line3), "%d Hz - Stereo", seq.sampleRate);
            pdl->AddText(ImVec2(metaX, hp0.y - 1.0f), kColText, seq.name.c_str());
        }
        pdl->AddText(ImVec2(metaX, hp0.y + 13.0f), kColTextDim, line1);
        pdl->AddText(ImVec2(metaX, hp0.y + 27.0f), kColTextDim, line2);
        pdl->AddText(ImVec2(metaX, hp0.y + 41.0f), kColTextDim, line3);

        ImGui::Dummy(ImVec2(std::max(10.0f, availTopW), 62.0f));
        if (ImGui::IsItemClicked(1)) ImGui::OpenPopup("##ProjectPanelMenu");
    }

    const float availW = ImGui::GetContentRegionAvail().x;
    const size_t totalItems = (state.sequenceActive || state.HasAnyClips() ? 1 : 0) +
                              state.project.assets.size() + state.project.bins.size();

    if (!isEmptyProject) {
        // ---------- Parent Bin / Breadcrumb Row ([S_FolderBreadcrumb] Untitled.kproj) ----------
        {
            const ImVec2 fp = ImGui::GetCursorScreenPos();
            const float rowH = 22.0f;
            const bool insideBin = (state.selectedBinId != 0);
            const char* binName = FindCurrentBinName(state.project, state.selectedBinId);
            const std::string crumbText = insideBin && binName ? std::string(binName) : (state.project.name + ".kproj");
            const float btnW = 22.0f;
            if (ImGui::InvisibleButton("##projUpBin", ImVec2(btnW, rowH)) && insideBin) {
                state.selectedBinId = 0;
            }
            const bool upHov = ImGui::IsItemHovered();
            const ImU32 bcCol = insideBin ? (upHov ? IM_COL32(240, 240, 240, 255) : IM_COL32(204, 204, 204, 255))
                                          : IM_COL32(140, 140, 140, 255);
            if (!DrawUiIcon(pdl, state.assets, UiIcon::FolderBreadcrumb, ImVec2(fp.x + 10.0f, fp.y + rowH * 0.5f), 16.0f, bcCol)) {
                icons::DrawBinFolder(pdl, ImVec2(fp.x + 10.0f, fp.y + rowH * 0.5f), 5.8f, bcCol);
            }
            if (upHov && insideBin) ImGui::SetTooltip("Navigate to Parent Bin");
            pdl->AddText(ImVec2(fp.x + 26.0f, fp.y + (rowH - fontSz) * 0.5f), IM_COL32(204, 204, 204, 255), crumbText.c_str());
        }

        // ---------- Search Row ([S_Search] [input]  [S_SmartBin]     1 item) ----------
        {
            const ImVec2 sp = ImGui::GetCursorScreenPos();
            const float rowH = 24.0f;
            const float boxW = std::min(220.0f, std::max(110.0f, availW - 140.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(24.0f, 3.5f));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.078f, 0.078f, 0.078f, 1.0f)); // #141414
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.220f, 0.220f, 0.220f, 1.0f));  // #383838
            ImGui::SetNextItemWidth(boxW);
            ImGui::InputTextWithHint("##projSearch", "", state.projectSearch, sizeof(state.projectSearch));
            const float actualH = ImGui::GetItemRectSize().y;
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(3);
            if (!DrawUiIcon(pdl, state.assets, UiIcon::Search, ImVec2(sp.x + 12.0f, sp.y + actualH * 0.5f + 0.5f), 13.5f, IM_COL32(176, 176, 176, 255))) {
                icons::DrawSearchIcon(pdl, ImVec2(sp.x + 12.0f, sp.y + actualH * 0.5f + 0.5f), 5.0f, kColTextDim);
            }

            // New Search Bin button (S_SmartBin)
            const ImVec2 sbPos(sp.x + boxW + 10.0f, sp.y + (actualH - 22.0f) * 0.5f);
            ImGui::SetCursorScreenPos(sbPos);
            if (ImGui::InvisibleButton("##newSearchBin", ImVec2(22.0f, 22.0f))) {
                state.history.PushSnapshot(state.project);
                Bin b;
                b.id = state.project.AllocId();
                b.name = "Search Bin";
                state.project.bins.push_back(std::move(b));
                state.SetToast("Created Search Bin");
            }
            const bool sbHov = ImGui::IsItemHovered();
            if (sbHov) {
                pdl->AddRectFilled(sbPos, ImVec2(sbPos.x + 22.0f, sbPos.y + 22.0f), IM_COL32(51, 51, 51, 255), 3.0f);
                ImGui::SetTooltip("New Search Bin");
            }
            if (!DrawUiIcon(pdl, state.assets, UiIcon::SearchBin, ImVec2(sbPos.x + 11.0f, sbPos.y + 11.0f), 16.0f,
                                  sbHov ? IM_COL32(240, 240, 240, 255) : IM_COL32(192, 192, 192, 255))) {
                icons::DrawBinFolder(pdl, ImVec2(sbPos.x + 11.0f, sbPos.y + 11.0f), 5.5f, kColTextDim);
            }

            // Right-aligned item count ("1 item" / "N items")
            char cntBuf[32];
            if (totalItems == 1) std::snprintf(cntBuf, sizeof(cntBuf), "1 item");
            else std::snprintf(cntBuf, sizeof(cntBuf), "%zu items", totalItems);
            const ImVec2 csz = ImGui::CalcTextSize(cntBuf);
            pdl->AddText(ImVec2(sp.x + availW - csz.x - 8.0f, sp.y + (actualH - fontSz) * 0.5f), kColTextDim, cntBuf);

            ImGui::SetCursorScreenPos(ImVec2(sp.x, sp.y + std::max(rowH, actualH) + 4.0f));
        }
    }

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

    const float footerH = 30.0f;
    bool anyItemHovered = false;
    bool headerHovered = false;
    float tableHeaderBottomY = 0.0f;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.114f, 0.114f, 0.114f, 1.0f)); // #1D1D1D
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.055f, 0.055f, 0.055f, 1.0f));  // #0E0E0E
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0.114f, 0.114f, 0.114f, 1.0f)); // #1D1D1D
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.294f, 0.294f, 0.294f, 1.0f)); // #4B4B4B
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(0.384f, 0.384f, 0.384f, 1.0f)); // #626262
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImVec4(0.451f, 0.451f, 0.451f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 7.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 1.0f);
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
            ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(8.0f, 4.0f));
            ImGui::PushStyleColor(ImGuiCol_TableBorderStrong, ImVec4(0.114f, 0.114f, 0.114f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_TableBorderLight, ImVec4(0.055f, 0.055f, 0.055f, 1.0f)); // #0E0E0E
            const ImGuiTableFlags tblFlags = ImGuiTableFlags_BordersInnerH |
                                             ImGuiTableFlags_NoBordersInBody |
                                             ImGuiTableFlags_Resizable |
                                             ImGuiTableFlags_ScrollX;
            if (ImGui::BeginTable("##ProjList", 7, tblFlags)) {
                ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, 165.0f);
                ImGui::TableSetupColumn("Frame Rate", ImGuiTableColumnFlags_WidthFixed, 76.0f);
                ImGui::TableSetupColumn("Media Start", ImGuiTableColumnFlags_WidthFixed, 82.0f);
                ImGui::TableSetupColumn("Media End", ImGuiTableColumnFlags_WidthFixed, 82.0f);
                ImGui::TableSetupColumn("Media Duration", ImGuiTableColumnFlags_WidthFixed, 92.0f);
                ImGui::TableSetupColumn("Video In Point", ImGuiTableColumnFlags_WidthFixed, 88.0f);
                ImGui::TableSetupColumn("Video Out Point", ImGuiTableColumnFlags_WidthFixed, 88.0f);

                // Seamless #1D1D1D table header row (no ImGuiTableRowFlags_Headers -> zero vertical dividers).
                const float hdrH = 24.0f;
                ImGui::TableNextRow(0, hdrH);
                ImDrawList* hdl = ImGui::GetWindowDrawList();
                const char* colNames[7] = { "Name", "Frame Rate", "Media Start", "Media End", "Media Duration", "Video In Point", "Video Out Point" };
                for (int ci = 0; ci < 7; ++ci) {
                    ImGui::TableSetColumnIndex(ci);
                    const ImVec2 hp = ImGui::GetCursorScreenPos();
                    const float cw = ImGui::GetColumnWidth(ci);
                    const bool hdrClick = ImGui::InvisibleButton((std::string("##phdr") + std::to_string(ci)).c_str(), ImVec2(std::max(10.0f, cw), hdrH));
                    headerHovered |= ImGui::IsItemHovered();
                    if (hdrClick && ci == 0) {
                        state.sortAscending = !state.sortAscending;
                        state.sortByDuration = false;
                    } else if (hdrClick && ci == 4) {
                        state.sortAscending = !state.sortAscending;
                        state.sortByDuration = true;
                    }
                    const float tx = hp.x + (ci == 0 ? 34.0f : 0.0f);
                    const float ty = hp.y + (hdrH - fontSz) * 0.5f - 1.0f;
                    hdl->AddText(ImVec2(tx, ty), IM_COL32(204, 204, 204, 255), colNames[ci]);
                    if (ci == 0) {
                        const ImVec2 nsz = ImGui::CalcTextSize("Name");
                        const UiIcon sIcon = state.sortAscending ? UiIcon::SortUp : UiIcon::SortDown;
                        const ImVec2 sc(tx + nsz.x + 8.0f, hp.y + hdrH * 0.5f - 1.0f);
                        if (!DrawUiIcon(hdl, state.assets, sIcon, sc, 10.0f, IM_COL32(204, 204, 204, 255))) {
                            const char* arrow = state.sortAscending ? "\xe2\x96\xb2" : "\xe2\x96\xbc";
                            hdl->AddText(ImVec2(sc.x - 4.0f, ty), IM_COL32(204, 204, 204, 255), arrow);
                        }
                    }
                    tableHeaderBottomY = std::max(tableHeaderBottomY, hp.y + hdrH);
                }

                ImDrawList* dl = ImGui::GetWindowDrawList();
                const float rowMinH = 24.0f;
                const ImU32 nameCol = IM_COL32(220, 220, 220, 255);
                const ImU32 metaCol = IM_COL32(204, 204, 204, 255);
                const ImU32 inPtBlue = IM_COL32(55, 141, 240, 255); // #378DF0

                if ((state.sequenceActive || state.HasAnyClips()) && MatchesSearch(seq.name, state.projectSearch) && state.selectedBinId == 0) {
                    ImGui::TableNextRow(0, rowMinH);
                    ImGui::PushID("active_seq");
                    ImGui::TableSetColumnIndex(0);
                    const ImVec2 ip = ImGui::GetCursorScreenPos();
                    const float rowMidY = ip.y + rowMinH * 0.5f - 2.0f;
                    const bool seqSel = (state.selectedAssetId == 0);
                    ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.0f, 0.5f));
                    const bool clicked = ImGui::Selectable(("##seqRow" + seq.name).c_str(), seqSel,
                                                           ImGuiSelectableFlags_SpanAllColumns, ImVec2(0.0f, rowMinH - 4.0f));
                    anyItemHovered |= ImGui::IsItemHovered();
                    ImGui::PopStyleVar();
                    if (clicked) state.selectedAssetId = 0;

                    DrawLabelSwatch(dl, ImVec2(ip.x + 2.0f, rowMidY - 5.5f), true, false, nullptr);
                    if (!DrawUiIcon(dl, state.assets, UiIcon::Sequence, ImVec2(ip.x + 28.0f, rowMidY), 16.0f)) {
                        icons::DrawSequenceBadgeIcon(dl, ImVec2(ip.x + 20.0f, rowMidY - 5.0f), 8.0f, IM_COL32(68, 168, 72, 255), IM_COL32(128, 210, 128, 255));
                    }
                    dl->AddText(ImVec2(ip.x + 42.0f, rowMidY - fontSz * 0.5f), nameCol, seq.name.c_str());

                    ImGui::TableSetColumnIndex(1);
                    {
                        char buf[32]; std::snprintf(buf, sizeof(buf), "%.2f fps", seq.fps.ToDouble());
                        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(metaCol));
                        ImGui::TextUnformatted(buf);
                        ImGui::PopStyleColor();
                    }
                    ImGui::TableSetColumnIndex(2);
                    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(metaCol));
                    ImGui::TextUnformatted("00:00:00:00");
                    ImGui::PopStyleColor();
                    ImGui::TableSetColumnIndex(3);
                    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(metaCol));
                    ImGui::TextUnformatted(FormatTimecode(seq.Duration(), seq.fps).c_str());
                    ImGui::PopStyleColor();
                    ImGui::TableSetColumnIndex(4);
                    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(metaCol));
                    ImGui::TextUnformatted(FormatTimecode(seq.Duration(), seq.fps).c_str());
                    ImGui::PopStyleColor();
                    ImGui::TableSetColumnIndex(5);
                    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(inPtBlue));
                    ImGui::TextUnformatted("00:00:00:00");
                    ImGui::PopStyleColor();
                    ImGui::TableSetColumnIndex(6);
                    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(inPtBlue));
                    ImGui::TextUnformatted(FormatTimecode(seq.Duration(), seq.fps).c_str());
                    ImGui::PopStyleColor();
                    ImGui::PopID();
                }

                for (const auto& e : entries) {
                    ImGui::TableNextRow(0, rowMinH);
                    ImGui::PushID(static_cast<int>(e.id));
                    ImGui::TableSetColumnIndex(0);

                    const ImVec2 ip = ImGui::GetCursorScreenPos();
                    const float rowMidY = ip.y + rowMinH * 0.5f - 2.0f;
                    if (e.isBin) {
                        const bool sel = (state.selectedBinId == e.id);
                        const bool clicked = ImGui::Selectable(("##binRow" + e.name).c_str(), sel,
                                                               ImGuiSelectableFlags_SpanAllColumns, ImVec2(0.0f, rowMinH - 4.0f));
                        anyItemHovered |= ImGui::IsItemHovered();
                        if (clicked) state.selectedBinId = sel ? 0 : e.id;
                        DrawLabelSwatch(dl, ImVec2(ip.x + 2.0f, rowMidY - 5.5f), false, true, nullptr);
                        if (!DrawUiIcon(dl, state.assets, UiIcon::Folder, ImVec2(ip.x + 28.0f, rowMidY), 16.0f)) {
                            icons::DrawBinFolder(dl, ImVec2(ip.x + 28.0f, rowMidY), 5.8f, IM_COL32(236, 188, 66, 255));
                        }
                        dl->AddText(ImVec2(ip.x + 42.0f, rowMidY - fontSz * 0.5f), nameCol, e.name.c_str());
                    } else {
                        const MediaAsset* asset = state.project.FindAsset(e.id);
                        if (!asset) { ImGui::PopID(); continue; }
                        const bool sel = (state.selectedAssetId == asset->id);
                        const bool clicked = ImGui::Selectable(("##assetRow" + asset->name).c_str(), sel,
                                                               ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick,
                                                               ImVec2(0.0f, rowMinH - 4.0f));
                        anyItemHovered |= ImGui::IsItemHovered();
                        if (clicked) {
                            state.selectedAssetId = asset->id;
                            state.sourceAssetId = asset->id;
                            state.sourcePlayhead = 0;
                            state.sourceIn = -1;
                            state.sourceOut = -1;
                        }
                        if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
                            EntityId payload = asset->id;
                            ImGui::SetDragDropPayload("KINETIK_ASSET", &payload, sizeof(payload));
                            ImGui::TextUnformatted(asset->name.c_str());
                            ImGui::EndDragDropSource();
                        }
                        if (clicked && ImGui::IsMouseDoubleClicked(0)) {
                            TryAppendAssetWithMismatchCheck(state, asset->id, state.project.sequence.Duration());
                        }
                        DrawLabelSwatch(dl, ImVec2(ip.x + 2.0f, rowMidY - 5.5f), false, false, asset);
                        const UiIcon mIcon = PickAssetIcon(*asset);
                        if (!DrawUiIcon(dl, state.assets, mIcon, ImVec2(ip.x + 28.0f, rowMidY), 16.0f)) {
                            const ImU32 iconCol = asset->hasVideo ? kColVideoClipSel : kColAudioClipSel;
                            dl->AddRectFilled(ImVec2(ip.x + 21.0f, rowMidY - 4.0f), ImVec2(ip.x + 34.0f, rowMidY + 4.0f), iconCol, 1.0f);
                        }
                        dl->AddText(ImVec2(ip.x + 42.0f, rowMidY - fontSz * 0.5f), nameCol, asset->name.c_str());

                        ImGui::TableSetColumnIndex(1);
                        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(metaCol));
                        if (asset->hasVideo && !asset->isStill) ImGui::Text("%.2f fps", asset->fps.ToDouble());
                        else ImGui::Text("%d Hz", asset->sampleRate);
                        ImGui::PopStyleColor();
                        ImGui::TableSetColumnIndex(2);
                        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(metaCol));
                        ImGui::TextUnformatted("00:00:00:00");
                        ImGui::PopStyleColor();
                        ImGui::TableSetColumnIndex(3);
                        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(metaCol));
                        ImGui::TextUnformatted(FormatTimecode(asset->duration, seq.fps).c_str());
                        ImGui::PopStyleColor();
                        ImGui::TableSetColumnIndex(4);
                        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(metaCol));
                        ImGui::TextUnformatted(FormatTimecode(asset->duration, seq.fps).c_str());
                        ImGui::PopStyleColor();
                        ImGui::TableSetColumnIndex(5);
                        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(inPtBlue));
                        ImGui::TextUnformatted("00:00:00:00");
                        ImGui::PopStyleColor();
                        ImGui::TableSetColumnIndex(6);
                        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(inPtBlue));
                        ImGui::TextUnformatted(FormatTimecode(asset->duration, seq.fps).c_str());
                        ImGui::PopStyleColor();
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar();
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
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(6);

    // Draw clean 1px #0E0E0E border starting cleanly BELOW the seamless #1D1D1D header row.
    if (!isEmptyProject && tableHeaderBottomY > areaRect0.y) {
        pdl->AddRect(ImVec2(areaRect0.x, tableHeaderBottomY),
                     ImVec2(areaRect0.x + areaSize.x, areaRect0.y + areaSize.y),
                     IM_COL32(14, 14, 14, 255), 0.0f, 0, 1.0f);
    }

    // ---------- FOOTER ACTION BAR ----------
    ImDrawList* fdl = ImGui::GetWindowDrawList();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3.0f);
    auto footerIconBtn = [&](const char* id, const char* tip, bool active, bool disabled, bool nativeColor,
                             UiIcon pIcon, void (*fn)(ImDrawList*, ImVec2, float, ImU32), float iconSz = 15.0f) -> bool {
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const bool clk = ImGui::InvisibleButton(id, ImVec2(24.0f, 22.0f));
        const bool hov = ImGui::IsItemHovered();
        if (active) fdl->AddRectFilled(p0, ImVec2(p0.x + 24.0f, p0.y + 22.0f), IM_COL32(75, 75, 75, 255), 3.0f); // #4B4B4B
        else if (hov && !disabled) fdl->AddRectFilled(p0, ImVec2(p0.x + 24.0f, p0.y + 22.0f), IM_COL32(51, 51, 51, 255), 3.0f);
        const ImU32 tint = nativeColor
                               ? IM_COL32_WHITE
                               : (disabled ? IM_COL32(110, 110, 110, 255)
                                           : (active ? IM_COL32(237, 237, 237, 255)
                                                     : (hov ? IM_COL32(240, 240, 240, 255) : IM_COL32(200, 200, 200, 255))));
        if (!DrawUiIcon(fdl, state.assets, pIcon, ImVec2(p0.x + 12.0f, p0.y + 11.0f), iconSz, tint)) {
            fn(fdl, ImVec2(p0.x + 12.0f, p0.y + 11.0f), 6.0f, tint);
        }
        if (hov && tip) ImGui::SetTooltip("%s", tip);
        return clk && !disabled;
    };

    // Left cluster: Writable Pencil | List | Icon | Freeform | Zoom Slider | Sort Icons
    if (footerIconBtn("##writable", "Project is Writable", false, false, true, UiIcon::ProjectWritable, icons::DrawPenTool)) {
        state.SetToast("Project is writable");
    }
    ImGui::SameLine(0.0f, 3.0f);
    if (footerIconBtn("##listv", "List View", !state.projectIconView && !state.projectFreeformView, false, false, UiIcon::ListView, icons::DrawListView)) {
        state.projectIconView = false;
        state.projectFreeformView = false;
    }
    ImGui::SameLine(0.0f, 3.0f);
    if (footerIconBtn("##iconv", "Icon View", state.projectIconView && !state.projectFreeformView, false, false, UiIcon::IconView, icons::DrawGridView)) {
        state.projectIconView = true;
        state.projectFreeformView = false;
    }
    ImGui::SameLine(0.0f, 3.0f);
    if (footerIconBtn("##freev", "Freeform View", state.projectFreeformView, false, false, UiIcon::FreeformView, icons::DrawGridView, 20.0f)) {
        state.projectIconView = true;
        state.projectFreeformView = true;
    }
    ImGui::SameLine(0.0f, 8.0f);
    {
        const ImVec2 zp = ImGui::GetCursorScreenPos();
        const float zy = zp.y + 11.0f;
        const float trackW = 72.0f;
        const float x0 = zp.x + 4.0f;
        const float x1 = x0 + trackW;
        ImGui::InvisibleButton("##projZoom", ImVec2(trackW + 8.0f, 22.0f));
        if (ImGui::IsItemActive()) {
            state.projectThumbScale = std::clamp((ImGui::GetIO().MousePos.x - x0) / trackW, 0.0f, 1.0f);
        }
        const float knobX = x0 + std::clamp(state.projectThumbScale, 0.0f, 1.0f) * trackW;
        fdl->AddLine(ImVec2(x0, zy), ImVec2(x1, zy), IM_COL32(90, 90, 90, 255), 1.5f);
        fdl->AddCircleFilled(ImVec2(knobX, zy), 4.0f, IM_COL32(29, 29, 29, 255), 12);
        fdl->AddCircle(ImVec2(knobX, zy), 4.0f, IM_COL32(220, 220, 220, 255), 12, 1.5f);
    }
    ImGui::SameLine(0.0f, 6.0f);
    if (footerIconBtn("##sortord", "Sort Icons", false, false, false, UiIcon::SortOrder, icons::DrawListView)) {
        state.sortAscending = !state.sortAscending;
        state.SetToast(state.sortAscending ? "Sorted ascending" : "Sorted descending");
    }

    // Right cluster: Automate to Sequence | New Bin | New Item | Clear/Delete
    const float rightClusterW = 4.0f * 24.0f + 3.0f * 4.0f;
    const float rightBtnsX = std::max(ImGui::GetCursorPosX() + 10.0f, availW - rightClusterW + 4.0f);
    ImGui::SameLine(rightBtnsX);
    const bool hasAssetSel = (state.selectedAssetId != 0 && selAsset != nullptr);
    if (footerIconBtn("##autoSeq", "Automate to Sequence", false, !hasAssetSel, false, UiIcon::AutomateToSeq, icons::DrawInsertIcon)) {
        TryAppendAssetWithMismatchCheck(state, state.selectedAssetId, state.project.sequence.Duration());
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (footerIconBtn("##newbin", "New Bin", false, false, false, UiIcon::NewBin, icons::DrawBinFolder)) {
        state.history.PushSnapshot(state.project);
        Bin b;
        b.id = state.project.AllocId();
        b.name = "Bin " + std::to_string(state.project.bins.size() + 1);
        state.project.bins.push_back(std::move(b));
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (footerIconBtn("##newseq", "New Item / Sequence Settings", false, false, false, UiIcon::NewItem, icons::DrawNewSequenceIcon)) {
        state.showSequenceSettingsModal = true;
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (footerIconBtn("##del", "Clear", false, !hasAssetSel, false, UiIcon::Trash, icons::DrawTrash)) {
        state.history.PushSnapshot(state.project);
        auto& as = state.project.assets;
        as.erase(std::remove_if(as.begin(), as.end(), [&](const MediaAsset& a) { return a.id == state.selectedAssetId; }), as.end());
        state.selectedAssetId = 0;
    }

    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        icons::DrawFocusBorder(fdl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y));
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace kinetik::ui

#include "ui/export_dialog.h"
#include "ui/icons.h"
#include "media/exporter.h"

#include <windows.h>
#include <commdlg.h>

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace kinetik::ui {

namespace {

std::string WideToUtf8Exp(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out.data(), n, nullptr, nullptr);
    return out;
}

std::string BrowseExportMp4Path() {
    wchar_t buf[MAX_PATH] = L"output.mp4";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFilter = L"MP4 Video (*.mp4)\0*.mp4\0All Files\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"mp4";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) return {};
    return WideToUtf8Exp(buf);
}

} // namespace

void DrawExportDialog(AppState& state, GpuCompositor& compositor) {
    (void)compositor;
    if (!state.showExportDialog) return;

    ImGui::OpenPopup("Export Media");
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(520.0f, 355.0f), ImGuiCond_Appearing);

    if (ImGui::BeginPopupModal("Export Media", &state.showExportDialog, ImGuiWindowFlags_NoResize)) {
        static char outPathBuf[512] = "output.mp4";
        static int codecChoice = 0;   // 0 = H.264, 1 = H.265/HEVC
        static int presetChoice = 1;  // 0 = Quality, 1 = Balanced, 2 = Fast
        static int resChoice = 0;
        static int rangeChoice = 0;   // 0 = Entire Sequence, 1 = In to Out
        static int bitrateMbps = 16;
        static bool preferNvenc = true;

        const bool running = state.exportProgress.running.load();
        if (!running) {
            ImGui::SetNextItemWidth(310.0f);
            ImGui::InputText("##OutPath", outPathBuf, sizeof(outPathBuf));
            ImGui::SameLine();
            if (ImGui::Button("Browse...", ImVec2(82.0f, 0.0f))) {
                const std::string picked = BrowseExportMp4Path();
                if (!picked.empty()) {
                    std::snprintf(outPathBuf, sizeof(outPathBuf), "%s", picked.c_str());
                }
            }
            const char* codecItems[] = { "H.264 (MP4)", "H.265 / HEVC (MP4)" };
            ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Video Codec"); ImGui::SameLine(130.0f);
            icons::DrawStudioCombo("##expCodec", &codecChoice, codecItems, 2, 260.0f);
            const char* presetItems[] = { "Quality (Slower)", "Balanced (Recommended)", "Fast (Max Speed)" };
            ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Speed Preset"); ImGui::SameLine(130.0f);
            icons::DrawStudioCombo("##expPreset", &presetChoice, presetItems, 3, 260.0f);
            const char* resItems[] = { "Match Sequence", "1920 x 1080", "1280 x 720", "3840 x 2160" };
            ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Resolution"); ImGui::SameLine(130.0f);
            icons::DrawStudioCombo("##expRes", &resChoice, resItems, 4, 260.0f);
            const char* rangeItems[] = { "Entire Sequence", "Sequence In to Out" };
            ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Source Range"); ImGui::SameLine(130.0f);
            icons::DrawStudioCombo("##expRange", &rangeChoice, rangeItems, 2, 260.0f);
            ImGui::SliderInt("Video Bitrate (Mbps)", &bitrateMbps, 2, 80);
            ImGui::Checkbox("Use NVIDIA NVENC Hardware Encoder (D3D11 Zero-Copy)", &preferNvenc);
            ImGui::Separator();

            if (ImGui::Button("Export MP4", ImVec2(128.0f, 0.0f))) {
                if (state.exportThread.joinable()) state.exportThread.join();

                ExportSettings s;
                s.outputPath = outPathBuf;
                s.videoCodec = (codecChoice == 1) ? ExportVideoCodec::HEVC : ExportVideoCodec::H264;
                s.presetSpeed = presetChoice;
                if (resChoice == 0) { s.width = state.project.sequence.width; s.height = state.project.sequence.height; }
                else if (resChoice == 1) { s.width = 1920; s.height = 1080; }
                else if (resChoice == 2) { s.width = 1280; s.height = 720; }
                else { s.width = 3840; s.height = 2160; }
                s.fps = state.project.sequence.fps;
                s.videoBitrate = static_cast<int64_t>(bitrateMbps) * 1000000LL;
                s.preferNvenc = preferNvenc;
                if (rangeChoice == 1 && state.project.sequence.inPoint >= 0 &&
                    state.project.sequence.outPoint > state.project.sequence.inPoint) {
                    s.useInOutRange = true;
                    s.rangeStart = state.project.sequence.inPoint;
                    s.rangeEnd = state.project.sequence.outPoint;
                }

                Project projCopy = state.project;
                AudioMixSnapshot audioSnap;
                audioSnap.audioTracks = projCopy.sequence.audioTracks;
                audioSnap.sampleRate = 48000;
                {
                    std::lock_guard<std::mutex> lk(state.pcmMutex);
                    audioSnap.pcmByAsset = state.pcmByAsset;
                }
                const TickTime dur = std::max<TickTime>(kTicksPerSecond, projCopy.sequence.Duration());

                state.exportProgress.cancelRequested.store(false);
                state.exportProgress.done.store(false);
                state.exportThread = std::thread([&state, s, projCopy, audioSnap, dur]() mutable {
                    GpuCompositor exportComp;
                    if (!exportComp.Initialize(nullptr, static_cast<uint32_t>(s.width), static_cast<uint32_t>(s.height))) {
                        state.exportProgress.SetError("Failed to initialize headless export GPU compositor.");
                        state.exportProgress.succeeded.store(false);
                        state.exportProgress.running.store(false);
                        state.exportProgress.done.store(true);
                        return;
                    }
                    VideoDecoderPool expPool(32);
                    expPool.AttachD3D11Device(exportComp.Device(), exportComp.Context());
                    RenderFrameD3D11Callback gpuCb = [&](TickTime t, int32_t w, int32_t h) -> ID3D11Texture2D* {
                        projCopy.sequence.width = w;
                        projCopy.sequence.height = h;
                        exportComp.CompositeSequenceFrame(projCopy, t, 1, expPool, /*syncDecode=*/true, /*prefetchDir=*/0);
                        return exportComp.SequenceTexture();
                    };
                    RenderFrameBgraCallback cpuCb = [&](TickTime t, int32_t w, int32_t h, std::vector<uint8_t>& outBgra) {
                        projCopy.sequence.width = w;
                        projCopy.sequence.height = h;
                        exportComp.CompositeSequenceFrame(projCopy, t, 1, expPool, /*syncDecode=*/true, /*prefetchDir=*/0);
                        return exportComp.ReadbackCurrentTarget(outBgra);
                    };
                    RunMp4ExportGpuSync(s, dur, audioSnap, exportComp.Device(), exportComp.Context(),
                                        gpuCb, cpuCb, &state.exportProgress);
                });
            }
            ImGui::SameLine();
            if (ImGui::Button("Close", ImVec2(90.0f, 0.0f))) {
                state.showExportDialog = false;
                ImGui::CloseCurrentPopup();
            }
        } else {
            const float p = state.exportProgress.progress.load();
            const std::string enc = state.exportProgress.GetUsedEncoder();
            const bool zc = state.exportProgress.usedZeroCopyGpu.load();
            const float curFps = state.exportProgress.currentFps.load();
            const int64_t encF = state.exportProgress.encodedFrames.load();
            const int64_t totF = state.exportProgress.totalFrames.load();
            const double eta = state.exportProgress.etaSeconds.load();
            const int etaSec = eta >= 0.0 ? static_cast<int>(std::llround(eta)) : 0;

            ImGui::Text("Encoding (%s%s)...", enc.c_str(), zc ? " [D3D11 Zero-Copy]" : "");
            ImGui::ProgressBar(p, ImVec2(-1.0f, 22.0f));
            if (eta >= 0.0) {
                ImGui::TextDisabled("%.1f fps  |  %lld / %lld frames  |  ETA %02d:%02d",
                                    curFps, static_cast<long long>(encF), static_cast<long long>(totF),
                                    etaSec / 60, etaSec % 60);
            } else {
                ImGui::TextDisabled("%.1f fps  |  %lld / %lld frames",
                                    curFps, static_cast<long long>(encF), static_cast<long long>(totF));
            }
            if (ImGui::Button("Cancel")) {
                state.exportProgress.cancelRequested.store(true);
            }
        }

        if (state.exportProgress.done.load()) {
            ImGui::Separator();
            if (state.exportProgress.succeeded.load()) {
                const std::string enc = state.exportProgress.GetUsedEncoder();
                const bool zc = state.exportProgress.usedZeroCopyGpu.load();
                const float finalFps = state.exportProgress.currentFps.load();
                ImGui::TextColored(ImVec4(0.35f, 0.88f, 0.52f, 1.0f),
                                   "Export complete (%s%s, %.1f fps)!",
                                   enc.c_str(), zc ? " Zero-Copy" : "", finalFps);
            } else {
                const std::string err = state.exportProgress.GetError();
                ImGui::TextColored(ImVec4(0.96f, 0.40f, 0.40f, 1.0f),
                                   "Export failed: %s", err.c_str());
            }
        }
        ImGui::EndPopup();
    }
}

} // namespace kinetik::ui

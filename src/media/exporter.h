#pragma once

#include "core/model.h"
#include "media/audio_engine.h"

#include <d3d11.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace kinetik {

enum class ExportVideoCodec : uint8_t {
    H264 = 0,
    HEVC = 1,
};

struct ExportSettings {
    std::string outputPath;
    int32_t width = 1920;
    int32_t height = 1080;
    Rational fps{ 30, 1 };
    int64_t videoBitrate = 12000000;
    int64_t audioBitrate = 192000;
    ExportVideoCodec videoCodec = ExportVideoCodec::H264;
    int32_t presetSpeed = 1; // 0 = Quality, 1 = Balanced, 2 = Fast
    bool preferNvenc = true;
    bool useInOutRange = false;
    TickTime rangeStart = 0;
    TickTime rangeEnd = 0;
};

struct ExportProgress {
    std::atomic<bool> running{ false };
    std::atomic<bool> done{ false };
    std::atomic<bool> succeeded{ false };
    std::atomic<bool> cancelRequested{ false };
    std::atomic<float> progress{ 0.0f };
    std::atomic<float> currentFps{ 0.0f };
    std::atomic<double> etaSeconds{ -1.0 };
    std::atomic<int64_t> encodedFrames{ 0 };
    std::atomic<int64_t> totalFrames{ 0 };
    std::atomic<bool> usedZeroCopyGpu{ false };

    void SetUsedEncoder(const std::string& v) {
        std::lock_guard<std::mutex> lk(textMutex_);
        usedEncoder_ = v;
    }
    std::string GetUsedEncoder() const {
        std::lock_guard<std::mutex> lk(textMutex_);
        return usedEncoder_;
    }
    void SetError(const std::string& v) {
        std::lock_guard<std::mutex> lk(textMutex_);
        error_ = v;
    }
    std::string GetError() const {
        std::lock_guard<std::mutex> lk(textMutex_);
        return error_;
    }

private:
    mutable std::mutex textMutex_;
    std::string usedEncoder_;
    std::string error_;
};

// Callback renders sequence frame at tick into tightly packed BGRA (width * height * 4 bytes).
using RenderFrameBgraCallback = std::function<bool(TickTime tick, int32_t width, int32_t height, std::vector<uint8_t>& outBgra)>;

// Zero-copy GPU callback: composites frame directly onto a VRAM D3D11 BGRA texture.
using RenderFrameD3D11Callback = std::function<ID3D11Texture2D*(TickTime tick, int32_t width, int32_t height)>;

bool RunMp4ExportGpuSync(
    const ExportSettings& settings,
    TickTime durationTicks,
    const AudioMixSnapshot& audioSnap,
    ID3D11Device* d3dDevice,
    ID3D11DeviceContext* d3dCtx,
    const RenderFrameD3D11Callback& renderGpuFrame,
    const RenderFrameBgraCallback& renderCpuFallback,
    ExportProgress* progress = nullptr);

bool RunMp4ExportSync(
    const ExportSettings& settings,
    TickTime durationTicks,
    const AudioMixSnapshot& audioSnap,
    const RenderFrameBgraCallback& renderFrame,
    ExportProgress* progress = nullptr);

} // namespace kinetik

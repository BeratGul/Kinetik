#pragma once

#include "core/model.h"
#include "media/media_decoder.h"

#include <d3d11.h>
#include <dxgi1_5.h>
#include <wrl/client.h>

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace kinetik {

// Simple lossless 32-bit BGRA BMP writer for Program Monitor Export Frame snapshots.
bool SaveBgraToBmp(const std::string& path, const std::vector<uint8_t>& bgra, int32_t width, int32_t height);

class GpuCompositor {
public:
    GpuCompositor();
    ~GpuCompositor();

    GpuCompositor(const GpuCompositor&) = delete;
    GpuCompositor& operator=(const GpuCompositor&) = delete;

    // Initializes D3D11 device/context (and swapchain if hwnd != nullptr).
    bool Initialize(HWND hwnd, uint32_t width, uint32_t height);
    void ResizeSwapChain(uint32_t width, uint32_t height);
    void Present(bool vsync);

    // Composites all visible video tracks at tick onto the sequence render target.
    // Supports affine Transform, Crop, Basic Color Grading, 2-pass Gaussian Blur, Blend Modes,
    // and up to 16-sample Shutter Angle motion blur (collapses to 1 pass when static).
    ID3D11ShaderResourceView* CompositeSequenceFrame(
        const Project& project,
        TickTime seqTick,
        int32_t downsampleDiv,
        VideoDecoderPool& pool,
        bool syncDecode,
        int prefetchDir = 1,
        bool* outFrameMissed = nullptr);

    // Renders a single asset frame for the Source Monitor (independent texture from Program Monitor).
    ID3D11ShaderResourceView* CompositeSingleAssetFrame(
        const MediaAsset& asset,
        TickTime mediaTick,
        VideoDecoderPool& pool,
        int32_t maxDim = 960);

    void InvalidateSourceCache() noexcept {
        lastSourceAssetId_ = 0;
        lastSourceBucket_ = -1;
        lastSourceMaxDim_ = 0;
    }

    // Renders a single asset frame into one of two independent Trim Monitor slots (0=outgoing, 1=incoming).
    ID3D11ShaderResourceView* CompositeTrimSlotFrame(
        const MediaAsset& asset,
        TickTime mediaTick,
        VideoDecoderPool& pool,
        int slot,
        int32_t maxDim = 720);

    // Uploads a decoded BGRA frame as an immutable D3D11 SRV (for Project Panel thumbnails).
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> CreateTextureFromFrame(const DecodedFrame& frame);

    // Rasterizes a TextParams clip to a straight-alpha 32-bit BGRA frame using GDI+.
    std::shared_ptr<DecodedFrame> RasterizeTextClip(const TextParams& tp, int32_t width, int32_t height);

    // Headless unit test helpers.
    bool CompositeSingleFrameForTest(
        const DecodedFrame& src,
        const TransformParams& tr,
        int32_t outW,
        int32_t outH,
        std::vector<uint8_t>& outBgra);

    bool CompositeClipPairForTest(
        const DecodedFrame& baseSrc,
        const DecodedFrame& topSrc,
        const Clip& topClip,
        int32_t outW,
        int32_t outH,
        std::vector<uint8_t>& outBgra);

    bool ReadbackCurrentTarget(std::vector<uint8_t>& outBgra, int32_t* outW = nullptr, int32_t* outH = nullptr);

    ID3D11Device* Device() const noexcept { return device_.Get(); }
    ID3D11DeviceContext* Context() const noexcept { return ctx_.Get(); }
    ID3D11RenderTargetView* BackBufferRtv() const noexcept { return backBufferRtv_.Get(); }
    ID3D11Texture2D* SequenceTexture() const noexcept { return seqTex_.Get(); }

private:
    bool CreateShadersAndStates();
    bool EnsureSequenceTarget(int32_t w, int32_t h);
    bool EnsureScratchTargets(int32_t w, int32_t h);
    bool EnsureSourceTarget(int32_t w, int32_t h);
    bool EnsureTrimTarget(int slot, int32_t w, int32_t h);
    bool EnsureUploadTexture(int32_t w, int32_t h);
    void RenderFrameToTarget(const DecodedFrame& frame, ID3D11Texture2D* tex, ID3D11RenderTargetView* rtv, int32_t w, int32_t h);
    void DrawLayerWithEffects(
        const DecodedFrame& src,
        const Clip& clip,
        TickTime localClipTick,
        TickTime frameDurTicks,
        int32_t dstW,
        int32_t dstH);
    ID3D11BlendState* SelectBlendState(BlendMode mode) const noexcept;

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> ctx_;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> backBufferRtv_;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> seqTex_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> seqRtv_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> seqSrv_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> stagingTex_;
    int32_t seqW_ = 0, seqH_ = 0;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> mbTex_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> mbRtv_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mbSrv_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> blurTempTex_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> blurTempRtv_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> blurTempSrv_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> blendCopyTex_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> blendCopySrv_;
    int32_t scratchW_ = 0, scratchH_ = 0;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> sourceTex_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> sourceRtv_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> sourceSrv_;
    int32_t sourceW_ = 0, sourceH_ = 0;
    EntityId lastSourceAssetId_ = 0;
    int64_t lastSourceBucket_ = -1;
    int32_t lastSourceMaxDim_ = 0;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> trimTex_[2];
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> trimRtv_[2];
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> trimSrv_[2];
    int32_t trimW_[2] = { 0, 0 };
    int32_t trimH_[2] = { 0, 0 };

    Microsoft::WRL::ComPtr<ID3D11Texture2D> uploadTex_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> uploadSrv_;
    int32_t uploadW_ = 0, uploadH_ = 0;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> vs_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> ps_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> psNv12_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> psBlur_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> psOverlay_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> cb_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> blurCb_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler_;
    Microsoft::WRL::ComPtr<ID3D11BlendState> alphaBlend_;
    Microsoft::WRL::ComPtr<ID3D11BlendState> additiveBlend_;
    Microsoft::WRL::ComPtr<ID3D11BlendState> multiplyBlend_;
    Microsoft::WRL::ComPtr<ID3D11BlendState> screenBlend_;
    Microsoft::WRL::ComPtr<ID3D11BlendState> opaqueBlend_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> rast_;
    bool tearingSupported_ = false;

    struct CachedTextFrame {
        uint64_t hash = 0;
        std::shared_ptr<DecodedFrame> frame;
    };
    std::unordered_map<EntityId, CachedTextFrame> textCache_;
    ULONG_PTR gdiplusToken_ = 0;
};

} // namespace kinetik

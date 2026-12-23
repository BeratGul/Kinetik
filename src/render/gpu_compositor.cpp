#include "render/gpu_compositor.h"

#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

namespace kinetik {

bool SaveBgraToBmp(const std::string& path, const std::vector<uint8_t>& bgra, int32_t width, int32_t height) {
    if (width <= 0 || height <= 0 || bgra.size() < static_cast<size_t>(width) * height * 4) return false;
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    const uint32_t rowBytes = static_cast<uint32_t>(width) * 4u;
    const uint32_t imgSize = rowBytes * static_cast<uint32_t>(height);
    const uint32_t fileSize = 54u + imgSize;
    uint8_t hdr[54]{};
    hdr[0] = 'B'; hdr[1] = 'M';
    std::memcpy(hdr + 2, &fileSize, 4);
    const uint32_t offset = 54u;
    std::memcpy(hdr + 10, &offset, 4);
    const uint32_t dibSize = 40u;
    std::memcpy(hdr + 14, &dibSize, 4);
    const int32_t w = width;
    const int32_t h = -height; // top-down bitmap
    std::memcpy(hdr + 18, &w, 4);
    std::memcpy(hdr + 22, &h, 4);
    const uint16_t planes = 1;
    const uint16_t bpp = 32;
    std::memcpy(hdr + 26, &planes, 2);
    std::memcpy(hdr + 28, &bpp, 2);
    std::memcpy(hdr + 34, &imgSize, 4);
    ofs.write(reinterpret_cast<const char*>(hdr), 54);
    ofs.write(reinterpret_cast<const char*>(bgra.data()), static_cast<std::streamsize>(imgSize));
    return ofs.good();
}

namespace {

constexpr double kDegToRad = 3.14159265358979323846 / 180.0;

struct alignas(16) TransformCB {
    float row0[4];    // inv transform row 0: (m00, m10, m20, opacity)
    float row1[4];    // inv transform row 1: (m01, m11, m21, sampleWeight)
    float dstSize[4]; // (dstW, dstH, srcW, srcH)
    float crop[4];    // (left, top, right, bottom) normalized [0..1]
    float color0[4];  // (exposureEV, contrast, saturation, temperature)
    float color1[4];  // (tint, highlights, shadows, colorEnabled)
};

struct alignas(16) BlurCB {
    float dirStep[4]; // (dx, dy, opacity, 0)
};

const char* kQuadShaderHlsl = R"(
cbuffer TransformCB : register(b0) {
    float4 row0;
    float4 row1;
    float4 dstSize;
    float4 crop;
    float4 color0;
    float4 color1;
};

Texture2D srcTex : register(t0);
Texture2D dstCopyTex : register(t1);
Texture2D uvTex : register(t2);
SamplerState linearSamp : register(s0);

struct VSOut {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

VSOut VSMain(uint id : SV_VertexID) {
    VSOut o;
    float2 p = float2((id == 2) ? 3.0 : -1.0, (id == 1) ? 3.0 : -1.0);
    o.pos = float4(p, 0.0, 1.0);
    o.uv = float2((p.x + 1.0) * 0.5, (1.0 - p.y) * 0.5);
    return o;
}

float3 ApplyColorGrade(float3 rgb) {
    if (color1.w < 0.5) return rgb;
    // Exposure (EV)
    rgb *= exp2(color0.x);
    // Temperature (warm/cool) & Tint (green/magenta)
    float temp = color0.w * 0.005;
    float tint = color1.x * 0.005;
    rgb.r += temp + tint * 0.5;
    rgb.g -= tint * 0.5;
    rgb.b -= temp - tint * 0.5;
    // Contrast around 0.5 pivot
    float contrast = 1.0 + color0.y * 0.01;
    rgb = (rgb - 0.5) * contrast + 0.5;
    // Highlights & Shadows soft luminance adjustment
    float lum = dot(saturate(rgb), float3(0.2126, 0.7152, 0.0722));
    float hiMask = smoothstep(0.4, 1.0, lum);
    float shMask = 1.0 - smoothstep(0.0, 0.6, lum);
    rgb += (color1.y * 0.005) * hiMask;
    rgb += (color1.z * 0.005) * shMask;
    // Rec.709 Saturation
    float satLum = dot(rgb, float3(0.2126, 0.7152, 0.0722));
    rgb = lerp(float3(satLum, satLum, satLum), rgb, max(0.0, color0.z));
    return saturate(rgb);
}

float4 PSMain(VSOut i) : SV_TARGET {
    float2 px = i.uv * dstSize.xy;
    float sx = row0.x * px.x + row0.y * px.y + row0.z;
    float sy = row1.x * px.x + row1.y * px.y + row1.z;
    float2 suv = float2(sx / dstSize.z, sy / dstSize.w);
    if (suv.x < crop.x || suv.x > (1.0 - crop.z) ||
        suv.y < crop.y || suv.y > (1.0 - crop.w)) {
        return float4(0.0, 0.0, 0.0, 0.0);
    }
    float4 c = srcTex.Sample(linearSamp, suv);
    c.rgb = ApplyColorGrade(c.rgb);
    c.a *= row0.w * row1.w;
    return c;
}

float4 PSMainNV12(VSOut i) : SV_TARGET {
    float2 px = i.uv * dstSize.xy;
    float sx = row0.x * px.x + row0.y * px.y + row0.z;
    float sy = row1.x * px.x + row1.y * px.y + row1.z;
    float2 suv = float2(sx / dstSize.z, sy / dstSize.w);
    if (suv.x < crop.x || suv.x > (1.0 - crop.z) ||
        suv.y < crop.y || suv.y > (1.0 - crop.w)) {
        return float4(0.0, 0.0, 0.0, 0.0);
    }
    float y = srcTex.Sample(linearSamp, suv).r;
    float2 uv = uvTex.Sample(linearSamp, suv).rg;
    float yy = (y - 16.0 / 255.0) * 1.16438356;
    float cb = uv.x - 0.5;
    float cr = uv.y - 0.5;
    float3 rgb = saturate(float3(
        yy + 1.79274107 * cr,
        yy - 0.21324861 * cb - 0.53290933 * cr,
        yy + 2.11240179 * cb));
    rgb = ApplyColorGrade(rgb);
    return float4(rgb, row0.w * row1.w);
}

float3 OverlayChannel(float3 b, float3 s) {
    float3 lo = 2.0 * b * s;
    float3 hi = 1.0 - 2.0 * (1.0 - b) * (1.0 - s);
    return lerp(lo, hi, step(0.5, b));
}

float4 PSOverlay(VSOut i) : SV_TARGET {
    float4 dst = dstCopyTex.Sample(linearSamp, i.uv);
    float4 src = srcTex.Sample(linearSamp, i.uv);
    float a = saturate(src.a * row0.w);
    float3 blended = OverlayChannel(saturate(dst.rgb), saturate(src.rgb));
    return float4(lerp(dst.rgb, blended, a), max(dst.a, a));
}
)";

const char* kBlurShaderHlsl = R"(
cbuffer BlurCB : register(b0) {
    float4 dirStep; // (dx, dy, opacity, 0)
};
Texture2D srcTex : register(t0);
SamplerState linearSamp : register(s0);

struct VSOut {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float4 PSBlur(VSOut i) : SV_TARGET {
    const float weights[5] = { 0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216 };
    float2 stepUv = dirStep.xy;
    float4 sum = srcTex.Sample(linearSamp, i.uv) * weights[0];
    [unroll]
    for (int k = 1; k < 5; ++k) {
        float2 off = stepUv * (float)k;
        sum += srcTex.Sample(linearSamp, i.uv + off) * weights[k];
        sum += srcTex.Sample(linearSamp, i.uv - off) * weights[k];
    }
    sum.a *= dirStep.z;
    return sum;
}
)";

struct SampleTransform {
    double posX, posY, scaleX, scaleY, rotDeg, anchorX, anchorY, opacity;
};

SampleTransform EvalTransform(const TransformParams& tr, TickTime t) {
    return {
        tr.posX.Evaluate(t),
        tr.posY.Evaluate(t),
        std::max(0.001, tr.scaleX.Evaluate(t) * 0.01),
        std::max(0.001, (tr.uniformScale ? tr.scaleX.Evaluate(t) : tr.scaleY.Evaluate(t)) * 0.01),
        tr.rotation.Evaluate(t),
        tr.anchorX.Evaluate(t),
        tr.anchorY.Evaluate(t),
        std::clamp(tr.opacity.Evaluate(t) * 0.01, 0.0, 1.0),
    };
}

bool SameTransform(const SampleTransform& a, const SampleTransform& b) noexcept {
    return std::fabs(a.posX - b.posX) < 1e-5 &&
           std::fabs(a.posY - b.posY) < 1e-5 &&
           std::fabs(a.scaleX - b.scaleX) < 1e-5 &&
           std::fabs(a.scaleY - b.scaleY) < 1e-5 &&
           std::fabs(a.rotDeg - b.rotDeg) < 1e-4 &&
           std::fabs(a.anchorX - b.anchorX) < 1e-5 &&
           std::fabs(a.anchorY - b.anchorY) < 1e-5;
}

TransformCB BuildInverseCB(
    const SampleTransform& st,
    const Clip* clip,
    TickTime localT,
    int32_t srcW,
    int32_t srcH,
    int32_t dstW,
    int32_t dstH,
    float weight)
{
    const double fitScale = std::min(static_cast<double>(dstW) / std::max(1, srcW),
                                     static_cast<double>(dstH) / std::max(1, srcH));
    const double sx = st.scaleX * fitScale;
    const double sy = st.scaleY * fitScale;
    const double rad = st.rotDeg * kDegToRad;
    const double cs = std::cos(rad);
    const double sn = std::sin(rad);

    const double a = cs * sx;
    const double b = -sn * sy;
    const double c = sn * sx;
    const double d = cs * sy;
    const double ax = st.anchorX * static_cast<double>(srcW);
    const double ay = st.anchorY * static_cast<double>(srcH);
    const double px = st.posX * static_cast<double>(dstW);
    const double py = st.posY * static_cast<double>(dstH);
    const double tx = px - (a * ax + b * ay);
    const double ty = py - (c * ax + d * ay);

    const double det = a * d - b * c;
    TransformCB cb{};
    if (std::fabs(det) > 1e-12) {
        const double invDet = 1.0 / det;
        const double ia = d * invDet;
        const double ib = -b * invDet;
        const double ic = -c * invDet;
        const double id = a * invDet;
        cb.row0[0] = static_cast<float>(ia);
        cb.row0[1] = static_cast<float>(ib);
        cb.row0[2] = static_cast<float>(-(ia * tx + ib * ty));
        cb.row1[0] = static_cast<float>(ic);
        cb.row1[1] = static_cast<float>(id);
        cb.row1[2] = static_cast<float>(-(ic * tx + id * ty));
    }
    cb.row0[3] = static_cast<float>(st.opacity);
    cb.row1[3] = weight;
    cb.dstSize[0] = static_cast<float>(dstW);
    cb.dstSize[1] = static_cast<float>(dstH);
    cb.dstSize[2] = static_cast<float>(std::max(1, srcW));
    cb.dstSize[3] = static_cast<float>(std::max(1, srcH));

    if (clip && clip->crop.enabled) {
        cb.crop[0] = static_cast<float>(std::clamp(clip->crop.left.Evaluate(localT) * 0.01, 0.0, 0.99));
        cb.crop[1] = static_cast<float>(std::clamp(clip->crop.top.Evaluate(localT) * 0.01, 0.0, 0.99));
        cb.crop[2] = static_cast<float>(std::clamp(clip->crop.right.Evaluate(localT) * 0.01, 0.0, 0.99));
        cb.crop[3] = static_cast<float>(std::clamp(clip->crop.bottom.Evaluate(localT) * 0.01, 0.0, 0.99));
    }
    if (clip && clip->colorGrade.enabled) {
        cb.color0[0] = static_cast<float>(clip->colorGrade.exposure.Evaluate(localT));
        cb.color0[1] = static_cast<float>(clip->colorGrade.contrast.Evaluate(localT));
        cb.color0[2] = static_cast<float>(std::max(0.0, clip->colorGrade.saturation.Evaluate(localT) * 0.01));
        cb.color0[3] = static_cast<float>(clip->colorGrade.temperature.Evaluate(localT));
        cb.color1[0] = static_cast<float>(clip->colorGrade.tint.Evaluate(localT));
        cb.color1[1] = static_cast<float>(clip->colorGrade.highlights.Evaluate(localT));
        cb.color1[2] = static_cast<float>(clip->colorGrade.shadows.Evaluate(localT));
        cb.color1[3] = 1.0f;
    } else {
        cb.color0[2] = 1.0f;
        cb.color1[3] = 0.0f;
    }
    return cb;
}

TransformCB BuildIdentityCB(int32_t dstW, int32_t dstH, float opacity) {
    TransformCB id{};
    id.row0[0] = 1.0f; id.row0[3] = opacity;
    id.row1[1] = 1.0f; id.row1[3] = 1.0f;
    id.dstSize[0] = static_cast<float>(dstW);
    id.dstSize[1] = static_cast<float>(dstH);
    id.dstSize[2] = static_cast<float>(dstW);
    id.dstSize[3] = static_cast<float>(dstH);
    id.color0[2] = 1.0f;
    return id;
}

} // namespace

GpuCompositor::GpuCompositor() {
    Gdiplus::GdiplusStartupInput input;
    Gdiplus::GdiplusStartup(&gdiplusToken_, &input, nullptr);
}

GpuCompositor::~GpuCompositor() {
    textCache_.clear();
    if (gdiplusToken_ != 0) {
        Gdiplus::GdiplusShutdown(gdiplusToken_);
        gdiplusToken_ = 0;
    }
}

namespace {

uint64_t FnvMix(uint64_t h, const void* data, size_t n) {
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; ++i) {
        h ^= static_cast<uint64_t>(p[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

uint64_t HashTextParams(const TextParams& tp, int32_t w, int32_t h) {
    uint64_t hv = 14695981039346656037ULL;
    hv = FnvMix(hv, tp.text.data(), tp.text.size());
    hv = FnvMix(hv, tp.fontFamily.data(), tp.fontFamily.size());
    hv = FnvMix(hv, &tp.fontSize, sizeof(tp.fontSize));
    hv = FnvMix(hv, &tp.bold, sizeof(tp.bold));
    hv = FnvMix(hv, &tp.italic, sizeof(tp.italic));
    hv = FnvMix(hv, &tp.alignment, sizeof(tp.alignment));
    hv = FnvMix(hv, tp.color, sizeof(tp.color));
    hv = FnvMix(hv, &tp.strokeEnabled, sizeof(tp.strokeEnabled));
    hv = FnvMix(hv, &tp.strokeWidth, sizeof(tp.strokeWidth));
    hv = FnvMix(hv, tp.strokeColor, sizeof(tp.strokeColor));
    hv = FnvMix(hv, &tp.shadowEnabled, sizeof(tp.shadowEnabled));
    hv = FnvMix(hv, &tp.shadowOffsetX, sizeof(tp.shadowOffsetX));
    hv = FnvMix(hv, &tp.shadowOffsetY, sizeof(tp.shadowOffsetY));
    hv = FnvMix(hv, tp.shadowColor, sizeof(tp.shadowColor));
    hv = FnvMix(hv, &tp.bgEnabled, sizeof(tp.bgEnabled));
    hv = FnvMix(hv, &tp.bgPadding, sizeof(tp.bgPadding));
    hv = FnvMix(hv, tp.bgColor, sizeof(tp.bgColor));
    hv = FnvMix(hv, &tp.lineSpacing, sizeof(tp.lineSpacing));
    hv = FnvMix(hv, &w, sizeof(w));
    hv = FnvMix(hv, &h, sizeof(h));
    return hv;
}

std::wstring Utf8ToWideText(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

Gdiplus::Color ToGdipColor(const float rgba[4]) {
    auto ch = [](float v) -> BYTE { return static_cast<BYTE>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return Gdiplus::Color(ch(rgba[3]), ch(rgba[0]), ch(rgba[1]), ch(rgba[2]));
}

} // namespace

std::shared_ptr<DecodedFrame> GpuCompositor::RasterizeTextClip(const TextParams& tp, int32_t width, int32_t height) {
    auto frame = std::make_shared<DecodedFrame>();
    if (width <= 0 || height <= 0 || gdiplusToken_ == 0) return frame;

    frame->width = width;
    frame->height = height;
    frame->bgra.assign(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u, 0);

    Gdiplus::Bitmap bmp(width, height, width * 4, PixelFormat32bppARGB, frame->bgra.data());
    Gdiplus::Graphics g(&bmp);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    g.Clear(Gdiplus::Color(0, 0, 0, 0));

    const std::wstring wText = Utf8ToWideText(tp.text.empty() ? " " : tp.text);
    const std::wstring wFont = Utf8ToWideText(tp.fontFamily.empty() ? "Segoe UI" : tp.fontFamily);
    Gdiplus::FontFamily ff(wFont.c_str());
    const Gdiplus::FontFamily* useFf = ff.IsAvailable() ? &ff : Gdiplus::FontFamily::GenericSansSerif();
    int style = Gdiplus::FontStyleRegular;
    if (tp.bold) style |= Gdiplus::FontStyleBold;
    if (tp.italic) style |= Gdiplus::FontStyleItalic;

    const float scale = static_cast<float>(height) / 1080.0f;
    const float pxSize = std::max(8.0f, tp.fontSize * std::max(0.25f, scale));
    Gdiplus::StringFormat fmt;
    if (tp.alignment == 0) fmt.SetAlignment(Gdiplus::StringAlignmentNear);
    else if (tp.alignment == 2) fmt.SetAlignment(Gdiplus::StringAlignmentFar);
    else fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);

    const Gdiplus::RectF layoutRect(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
    Gdiplus::GraphicsPath path;
    path.AddString(wText.c_str(), -1, useFf, style, pxSize, layoutRect, &fmt);

    Gdiplus::RectF bounds;
    path.GetBounds(&bounds);
    if (bounds.Width > 0.5f && bounds.Height > 0.5f) {
        if (tp.bgEnabled) {
            const float pad = std::max(0.0f, tp.bgPadding * scale);
            const float bx = bounds.X - pad;
            const float by = bounds.Y - pad * 0.65f;
            const float bw = bounds.Width + pad * 2.0f;
            const float bh = bounds.Height + pad * 1.3f;
            const float rad = std::min({ 10.0f * scale, bw * 0.25f, bh * 0.25f });
            Gdiplus::GraphicsPath bgPath;
            const float d = rad * 2.0f;
            if (d > 1.0f) {
                bgPath.AddArc(bx, by, d, d, 180.0f, 90.0f);
                bgPath.AddArc(bx + bw - d, by, d, d, 270.0f, 90.0f);
                bgPath.AddArc(bx + bw - d, by + bh - d, d, d, 0.0f, 90.0f);
                bgPath.AddArc(bx, by + bh - d, d, d, 90.0f, 90.0f);
                bgPath.CloseFigure();
            } else {
                bgPath.AddRectangle(Gdiplus::RectF(bx, by, bw, bh));
            }
            Gdiplus::SolidBrush bgBrush(ToGdipColor(tp.bgColor));
            g.FillPath(&bgBrush, &bgPath);
        }

        if (tp.shadowEnabled) {
            Gdiplus::Matrix m;
            m.Translate(tp.shadowOffsetX * scale, tp.shadowOffsetY * scale);
            Gdiplus::GraphicsPath shadowPath;
            shadowPath.AddPath(&path, FALSE);
            shadowPath.Transform(&m);
            Gdiplus::SolidBrush shBrush(ToGdipColor(tp.shadowColor));
            g.FillPath(&shBrush, &shadowPath);
        }

        if (tp.strokeEnabled && tp.strokeWidth > 0.1f) {
            Gdiplus::Pen pen(ToGdipColor(tp.strokeColor), std::max(1.0f, tp.strokeWidth * scale * 2.0f));
            pen.SetLineJoin(Gdiplus::LineJoinRound);
            g.DrawPath(&pen, &path);
        }

        Gdiplus::SolidBrush fillBrush(ToGdipColor(tp.color));
        g.FillPath(&fillBrush, &path);
    }

    return frame;
}

bool GpuCompositor::Initialize(HWND hwnd, uint32_t width, uint32_t height) {
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    D3D_FEATURE_LEVEL outLevel = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr = D3D11CreateDevice(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
        levels, 2, D3D11_SDK_VERSION, &device_, &outLevel, &ctx_);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags,
            levels, 2, D3D11_SDK_VERSION, &device_, &outLevel, &ctx_);
        if (FAILED(hr)) return false;
    }

    Microsoft::WRL::ComPtr<ID3D11Multithread> mt;
    if (SUCCEEDED(device_.As(&mt))) {
        mt->SetMultithreadProtected(TRUE);
    }

    if (hwnd) {
        Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDev;
        Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
        Microsoft::WRL::ComPtr<IDXGIFactory2> factory;
        if (FAILED(device_.As(&dxgiDev)) ||
            FAILED(dxgiDev->GetAdapter(&adapter)) ||
            FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) {
            return false;
        }
        Microsoft::WRL::ComPtr<IDXGIFactory5> factory5;
        if (SUCCEEDED(factory.As(&factory5))) {
            BOOL allow = FALSE;
            if (SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof(allow)))) {
                tearingSupported_ = (allow == TRUE);
            }
        }
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = std::max<uint32_t>(1, width);
        sd.Height = std::max<uint32_t>(1, height);
        sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        sd.Flags = tearingSupported_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
        if (FAILED(factory->CreateSwapChainForHwnd(device_.Get(), hwnd, &sd, nullptr, nullptr, &swapChain_))) {
            return false;
        }
        Microsoft::WRL::ComPtr<ID3D11Texture2D> bb;
        if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(&bb)))) return false;
        if (FAILED(device_->CreateRenderTargetView(bb.Get(), nullptr, &backBufferRtv_))) return false;
    }

    return CreateShadersAndStates();
}

bool GpuCompositor::CreateShadersAndStates() {
    Microsoft::WRL::ComPtr<ID3DBlob> vsBlob, psBlob, psNv12Blob, psBlurBlob, psOverlayBlob, errBlob;
    if (FAILED(D3DCompile(kQuadShaderHlsl, std::strlen(kQuadShaderHlsl), "kinetik_quad", nullptr, nullptr,
                          "VSMain", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &vsBlob, &errBlob))) {
        return false;
    }
    if (FAILED(D3DCompile(kQuadShaderHlsl, std::strlen(kQuadShaderHlsl), "kinetik_quad", nullptr, nullptr,
                          "PSMain", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &psBlob, &errBlob))) {
        return false;
    }
    if (FAILED(D3DCompile(kQuadShaderHlsl, std::strlen(kQuadShaderHlsl), "kinetik_quad", nullptr, nullptr,
                          "PSMainNV12", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &psNv12Blob, &errBlob))) {
        return false;
    }
    if (FAILED(D3DCompile(kQuadShaderHlsl, std::strlen(kQuadShaderHlsl), "kinetik_quad", nullptr, nullptr,
                          "PSOverlay", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &psOverlayBlob, &errBlob))) {
        return false;
    }
    if (FAILED(D3DCompile(kBlurShaderHlsl, std::strlen(kBlurShaderHlsl), "kinetik_blur", nullptr, nullptr,
                          "PSBlur", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &psBlurBlob, &errBlob))) {
        return false;
    }
    if (FAILED(device_->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs_)) ||
        FAILED(device_->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps_)) ||
        FAILED(device_->CreatePixelShader(psNv12Blob->GetBufferPointer(), psNv12Blob->GetBufferSize(), nullptr, &psNv12_)) ||
        FAILED(device_->CreatePixelShader(psOverlayBlob->GetBufferPointer(), psOverlayBlob->GetBufferSize(), nullptr, &psOverlay_)) ||
        FAILED(device_->CreatePixelShader(psBlurBlob->GetBufferPointer(), psBlurBlob->GetBufferSize(), nullptr, &psBlur_))) {
        return false;
    }

    D3D11_BUFFER_DESC cbd{};
    cbd.ByteWidth = sizeof(TransformCB);
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device_->CreateBuffer(&cbd, nullptr, &cb_))) return false;

    cbd.ByteWidth = sizeof(BlurCB);
    if (FAILED(device_->CreateBuffer(&cbd, nullptr, &blurCb_))) return false;

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    if (FAILED(device_->CreateSamplerState(&sd, &sampler_))) return false;

    auto makeBlend = [&](BOOL enable, D3D11_BLEND src, D3D11_BLEND dst, D3D11_BLEND srcA, D3D11_BLEND dstA,
                         ID3D11BlendState** out) -> bool {
        D3D11_BLEND_DESC bd{};
        bd.RenderTarget[0].BlendEnable = enable;
        bd.RenderTarget[0].SrcBlend = src;
        bd.RenderTarget[0].DestBlend = dst;
        bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha = srcA;
        bd.RenderTarget[0].DestBlendAlpha = dstA;
        bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        return SUCCEEDED(device_->CreateBlendState(&bd, out));
    };

    if (!makeBlend(TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, &alphaBlend_) ||
        !makeBlend(TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, &additiveBlend_) ||
        !makeBlend(TRUE, D3D11_BLEND_DEST_COLOR, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, &multiplyBlend_) ||
        !makeBlend(TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_COLOR, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, &screenBlend_) ||
        !makeBlend(FALSE, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, &opaqueBlend_)) {
        return false;
    }

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    if (FAILED(device_->CreateRasterizerState(&rd, &rast_))) return false;
    return true;
}

ID3D11BlendState* GpuCompositor::SelectBlendState(BlendMode mode) const noexcept {
    switch (mode) {
    case BlendMode::Add: return additiveBlend_.Get();
    case BlendMode::Multiply: return multiplyBlend_.Get();
    case BlendMode::Screen: return screenBlend_.Get();
    default: return alphaBlend_.Get();
    }
}

void GpuCompositor::ResizeSwapChain(uint32_t width, uint32_t height) {
    if (!swapChain_ || width == 0 || height == 0) return;
    backBufferRtv_.Reset();
    UINT flags = tearingSupported_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    swapChain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, flags);
    Microsoft::WRL::ComPtr<ID3D11Texture2D> bb;
    if (SUCCEEDED(swapChain_->GetBuffer(0, IID_PPV_ARGS(&bb)))) {
        device_->CreateRenderTargetView(bb.Get(), nullptr, &backBufferRtv_);
    }
}

void GpuCompositor::Present(bool vsync) {
    if (!swapChain_) return;
    const UINT sync = vsync ? 1 : 0;
    const UINT flags = (!vsync && tearingSupported_) ? DXGI_PRESENT_ALLOW_TEARING : 0;
    swapChain_->Present(sync, flags);
}

bool GpuCompositor::EnsureSequenceTarget(int32_t w, int32_t h) {
    w = std::max(16, w);
    h = std::max(16, h);
    if (seqTex_ && seqW_ == w && seqH_ == h) return true;
    seqTex_.Reset(); seqRtv_.Reset(); seqSrv_.Reset(); stagingTex_.Reset();

    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device_->CreateTexture2D(&td, nullptr, &seqTex_)) ||
        FAILED(device_->CreateRenderTargetView(seqTex_.Get(), nullptr, &seqRtv_)) ||
        FAILED(device_->CreateShaderResourceView(seqTex_.Get(), nullptr, &seqSrv_))) {
        return false;
    }

    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    device_->CreateTexture2D(&td, nullptr, &stagingTex_);
    seqW_ = w;
    seqH_ = h;
    return true;
}

bool GpuCompositor::EnsureScratchTargets(int32_t w, int32_t h) {
    w = std::max(16, w);
    h = std::max(16, h);
    if (mbTex_ && blurTempTex_ && blendCopyTex_ && scratchW_ == w && scratchH_ == h) return true;
    mbTex_.Reset(); mbRtv_.Reset(); mbSrv_.Reset();
    blurTempTex_.Reset(); blurTempRtv_.Reset(); blurTempSrv_.Reset();
    blendCopyTex_.Reset(); blendCopySrv_.Reset();

    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device_->CreateTexture2D(&td, nullptr, &mbTex_)) ||
        FAILED(device_->CreateRenderTargetView(mbTex_.Get(), nullptr, &mbRtv_)) ||
        FAILED(device_->CreateShaderResourceView(mbTex_.Get(), nullptr, &mbSrv_)) ||
        FAILED(device_->CreateTexture2D(&td, nullptr, &blurTempTex_)) ||
        FAILED(device_->CreateRenderTargetView(blurTempTex_.Get(), nullptr, &blurTempRtv_)) ||
        FAILED(device_->CreateShaderResourceView(blurTempTex_.Get(), nullptr, &blurTempSrv_))) {
        return false;
    }
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device_->CreateTexture2D(&td, nullptr, &blendCopyTex_)) ||
        FAILED(device_->CreateShaderResourceView(blendCopyTex_.Get(), nullptr, &blendCopySrv_))) {
        return false;
    }
    scratchW_ = w;
    scratchH_ = h;
    return true;
}

bool GpuCompositor::EnsureSourceTarget(int32_t w, int32_t h) {
    if (sourceTex_ && sourceW_ == w && sourceH_ == h) return true;
    sourceTex_.Reset(); sourceRtv_.Reset(); sourceSrv_.Reset();
    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device_->CreateTexture2D(&td, nullptr, &sourceTex_)) ||
        FAILED(device_->CreateRenderTargetView(sourceTex_.Get(), nullptr, &sourceRtv_)) ||
        FAILED(device_->CreateShaderResourceView(sourceTex_.Get(), nullptr, &sourceSrv_))) {
        return false;
    }
    sourceW_ = w;
    sourceH_ = h;
    return true;
}

bool GpuCompositor::EnsureTrimTarget(int slot, int32_t w, int32_t h) {
    slot = std::clamp(slot, 0, 1);
    if (trimTex_[slot] && trimW_[slot] == w && trimH_[slot] == h) return true;
    trimTex_[slot].Reset(); trimRtv_[slot].Reset(); trimSrv_[slot].Reset();
    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device_->CreateTexture2D(&td, nullptr, &trimTex_[slot])) ||
        FAILED(device_->CreateRenderTargetView(trimTex_[slot].Get(), nullptr, &trimRtv_[slot])) ||
        FAILED(device_->CreateShaderResourceView(trimTex_[slot].Get(), nullptr, &trimSrv_[slot]))) {
        return false;
    }
    trimW_[slot] = w;
    trimH_[slot] = h;
    return true;
}

bool GpuCompositor::EnsureUploadTexture(int32_t w, int32_t h) {
    if (uploadTex_ && uploadW_ == w && uploadH_ == h) return true;
    uploadTex_.Reset(); uploadSrv_.Reset();
    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DYNAMIC;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device_->CreateTexture2D(&td, nullptr, &uploadTex_)) ||
        FAILED(device_->CreateShaderResourceView(uploadTex_.Get(), nullptr, &uploadSrv_))) {
        return false;
    }
    uploadW_ = w;
    uploadH_ = h;
    return true;
}

void GpuCompositor::DrawLayerWithEffects(
    const DecodedFrame& src,
    const Clip& clip,
    TickTime localClipTick,
    TickTime frameDurTicks,
    int32_t dstW,
    int32_t dstH)
{
    const bool zeroCopy = src.IsGpuZeroCopy();
    if (!zeroCopy) {
        if (src.width <= 0 || src.height <= 0 || src.bgra.size() < static_cast<size_t>(src.width) * src.height * 4) return;
        if (!EnsureUploadTexture(src.width, src.height)) return;

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(ctx_->Map(uploadTex_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            const size_t rowBytes = static_cast<size_t>(src.width) * 4u;
            for (int32_t y = 0; y < src.height; ++y) {
                std::memcpy(static_cast<uint8_t*>(mapped.pData) + y * mapped.RowPitch,
                            src.bgra.data() + y * rowBytes,
                            rowBytes);
            }
            ctx_->Unmap(uploadTex_.Get(), 0);
        }
    }

    const TransformParams& tr = clip.transform;
    const double shutterFrac = std::clamp(tr.shutterAngle / 360.0, 0.0, 1.0);
    const TickTime shutterSpan = static_cast<TickTime>(std::llround(static_cast<double>(frameDurTicks) * shutterFrac));
    const SampleTransform center = EvalTransform(tr, localClipTick);
    int sampleCount = 1;
    if (shutterSpan > 1000) {
        const SampleTransform lo = EvalTransform(tr, localClipTick - shutterSpan / 2);
        const SampleTransform hi = EvalTransform(tr, localClipTick + shutterSpan / 2);
        if (!SameTransform(lo, center) || !SameTransform(hi, center)) {
            sampleCount = 16;
        }
    }

    const float blurRadius = clip.blur.enabled ? static_cast<float>(std::clamp(clip.blur.radius.Evaluate(localClipTick), 0.0, 60.0)) : 0.0f;
    const bool needBlur = (blurRadius > 0.25f);
    const bool needOverlay = (clip.blendMode == BlendMode::Overlay);
    const bool useScratch = (sampleCount > 1) || needBlur || needOverlay;

    ID3D11ShaderResourceView* srvs[3] = {
        zeroCopy ? src.ySrv.Get() : uploadSrv_.Get(),
        nullptr,
        zeroCopy ? src.uvSrv.Get() : nullptr
    };
    ID3D11SamplerState* samps[1] = { sampler_.Get() };
    ID3D11Buffer* cbs[1] = { cb_.Get() };
    ctx_->VSSetShader(vs_.Get(), nullptr, 0);
    ctx_->PSSetShader(zeroCopy ? psNv12_.Get() : ps_.Get(), nullptr, 0);
    ctx_->PSSetShaderResources(0, 3, srvs);
    ctx_->PSSetSamplers(0, 1, samps);
    ctx_->PSSetConstantBuffers(0, 1, cbs);
    ctx_->IASetInputLayout(nullptr);
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const float blendFactor[4] = { 0, 0, 0, 0 };
    ctx_->RSSetState(rast_.Get());

    auto writeTransformCB = [&](const TransformCB& data) {
        D3D11_MAPPED_SUBRESOURCE cbMap{};
        if (SUCCEEDED(ctx_->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &cbMap))) {
            std::memcpy(cbMap.pData, &data, sizeof(data));
            ctx_->Unmap(cb_.Get(), 0);
        }
    };

    if (!useScratch) {
        ctx_->OMSetBlendState(SelectBlendState(clip.blendMode), blendFactor, 0xFFFFFFFF);
        writeTransformCB(BuildInverseCB(center, &clip, localClipTick, src.width, src.height, dstW, dstH, 1.0f));
        ctx_->Draw(3, 0);
        ID3D11ShaderResourceView* nullSrvs[3] = { nullptr, nullptr, nullptr };
        ctx_->PSSetShaderResources(0, 3, nullSrvs);
        return;
    }

    if (!EnsureScratchTargets(dstW, dstH)) return;

    // 1. Render transformed (+ color-graded + cropped + optional 16-sample shutter blur) into mbTex_
    ID3D11RenderTargetView* mbRtvArr[1] = { mbRtv_.Get() };
    ctx_->OMSetRenderTargets(1, mbRtvArr, nullptr);
    const float zeroCol[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    ctx_->ClearRenderTargetView(mbRtv_.Get(), zeroCol);
    ctx_->OMSetBlendState(additiveBlend_.Get(), blendFactor, 0xFFFFFFFF);

    if (sampleCount == 1) {
        SampleTransform xform = center;
        xform.opacity = 1.0;
        writeTransformCB(BuildInverseCB(xform, &clip, localClipTick, src.width, src.height, dstW, dstH, 1.0f));
        ctx_->Draw(3, 0);
    } else {
        const float weight = 1.0f / static_cast<float>(sampleCount);
        for (int s = 0; s < sampleCount; ++s) {
            const TickTime st = localClipTick - shutterSpan / 2 +
                                (shutterSpan * s) / std::max(1, sampleCount - 1);
            SampleTransform xform = EvalTransform(tr, st);
            xform.opacity = 1.0;
            writeTransformCB(BuildInverseCB(xform, &clip, localClipTick, src.width, src.height, dstW, dstH, weight));
            ctx_->Draw(3, 0);
        }
    }

    ID3D11ShaderResourceView* nullSrvs3[3] = { nullptr, nullptr, nullptr };
    ctx_->PSSetShaderResources(0, 3, nullSrvs3);

    ID3D11ShaderResourceView* resultSrv = mbSrv_.Get();

    // 2. Optional 2-pass separable GPU Gaussian blur (mbTex_ -> blurTempTex_ -> mbTex_)
    if (needBlur) {
        ID3D11ShaderResourceView* nullSrv[1] = { nullptr };
        ctx_->PSSetShaderResources(0, 1, nullSrv);
        ctx_->PSSetShader(psBlur_.Get(), nullptr, 0);
        ID3D11Buffer* blurCbs[1] = { blurCb_.Get() };
        ctx_->PSSetConstantBuffers(0, 1, blurCbs);
        ctx_->OMSetBlendState(opaqueBlend_.Get(), blendFactor, 0xFFFFFFFF);

        const float scaleStep = std::max(0.5f, blurRadius * 0.45f);
        auto writeBlurCB = [&](float dx, float dy, float op) {
            D3D11_MAPPED_SUBRESOURCE bMap{};
            if (SUCCEEDED(ctx_->Map(blurCb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &bMap))) {
                BlurCB bc{ { dx, dy, op, 0.0f } };
                std::memcpy(bMap.pData, &bc, sizeof(bc));
                ctx_->Unmap(blurCb_.Get(), 0);
            }
        };

        // Horizontal pass
        ID3D11RenderTargetView* tmpRtvArr[1] = { blurTempRtv_.Get() };
        ctx_->OMSetRenderTargets(1, tmpRtvArr, nullptr);
        ID3D11ShaderResourceView* hSrv[1] = { mbSrv_.Get() };
        ctx_->PSSetShaderResources(0, 1, hSrv);
        writeBlurCB(scaleStep / static_cast<float>(dstW), 0.0f, 1.0f);
        ctx_->Draw(3, 0);

        // Vertical pass back into mbTex_
        ctx_->PSSetShaderResources(0, 1, nullSrv);
        ctx_->OMSetRenderTargets(1, mbRtvArr, nullptr);
        ID3D11ShaderResourceView* vSrv[1] = { blurTempSrv_.Get() };
        ctx_->PSSetShaderResources(0, 1, vSrv);
        writeBlurCB(0.0f, scaleStep / static_cast<float>(dstH), 1.0f);
        ctx_->Draw(3, 0);
        ctx_->PSSetShaderResources(0, 1, nullSrv);

        // Restore TransformCB for final composite
        ctx_->PSSetConstantBuffers(0, 1, cbs);
        resultSrv = mbSrv_.Get();
    }

    // 3. Final composite onto seqRtv_ honoring clip opacity & blend mode
    if (needOverlay) {
        ctx_->CopyResource(blendCopyTex_.Get(), seqTex_.Get());
        ID3D11RenderTargetView* seqRtvArr[1] = { seqRtv_.Get() };
        ctx_->OMSetRenderTargets(1, seqRtvArr, nullptr);
        ctx_->OMSetBlendState(opaqueBlend_.Get(), blendFactor, 0xFFFFFFFF);
        ctx_->PSSetShader(psOverlay_.Get(), nullptr, 0);
        ID3D11ShaderResourceView* ovSrvs[2] = { resultSrv, blendCopySrv_.Get() };
        ctx_->PSSetShaderResources(0, 2, ovSrvs);
        writeTransformCB(BuildIdentityCB(dstW, dstH, static_cast<float>(center.opacity)));
        ctx_->Draw(3, 0);
        ID3D11ShaderResourceView* nullSrvs[2] = { nullptr, nullptr };
        ctx_->PSSetShaderResources(0, 2, nullSrvs);
    } else {
        ID3D11RenderTargetView* seqRtvArr[1] = { seqRtv_.Get() };
        ctx_->OMSetRenderTargets(1, seqRtvArr, nullptr);
        ctx_->OMSetBlendState(SelectBlendState(clip.blendMode), blendFactor, 0xFFFFFFFF);
        ctx_->PSSetShader(ps_.Get(), nullptr, 0);
        ID3D11ShaderResourceView* finSrv[1] = { resultSrv };
        ctx_->PSSetShaderResources(0, 1, finSrv);
        writeTransformCB(BuildIdentityCB(dstW, dstH, static_cast<float>(center.opacity)));
        ctx_->Draw(3, 0);
        ID3D11ShaderResourceView* nullSrv[1] = { nullptr };
        ctx_->PSSetShaderResources(0, 1, nullSrv);
    }
}

void GpuCompositor::RenderFrameToTarget(
    const DecodedFrame& frame,
    ID3D11Texture2D* tex,
    ID3D11RenderTargetView* rtv,
    int32_t w,
    int32_t h)
{
    if (frame.IsGpuZeroCopy()) {
        ID3D11RenderTargetView* rtvs[1] = { rtv };
        ctx_->OMSetRenderTargets(1, rtvs, nullptr);
        D3D11_VIEWPORT vp{};
        vp.Width = static_cast<float>(w);
        vp.Height = static_cast<float>(h);
        vp.MaxDepth = 1.0f;
        ctx_->RSSetViewports(1, &vp);
        const float blendFactor[4] = { 0, 0, 0, 0 };
        ctx_->OMSetBlendState(opaqueBlend_.Get(), blendFactor, 0xFFFFFFFF);
        ctx_->RSSetState(rast_.Get());
        ctx_->IASetInputLayout(nullptr);
        ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx_->VSSetShader(vs_.Get(), nullptr, 0);
        ctx_->PSSetShader(psNv12_.Get(), nullptr, 0);
        ID3D11ShaderResourceView* srvs[3] = { frame.ySrv.Get(), nullptr, frame.uvSrv.Get() };
        ctx_->PSSetShaderResources(0, 3, srvs);
        ID3D11SamplerState* samps[1] = { sampler_.Get() };
        ctx_->PSSetSamplers(0, 1, samps);
        ID3D11Buffer* cbs[1] = { cb_.Get() };
        ctx_->PSSetConstantBuffers(0, 1, cbs);
        D3D11_MAPPED_SUBRESOURCE cbMap{};
        if (SUCCEEDED(ctx_->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &cbMap))) {
            const TransformCB id = BuildIdentityCB(w, h, 1.0f);
            std::memcpy(cbMap.pData, &id, sizeof(id));
            ctx_->Unmap(cb_.Get(), 0);
        }
        ctx_->Draw(3, 0);
        ID3D11ShaderResourceView* nullSrvs[3] = { nullptr, nullptr, nullptr };
        ctx_->PSSetShaderResources(0, 3, nullSrvs);
        if (backBufferRtv_) {
            ID3D11RenderTargetView* bb[1] = { backBufferRtv_.Get() };
            ctx_->OMSetRenderTargets(1, bb, nullptr);
        }
    } else if (frame.bgra.size() >= static_cast<size_t>(w) * static_cast<size_t>(h) * 4u) {
        ctx_->UpdateSubresource(tex, 0, nullptr, frame.bgra.data(), static_cast<UINT>(w * 4), 0);
    }
}

ID3D11ShaderResourceView* GpuCompositor::CompositeSequenceFrame(
    const Project& project,
    TickTime seqTick,
    int32_t downsampleDiv,
    VideoDecoderPool& pool,
    bool syncDecode,
    int prefetchDir,
    bool* outFrameMissed)
{
    if (outFrameMissed) *outFrameMissed = false;
    const int32_t div = std::clamp(downsampleDiv, 1, 4);
    const int32_t outW = std::max(16, project.sequence.width / div);
    const int32_t outH = std::max(16, project.sequence.height / div);
    if (!EnsureSequenceTarget(outW, outH)) return nullptr;

    ID3D11RenderTargetView* rtvs[1] = { seqRtv_.Get() };
    ctx_->OMSetRenderTargets(1, rtvs, nullptr);
    const float clearCol[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    ctx_->ClearRenderTargetView(seqRtv_.Get(), clearCol);

    D3D11_VIEWPORT vp{};
    vp.Width = static_cast<float>(outW);
    vp.Height = static_cast<float>(outH);
    vp.MaxDepth = 1.0f;
    ctx_->RSSetViewports(1, &vp);

    const TickTime frameDur = FrameDurationTicks(project.sequence.fps);
    const int32_t maxDim = (div > 1) ? std::max(outW, outH) : 0;

    for (const auto& tr : project.sequence.videoTracks) {
        if (!tr.visible) continue;
        const int idx = tr.FindClipAt(seqTick);
        if (idx < 0) continue;
        const Clip& c = tr.clips[idx];
        if (c.disabled) continue;

        const TickTime localTick = c.SeqToLinearClipTime(seqTick);
        if (c.IsTextClip()) {
            const uint64_t hv = HashTextParams(c.text, outW, outH);
            auto& entry = textCache_[c.id];
            if (!entry.frame || entry.hash != hv) {
                entry.frame = RasterizeTextClip(c.text, outW, outH);
                entry.hash = hv;
            }
            if (entry.frame && entry.frame->width > 0 && entry.frame->height > 0) {
                DrawLayerWithEffects(*entry.frame, c, localTick, frameDur, outW, outH);
            }
            continue;
        }

        const MediaAsset* asset = project.FindAsset(c.assetId);
        if (!asset || !asset->hasVideo) continue;

        const TickTime mediaTick = c.SeqToSourceMediaTime(seqTick);
        bool exactHit = true;
        auto frame = syncDecode
                         ? pool.GetFrame(*asset, mediaTick, maxDim, /*forceCpuBgra=*/false)
                         : pool.TryGetFrameAsync(*asset, mediaTick, maxDim, &exactHit, /*isPlaybackRequest=*/(prefetchDir != 0));
        if (!syncDecode && (!frame || !exactHit)) {
            if (outFrameMissed) *outFrameMissed = true;
        }
        if (!syncDecode && prefetchDir != 0) {
            pool.PrefetchAhead(*asset, mediaTick, prefetchDir, 20, maxDim);
        }
        if (frame) {
            DrawLayerWithEffects(*frame, c, localTick, frameDur, outW, outH);
        }
    }

    if (backBufferRtv_) {
        ID3D11RenderTargetView* bb[1] = { backBufferRtv_.Get() };
        ctx_->OMSetRenderTargets(1, bb, nullptr);
    }
    return seqSrv_.Get();
}

ID3D11ShaderResourceView* GpuCompositor::CompositeSingleAssetFrame(
    const MediaAsset& asset,
    TickTime mediaTick,
    VideoDecoderPool& pool,
    int32_t maxDim)
{
    if (!asset.hasVideo) return nullptr;
    const int64_t bucket = asset.isStill ? 0 : TicksToFrame(std::max<TickTime>(0, mediaTick), asset.fps);
    if (sourceSrv_ && lastSourceAssetId_ == asset.id && lastSourceBucket_ == bucket && lastSourceMaxDim_ == maxDim) {
        return sourceSrv_.Get();
    }
    bool exactHit = false;
    auto frame = pool.TryGetFrameAsync(asset, mediaTick, maxDim, &exactHit, /*isPlaybackRequest=*/false);
    if (!frame || frame->width <= 0 || frame->height <= 0) return sourceSrv_.Get();
    if (!EnsureSourceTarget(frame->width, frame->height)) return nullptr;
    RenderFrameToTarget(*frame, sourceTex_.Get(), sourceRtv_.Get(), frame->width, frame->height);
    if (exactHit) {
        lastSourceAssetId_ = asset.id;
        lastSourceBucket_ = bucket;
        lastSourceMaxDim_ = maxDim;
    }
    return sourceSrv_.Get();
}

ID3D11ShaderResourceView* GpuCompositor::CompositeTrimSlotFrame(
    const MediaAsset& asset,
    TickTime mediaTick,
    VideoDecoderPool& pool,
    int slot,
    int32_t maxDim)
{
    if (!asset.hasVideo) return nullptr;
    slot = std::clamp(slot, 0, 1);
    auto frame = pool.TryGetFrameAsync(asset, mediaTick, maxDim, nullptr, /*isPlaybackRequest=*/false);
    if (!frame || frame->width <= 0 || frame->height <= 0) return nullptr;
    if (!EnsureTrimTarget(slot, frame->width, frame->height)) return nullptr;
    RenderFrameToTarget(*frame, trimTex_[slot].Get(), trimRtv_[slot].Get(), frame->width, frame->height);
    return trimSrv_[slot].Get();
}

Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> GpuCompositor::CreateTextureFromFrame(const DecodedFrame& frame) {
    if (frame.width <= 0 || frame.height <= 0 ||
        frame.bgra.size() < static_cast<size_t>(frame.width) * frame.height * 4) {
        return nullptr;
    }
    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(frame.width);
    td.Height = static_cast<UINT>(frame.height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = frame.bgra.data();
    init.SysMemPitch = static_cast<UINT>(frame.width * 4);
    Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    if (FAILED(device_->CreateTexture2D(&td, &init, &tex)) ||
        FAILED(device_->CreateShaderResourceView(tex.Get(), nullptr, &srv))) {
        return nullptr;
    }
    return srv;
}

bool GpuCompositor::CompositeSingleFrameForTest(
    const DecodedFrame& src,
    const TransformParams& tr,
    int32_t outW,
    int32_t outH,
    std::vector<uint8_t>& outBgra)
{
    if (!EnsureSequenceTarget(outW, outH)) return false;
    ID3D11RenderTargetView* rtvs[1] = { seqRtv_.Get() };
    ctx_->OMSetRenderTargets(1, rtvs, nullptr);
    const float clearCol[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    ctx_->ClearRenderTargetView(seqRtv_.Get(), clearCol);
    D3D11_VIEWPORT vp{};
    vp.Width = static_cast<float>(outW);
    vp.Height = static_cast<float>(outH);
    vp.MaxDepth = 1.0f;
    ctx_->RSSetViewports(1, &vp);
    Clip c;
    c.transform = tr;
    DrawLayerWithEffects(src, c, 0, kTicksPerSecond / 30, outW, outH);
    return ReadbackCurrentTarget(outBgra);
}

bool GpuCompositor::CompositeClipPairForTest(
    const DecodedFrame& baseSrc,
    const DecodedFrame& topSrc,
    const Clip& topClip,
    int32_t outW,
    int32_t outH,
    std::vector<uint8_t>& outBgra)
{
    if (!EnsureSequenceTarget(outW, outH)) return false;
    ID3D11RenderTargetView* rtvs[1] = { seqRtv_.Get() };
    ctx_->OMSetRenderTargets(1, rtvs, nullptr);
    const float clearCol[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    ctx_->ClearRenderTargetView(seqRtv_.Get(), clearCol);
    D3D11_VIEWPORT vp{};
    vp.Width = static_cast<float>(outW);
    vp.Height = static_cast<float>(outH);
    vp.MaxDepth = 1.0f;
    ctx_->RSSetViewports(1, &vp);
    Clip baseClip;
    DrawLayerWithEffects(baseSrc, baseClip, 0, kTicksPerSecond / 30, outW, outH);
    DrawLayerWithEffects(topSrc, topClip, 0, kTicksPerSecond / 30, outW, outH);
    return ReadbackCurrentTarget(outBgra);
}

bool GpuCompositor::ReadbackCurrentTarget(std::vector<uint8_t>& outBgra, int32_t* outW, int32_t* outH) {
    if (!seqTex_ || !stagingTex_ || seqW_ <= 0 || seqH_ <= 0) return false;
    ctx_->CopyResource(stagingTex_.Get(), seqTex_.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx_->Map(stagingTex_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
    const size_t rowBytes = static_cast<size_t>(seqW_) * 4u;
    outBgra.resize(rowBytes * static_cast<size_t>(seqH_));
    for (int32_t y = 0; y < seqH_; ++y) {
        std::memcpy(outBgra.data() + y * rowBytes,
                    static_cast<const uint8_t*>(mapped.pData) + y * mapped.RowPitch,
                    rowBytes);
    }
    ctx_->Unmap(stagingTex_.Get(), 0);
    if (outW) *outW = seqW_;
    if (outH) *outH = seqH_;
    return true;
}

} // namespace kinetik

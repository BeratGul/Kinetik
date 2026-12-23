#include "ui/ui_assets.h"
#include "ui/icon_svgs.h"

#include <d2d1_3.h>
#include <d2d1svg.h>
#include <dxgi.h>
#include <objbase.h>
#include <shlwapi.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace kinetik::ui {

namespace {

bool CreateRgbaSrv(ID3D11Device* device, int width, int height, const uint8_t* rgba, IconTexture& out) {
    if (!device || width <= 0 || height <= 0 || !rgba) return false;
    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(width);
    td.Height = static_cast<UINT>(height);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = rgba;
    init.SysMemPitch = static_cast<UINT>(width * 4);

    Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    if (FAILED(device->CreateTexture2D(&td, &init, &tex)) ||
        FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, &srv))) {
        return false;
    }
    out.srv = std::move(srv);
    out.width = static_cast<float>(width);
    out.height = static_cast<float>(height);
    return true;
}

bool LoadPngToSrv(ID3D11Device* device, const std::wstring& path, IconTexture& out) {
    if (!std::filesystem::exists(path)) return false;

    Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) {
        return false;
    }
    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder))) {
        return false;
    }
    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return false;
    Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
    if (FAILED(wic->CreateFormatConverter(&converter))) return false;
    if (FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA,
                                     WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeMedianCut))) {
        return false;
    }
    UINT w = 0, h = 0;
    if (FAILED(converter->GetSize(&w, &h)) || w == 0 || h == 0) return false;

    std::vector<uint8_t> rgba(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
    if (FAILED(converter->CopyPixels(nullptr, w * 4, static_cast<UINT>(rgba.size()), rgba.data()))) {
        return false;
    }
    return CreateRgbaSrv(device, static_cast<int>(w), static_cast<int>(h), rgba.data(), out);
}

} // namespace

// Renders SVG markup to straight-alpha RGBA through Direct2D's native SVG support.
class SvgRasterizer {
public:
    bool Initialize() {
        Microsoft::WRL::ComPtr<ID3D11Device> d3d;
        const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0,
                                     D3D11_SDK_VERSION, &d3d, nullptr, nullptr))) {
            return false;
        }
        Microsoft::WRL::ComPtr<IDXGIDevice> dxgi;
        Microsoft::WRL::ComPtr<ID2D1Factory1> factory;
        Microsoft::WRL::ComPtr<ID2D1Device> d2d;
        Microsoft::WRL::ComPtr<ID2D1DeviceContext> dc;
        if (FAILED(d3d.As(&dxgi)) ||
            FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())) ||
            FAILED(factory->CreateDevice(dxgi.Get(), &d2d)) ||
            FAILED(d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc))) {
            return false;
        }
        return SUCCEEDED(dc.As(&dc_)); // ID2D1DeviceContext5: Windows 10 1703+
    }

    bool Render(const char* body, int px, std::vector<uint8_t>& rgba) {
        const std::string svg = std::string("<svg xmlns='http://www.w3.org/2000/svg' width='18' height='18' "
                                            "viewBox='0 0 18 18' fill='#fff'>") + body + "</svg>";
        Microsoft::WRL::ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(svg.data()), static_cast<UINT>(svg.size())));
        Microsoft::WRL::ComPtr<ID2D1SvgDocument> doc;
        if (!stream || FAILED(dc_->CreateSvgDocument(stream.Get(), D2D1::SizeF(18.0f, 18.0f), &doc))) return false;

        const D2D1_PIXEL_FORMAT fmt = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
        const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT32>(px), static_cast<UINT32>(px));
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> target, readback;
        if (FAILED(dc_->CreateBitmap(size, nullptr, 0, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, fmt), &target)) ||
            FAILED(dc_->CreateBitmap(size, nullptr, 0, D2D1::BitmapProperties1(
                D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, fmt), &readback))) {
            return false;
        }
        dc_->SetTarget(target.Get());
        dc_->BeginDraw();
        dc_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        const float scale = static_cast<float>(px) / 18.0f;
        dc_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
        dc_->DrawSvgDocument(doc.Get());
        const HRESULT hr = dc_->EndDraw();
        dc_->SetTarget(nullptr);
        if (FAILED(hr) || FAILED(readback->CopyFromBitmap(nullptr, target.Get(), nullptr))) return false;

        D2D1_MAPPED_RECT map{};
        if (FAILED(readback->Map(D2D1_MAP_OPTIONS_READ, &map))) return false;
        rgba.resize(static_cast<size_t>(px) * static_cast<size_t>(px) * 4u);
        for (int y = 0; y < px; ++y) {
            const uint8_t* src = map.bits + static_cast<size_t>(y) * map.pitch;
            uint8_t* dst = rgba.data() + static_cast<size_t>(y) * static_cast<size_t>(px) * 4u;
            for (int x = 0; x < px; ++x, src += 4, dst += 4) {
                const int a = src[3];
                auto straight = [a](int c) { return static_cast<uint8_t>(a ? std::min(255, (c * 255 + a / 2) / a) : 255); };
                dst[0] = straight(src[2]);
                dst[1] = straight(src[1]);
                dst[2] = straight(src[0]);
                dst[3] = static_cast<uint8_t>(a);
            }
        }
        readback->Unmap();
        return true;
    }

private:
    Microsoft::WRL::ComPtr<ID2D1DeviceContext5> dc_;
};

UiAssets::UiAssets() = default;
UiAssets::~UiAssets() = default;

bool UiAssets::Initialize(ID3D11Device* device) {
    if (!device) return false;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    device_ = device;
    for (const IconSvg& icon : kIconSvgs) svgBodies_[static_cast<size_t>(icon.id)] = icon.body;
    svg_ = std::make_unique<SvgRasterizer>();
    if (!svg_->Initialize()) svg_.reset(); // callers fall back to the procedural icons

    wchar_t exePath[MAX_PATH]{};
    std::filesystem::path exeDir;
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) exeDir = std::filesystem::path(exePath).parent_path();

    for (const auto& p : { exeDir / L"kinetik_icon.png", exeDir / L".." / L"assets" / L"kinetik_icon.png" }) {
        if (LoadPngToSrv(device, p.wstring(), logo_)) break;
    }

    // UI text: bundled Source Sans (OFL). Menus: Segoe UI, like native Windows menus.
    auto firstExisting = [](std::initializer_list<std::filesystem::path> paths) -> std::string {
        for (const auto& p : paths) {
            if (std::filesystem::exists(p)) {
                const std::u8string u = p.u8string();
                return std::string(u.begin(), u.end());
            }
        }
        return {};
    };
    fontMenuPath_ = firstExisting({ "C:\\Windows\\Fonts\\segoeui.ttf" });
    fontRegularPath_ = firstExisting({ exeDir / "fonts" / "SourceSansPro-Regular.ttf",
                                       exeDir / ".." / "assets" / "fonts" / "SourceSansPro-Regular.ttf",
                                       "C:\\Windows\\Fonts\\segoeui.ttf" });
    fontBoldPath_ = firstExisting({ exeDir / "fonts" / "SourceSansPro-SemiBold.ttf",
                                    exeDir / ".." / "assets" / "fonts" / "SourceSansPro-SemiBold.ttf",
                                    "C:\\Windows\\Fonts\\segoeuib.ttf" });
    return true;
}

const IconTexture* UiAssets::GetIcon(UiIcon id, int px) const {
    if (id == UiIcon::AppLogo) return logo_.srv ? &logo_ : nullptr;
    const size_t idx = static_cast<size_t>(id);
    if (!svg_ || idx >= svgBodies_.size() || !svgBodies_[idx] || px <= 0 || px > 512) return nullptr;

    const auto [it, inserted] = iconCache_.try_emplace((static_cast<uint32_t>(idx) << 16) | static_cast<uint32_t>(px));
    if (inserted) {
        std::vector<uint8_t> rgba;
        if (svg_->Render(svgBodies_[idx], px, rgba)) CreateRgbaSrv(device_.Get(), px, px, rgba.data(), it->second);
    }
    return it->second.srv ? &it->second : nullptr;
}

bool DrawUiIcon(ImDrawList* dl, const UiAssets& assets, UiIcon id, ImVec2 center, float boxSize, ImU32 tint) {
    if (!dl || boxSize <= 0.0f) return false;
    const float px = std::max(1.0f, std::round(boxSize));
    const IconTexture* tex = assets.GetIcon(id, static_cast<int>(px));
    if (!tex) return false;

    // Snap to whole pixels so the 1:1 raster stays crisp.
    const ImVec2 p0(std::round(center.x - px * 0.5f), std::round(center.y - px * 0.5f));
    dl->AddImage(reinterpret_cast<ImTextureID>(tex->srv.Get()), p0, ImVec2(p0.x + px, p0.y + px),
                 ImVec2(0, 0), ImVec2(1, 1), tint);
    return true;
}

} // namespace kinetik::ui

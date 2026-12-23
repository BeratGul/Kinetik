#include "ui/ui_assets.h"

#include <objbase.h>
#include <wincodec.h>

#include <algorithm>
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

bool UiAssets::Initialize(ID3D11Device* device) {
    if (!device) return false;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    loadedCount_ = 0;

    // Load Kinetik app logo relative to executable directory.
    wchar_t exePath[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
        const std::filesystem::path exeDir = std::filesystem::path(exePath).parent_path();
        const std::filesystem::path candidates[] = {
            exeDir / L"kinetik_icon.png",
            exeDir / L".." / L"assets" / L"kinetik_icon.png",
        };
        for (const auto& p : candidates) {
            IconTexture tex;
            if (LoadPngToSrv(device, p.wstring(), tex)) {
                icons_[static_cast<size_t>(UiIcon::AppLogo)] = std::move(tex);
                ++loadedCount_;
                break;
            }
        }
    }

    // Use Windows Segoe UI system fonts.
    if (std::filesystem::exists("C:\\Windows\\Fonts\\segoeui.ttf")) {
        fontRegularPath_ = "C:\\Windows\\Fonts\\segoeui.ttf";
    }
    if (std::filesystem::exists("C:\\Windows\\Fonts\\segoeuib.ttf")) {
        fontBoldPath_ = "C:\\Windows\\Fonts\\segoeuib.ttf";
    }
    return true;
}

bool DrawUiIcon(ImDrawList* dl, const UiAssets& assets, UiIcon id, ImVec2 center, float boxSize, ImU32 tint) {
    if (!dl || boxSize <= 0.0f) return false;
    const IconTexture* tex = assets.GetIcon(id);
    if (!tex || !tex->srv || tex->width <= 0.0f || tex->height <= 0.0f) return false;

    const float aspect = tex->width / tex->height;
    float dw = boxSize;
    float dh = boxSize;
    if (aspect > 1.0f) dh = boxSize / aspect;
    else dw = boxSize * aspect;

    const ImVec2 p0(center.x - dw * 0.5f, center.y - dh * 0.5f);
    const ImVec2 p1(center.x + dw * 0.5f, center.y + dh * 0.5f);
    dl->AddImage(reinterpret_cast<ImTextureID>(tex->srv.Get()), p0, p1, ImVec2(0, 0), ImVec2(1, 1), tint);
    return true;
}

} // namespace kinetik::ui

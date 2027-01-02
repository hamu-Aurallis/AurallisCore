#pragma once

#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <dcomp.h>
#include <wincodec.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include "theme.hpp"

namespace aurallis {

// Minimal RAII COM smart pointer (no ATL/WRL required in MinGW)
template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    ComPtr(std::nullptr_t) {}
    explicit ComPtr(T* p) : ptr_(p) {}
    ComPtr(const ComPtr& o) : ptr_(o.ptr_) { if (ptr_) ptr_->AddRef(); }
    ComPtr(ComPtr&& o) noexcept : ptr_(o.ptr_) { o.ptr_ = nullptr; }
    ~ComPtr() { Reset(); }

    ComPtr& operator=(const ComPtr& o) {
        if (this != &o) {
            Reset();
            ptr_ = o.ptr_;
            if (ptr_) ptr_->AddRef();
        }
        return *this;
    }
    ComPtr& operator=(ComPtr&& o) noexcept {
        if (this != &o) {
            Reset();
            ptr_ = o.ptr_;
            o.ptr_ = nullptr;
        }
        return *this;
    }
    ComPtr& operator=(std::nullptr_t) { Reset(); return *this; }

    void Reset() {
        if (ptr_) { ptr_->Release(); ptr_ = nullptr; }
    }
    T* Get() const { return ptr_; }
    T** GetAddressOf() { Reset(); return &ptr_; }
    T* operator->() const { return ptr_; }
    explicit operator bool() const { return ptr_ != nullptr; }

private:
    T* ptr_ = nullptr;
};

struct FontSet {
    ComPtr<IDWriteTextFormat> ui_reg;
    ComPtr<IDWriteTextFormat> ui_med;
    ComPtr<IDWriteTextFormat> ui_bold;
    ComPtr<IDWriteTextFormat> ui_small;
    ComPtr<IDWriteTextFormat> ui_xs;
    ComPtr<IDWriteTextFormat> card_title;
    ComPtr<IDWriteTextFormat> card_sub;
    ComPtr<IDWriteTextFormat> display_hero;
    ComPtr<IDWriteTextFormat> display_big;
    ComPtr<IDWriteTextFormat> display_med;
    ComPtr<IDWriteTextFormat> lyric_active;
    ComPtr<IDWriteTextFormat> lyric_near;
    ComPtr<IDWriteTextFormat> lyric_far;
    ComPtr<IDWriteTextFormat> mono_reg;
    ComPtr<IDWriteTextFormat> mono_small;
    ComPtr<IDWriteTextFormat> mono_big;
};

class GpuContext {
public:
    bool Init(HWND hwnd, uint32_t width_px, uint32_t height_px, float dpi) {
        hwnd_ = hwnd;
        dpi_ = dpi > 1.0f ? dpi : 96.0f;
        width_px_ = std::max<uint32_t>(1, width_px);
        height_px_ = std::max<uint32_t>(1, height_px);

        D2D1_FACTORY_OPTIONS opts{};
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1),
                                     &opts, reinterpret_cast<void**>(d2d_factory_.GetAddressOf()))))
            return false;

        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf()))))
            return false;

        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                         __uuidof(IWICImagingFactory), reinterpret_cast<void**>(wic_.GetAddressOf()));

        if (!CreateFonts()) return false;
        return CreateDeviceResources();
    }

    void Shutdown() {
        DiscardDeviceResources();
        wic_.Reset();
        dwrite_.Reset();
        d2d_factory_.Reset();
    }

    void SetLyricsFontScale(float scale) {
        if (!dwrite_) return;
        float sc = std::clamp(scale, 0.70f, 1.60f);
        const wchar_t* ui = L"Yu Gothic UI";
        CreateTextFmt(ui, DWRITE_FONT_WEIGHT_BOLD,    22.5f * sc, fonts_.lyric_active);
        CreateTextFmt(ui, DWRITE_FONT_WEIGHT_MEDIUM,  16.5f * sc, fonts_.lyric_near);
        CreateTextFmt(ui, DWRITE_FONT_WEIGHT_REGULAR, 15.0f * sc, fonts_.lyric_far);
    }

    bool Resize(uint32_t width_px, uint32_t height_px, float dpi) {
        dpi_ = dpi > 1.0f ? dpi : 96.0f;
        uint32_t nw = std::max<uint32_t>(1, width_px);
        uint32_t nh = std::max<uint32_t>(1, height_px);
        if (!d2d_ctx_ || !swap_chain_) {
            width_px_ = nw;
            height_px_ = nh;
            return CreateDeviceResources();
        }
        if (nw == width_px_ && nh == height_px_) {
            d2d_ctx_->SetDpi(dpi_, dpi_);
            return true;
        }
        width_px_ = nw;
        height_px_ = nh;
        d2d_ctx_->SetTarget(nullptr);
        target_bitmap_.Reset();

        HRESULT hr = swap_chain_->ResizeBuffers(2, width_px_, height_px_, DXGI_FORMAT_B8G8R8A8_UNORM, 0);
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            return RecreateDevice();
        }
        if (FAILED(hr)) return false;

        if (!BindBackBuffer()) return false;
        d2d_ctx_->SetDpi(dpi_, dpi_);
        need_full_present_ = true;
        if (dcomp_device_) dcomp_device_->Commit();
        return true;
    }

    bool RecreateDevice() {
        DiscardDeviceResources();
        if (!CreateDeviceResources()) return false;
        ++device_epoch_;
        need_full_present_ = true;
        return true;
    }

    void BeginDraw() {
        if (!d2d_ctx_) return;
        d2d_ctx_->SetTarget(target_bitmap_.Get());
        d2d_ctx_->SetDpi(dpi_, dpi_);
        d2d_ctx_->BeginDraw();
    }

    bool EndDrawAndPresent(const std::vector<RECT>& dirty_rects_px, bool vsync = true) {
        if (!d2d_ctx_ || !swap_chain_) return false;
        HRESULT hr = d2d_ctx_->EndDraw();
        last_end_draw_hr_ = hr;
        if (hr == D2DERR_RECREATE_TARGET) {
            ++recreate_count_;
            RecreateDevice();
            return false;
        }

        DXGI_PRESENT_PARAMETERS params{};
        std::vector<RECT> clamped;
        if (!need_full_present_ && !dirty_rects_px.empty() && dirty_rects_px.size() <= 16) {
            clamped.reserve(dirty_rects_px.size());
            for (const auto& r : dirty_rects_px) {
                RECT c{};
                c.left   = std::clamp<LONG>(r.left, 0, static_cast<LONG>(width_px_));
                c.top    = std::clamp<LONG>(r.top, 0, static_cast<LONG>(height_px_));
                c.right  = std::clamp<LONG>(r.right, 0, static_cast<LONG>(width_px_));
                c.bottom = std::clamp<LONG>(r.bottom, 0, static_cast<LONG>(height_px_));
                if (c.right > c.left && c.bottom > c.top) clamped.push_back(c);
            }
            if (!clamped.empty()) {
                params.DirtyRectsCount = static_cast<UINT>(clamped.size());
                params.pDirtyRects = clamped.data();
            }
        }

        auto tp0 = std::chrono::steady_clock::now();
        hr = swap_chain_->Present1(vsync ? 1 : 0, 0, &params);
        double pres_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tp0).count();
        last_present_hr_ = hr;
        last_present_ms_ = pres_ms;
        if (pres_ms > max_present_ms_) max_present_ms_ = pres_ms;
        present_ms_sum_ += pres_ms;
        ++present_count_;
        if (vsync) ++present_vsync_count_;
        else ++present_nosync_count_;
        if (pres_ms >= 35.0) ++present_stall_count_;

        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            ++recreate_count_;
            RecreateDevice();
            return false;
        }
        need_full_present_ = false;
        if (dcomp_device_ && !dcomp_committed_) {
            dcomp_device_->Commit();
            dcomp_committed_ = true;
        }
        return SUCCEEDED(hr);
    }

    // Create an offscreen GPU-resident render-target bitmap for a UI region cache
    ComPtr<ID2D1Bitmap1> CreateOffscreenTarget(uint32_t px_w, uint32_t px_h) {
        if (!d2d_ctx_ || px_w == 0 || px_h == 0) return nullptr;
        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            dpi_, dpi_);
        ComPtr<ID2D1Bitmap1> bmp;
        if (FAILED(d2d_ctx_->CreateBitmap(D2D1::SizeU(px_w, px_h), nullptr, 0, &props, bmp.GetAddressOf())))
            return nullptr;
        return bmp;
    }

    // Create a GPU ID2D1Bitmap directly from pre-decoded 32bpp PBGRA CPU pixels (0.05ms on UI thread!)
    ComPtr<ID2D1Bitmap> CreateBitmapFromPbgra(const uint8_t* pixels, uint32_t w, uint32_t h) {
        if (!d2d_ctx_ || !pixels || w == 0 || h == 0) return nullptr;
        D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        ComPtr<ID2D1Bitmap> bmp;
        if (FAILED(d2d_ctx_->CreateBitmap(D2D1::SizeU(w, h), pixels, w * 4, &props, bmp.GetAddressOf())))
            return nullptr;
        return bmp;
    }

    // Static background-thread WIC decoder -> raw 32bpp PBGRA buffer (safe to call off the UI thread!)
    static bool DecodeImageBytesToPbgra(IWICImagingFactory* wic, const uint8_t* data, size_t size,
                                        uint32_t max_dim, std::vector<uint8_t>& out_px, uint32_t& out_w, uint32_t& out_h) {
        if (!wic || !data || size == 0) return false;
        ComPtr<IWICStream> stream;
        if (FAILED(wic->CreateStream(stream.GetAddressOf()))) return false;
        if (FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(data), static_cast<DWORD>(size)))) return false;
        ComPtr<IWICBitmapDecoder> dec;
        if (FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, dec.GetAddressOf()))) return false;
        return DecodeDecoderToPbgra(wic, dec.Get(), max_dim, out_px, out_w, out_h);
    }

    static bool DecodeImageFileToPbgra(IWICImagingFactory* wic, const std::wstring& path,
                                       uint32_t max_dim, std::vector<uint8_t>& out_px, uint32_t& out_w, uint32_t& out_h) {
        if (!wic || path.empty()) return false;
        ComPtr<IWICBitmapDecoder> dec;
        if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                  WICDecodeMetadataCacheOnLoad, dec.GetAddressOf()))) return false;
        return DecodeDecoderToPbgra(wic, dec.Get(), max_dim, out_px, out_w, out_h);
    }

    static bool DecodeDecoderToPbgra(IWICImagingFactory* wic, IWICBitmapDecoder* decoder, uint32_t max_dim,
                                     std::vector<uint8_t>& out_px, uint32_t& out_w, uint32_t& out_h) {
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(0, frame.GetAddressOf()))) return false;
        UINT fw = 0, fh = 0;
        frame->GetSize(&fw, &fh);
        if (fw == 0 || fh == 0) return false;
        IWICBitmapSource* src = frame.Get();
        ComPtr<IWICBitmapScaler> scaler;
        UINT nw = fw, nh = fh;
        if (fw > max_dim || fh > max_dim) {
            float sc = static_cast<float>(max_dim) / static_cast<float>(std::max(fw, fh));
            nw = std::max<UINT>(1, static_cast<UINT>(fw * sc));
            nh = std::max<UINT>(1, static_cast<UINT>(fh * sc));
            if (SUCCEEDED(wic->CreateBitmapScaler(scaler.GetAddressOf())) &&
                SUCCEEDED(scaler->Initialize(frame.Get(), nw, nh, WICBitmapInterpolationModeLinear))) {
                src = scaler.Get();
            } else { nw = fw; nh = fh; }
        }
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(wic->CreateFormatConverter(conv.GetAddressOf()))) return false;
        if (FAILED(conv->Initialize(src, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                    nullptr, 0.0f, WICBitmapPaletteTypeCustom))) return false;
        out_w = nw; out_h = nh;
        out_px.resize(static_cast<size_t>(nw) * nh * 4);
        return SUCCEEDED(conv->CopyPixels(nullptr, nw * 4, static_cast<UINT>(out_px.size()), out_px.data()));
    }

    // Decode image bytes (JPEG/PNG/BMP) to GPU D2D1Bitmap via WIC
    ComPtr<ID2D1Bitmap> DecodeImageFromMemory(const uint8_t* data, size_t size, uint32_t max_dim = 256) {
        if (!wic_ || !d2d_ctx_ || !data || size == 0) return nullptr;
        ComPtr<IWICStream> stream;
        if (FAILED(wic_->CreateStream(stream.GetAddressOf()))) return nullptr;
        if (FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(data), static_cast<DWORD>(size)))) return nullptr;
        ComPtr<IWICBitmapDecoder> decoder;
        if (FAILED(wic_->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf())))
            return nullptr;
        return DecodeFrameToBitmap(decoder.Get(), max_dim);
    }

    ComPtr<ID2D1Bitmap> DecodeImageFromFile(const std::wstring& path, uint32_t max_dim = 256) {
        if (!wic_ || !d2d_ctx_ || path.empty()) return nullptr;
        ComPtr<IWICBitmapDecoder> decoder;
        if (FAILED(wic_->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                   WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf())))
            return nullptr;
        return DecodeFrameToBitmap(decoder.Get(), max_dim);
    }

    // Load embedded Win32 ICON resource (e.g. aurallis.ico) as a crisp GPU ID2D1Bitmap via WIC
    ComPtr<ID2D1Bitmap> LoadAppIconBitmap(HINSTANCE hInst, int resource_id = 1, int px_size = 64) {
        if (!wic_ || !d2d_ctx_) return nullptr;
        HICON hIcon = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(resource_id),
                                                    IMAGE_ICON, px_size, px_size, LR_DEFAULTCOLOR));
        if (!hIcon) return nullptr;
        ComPtr<IWICBitmap> wic_bmp;
        HRESULT hr = wic_->CreateBitmapFromHICON(hIcon, wic_bmp.GetAddressOf());
        DestroyIcon(hIcon);
        if (FAILED(hr) || !wic_bmp) return nullptr;

        ComPtr<IWICFormatConverter> conv;
        if (FAILED(wic_->CreateFormatConverter(conv.GetAddressOf()))) return nullptr;
        if (FAILED(conv->Initialize(wic_bmp.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                    nullptr, 0.0f, WICBitmapPaletteTypeCustom)))
            return nullptr;

        ComPtr<ID2D1Bitmap> bmp;
        if (FAILED(d2d_ctx_->CreateBitmapFromWicBitmap(conv.Get(), nullptr, bmp.GetAddressOf())))
            return nullptr;
        return bmp;
    }

    // Fast 3-pass separable box blur (= smooth Gaussian blur, <0.4 ms once per track) for blurred Now Playing backdrop
    ComPtr<ID2D1Bitmap> DecodeBlurredImageFromMemory(const uint8_t* data, size_t size, uint32_t max_dim = 96, int radius = 7) {
        if (!wic_ || !d2d_ctx_ || !data || size == 0) return nullptr;
        std::vector<uint8_t> px; uint32_t w = 0, h = 0;
        if (!DecodeImageBytesToPbgra(wic_.Get(), data, size, max_dim, px, w, h)) return nullptr;
        ApplyGaussianBoxBlur(px, w, h, radius);
        return CreateBitmapFromPbgra(px.data(), w, h);
    }

    ComPtr<ID2D1Bitmap> DecodeBlurredImageFromFile(const std::wstring& path, uint32_t max_dim = 96, int radius = 7) {
        if (!wic_ || !d2d_ctx_ || path.empty()) return nullptr;
        std::vector<uint8_t> px; uint32_t w = 0, h = 0;
        if (!DecodeImageFileToPbgra(wic_.Get(), path, max_dim, px, w, h)) return nullptr;
        ApplyGaussianBoxBlur(px, w, h, radius);
        return CreateBitmapFromPbgra(px.data(), w, h);
    }

    static void ApplyGaussianBoxBlur(std::vector<uint8_t>& px, uint32_t w, uint32_t h, int radius) {
        if (w < 2 || h < 2 || radius <= 0) return;
        std::vector<uint8_t> tmp(px.size());
        const int iw = static_cast<int>(w);
        const int ih = static_cast<int>(h);
        const int r = std::clamp(radius, 1, 24);
        for (int pass = 0; pass < 3; ++pass) {
            // Horizontal pass: px -> tmp
            for (int y = 0; y < ih; ++y) {
                for (int x = 0; x < iw; ++x) {
                    int sb = 0, sg = 0, sr = 0, sa = 0, cnt = 0;
                    for (int k = -r; k <= r; ++k) {
                        int sx = std::clamp(x + k, 0, iw - 1);
                        size_t o = (static_cast<size_t>(y) * w + static_cast<size_t>(sx)) * 4;
                        sb += px[o + 0]; sg += px[o + 1]; sr += px[o + 2]; sa += px[o + 3];
                        ++cnt;
                    }
                    size_t dst = (static_cast<size_t>(y) * w + static_cast<size_t>(x)) * 4;
                    tmp[dst + 0] = static_cast<uint8_t>(sb / cnt);
                    tmp[dst + 1] = static_cast<uint8_t>(sg / cnt);
                    tmp[dst + 2] = static_cast<uint8_t>(sr / cnt);
                    tmp[dst + 3] = static_cast<uint8_t>(sa / cnt);
                }
            }
            // Vertical pass: tmp -> px
            for (int y = 0; y < ih; ++y) {
                for (int x = 0; x < iw; ++x) {
                    int sb = 0, sg = 0, sr = 0, sa = 0, cnt = 0;
                    for (int k = -r; k <= r; ++k) {
                        int sy = std::clamp(y + k, 0, ih - 1);
                        size_t o = (static_cast<size_t>(sy) * w + static_cast<size_t>(x)) * 4;
                        sb += tmp[o + 0]; sg += tmp[o + 1]; sr += tmp[o + 2]; sa += tmp[o + 3];
                        ++cnt;
                    }
                    size_t dst = (static_cast<size_t>(y) * w + static_cast<size_t>(x)) * 4;
                    px[dst + 0] = static_cast<uint8_t>(sb / cnt);
                    px[dst + 1] = static_cast<uint8_t>(sg / cnt);
                    px[dst + 2] = static_cast<uint8_t>(sr / cnt);
                    px[dst + 3] = static_cast<uint8_t>(sa / cnt);
                }
            }
        }
        // Subtle 1.25x ambient saturation lift (matching DESIGN.md Apple Music ambient backdrop)
        const float sat = 1.25f;
        for (size_t i = 0; i + 3 < px.size(); i += 4) {
            float b = static_cast<float>(px[i + 0]);
            float g = static_cast<float>(px[i + 1]);
            float r_c = static_cast<float>(px[i + 2]);
            float luma = 0.2126f * r_c + 0.7152f * g + 0.0722f * b;
            px[i + 0] = static_cast<uint8_t>(std::clamp(luma + (b - luma) * sat, 0.0f, 255.0f));
            px[i + 1] = static_cast<uint8_t>(std::clamp(luma + (g - luma) * sat, 0.0f, 255.0f));
            px[i + 2] = static_cast<uint8_t>(std::clamp(luma + (r_c - luma) * sat, 0.0f, 255.0f));
        }
    }

    ID2D1SolidColorBrush* Solid(const D2D1_COLOR_F& c) {
        if (brush_) brush_->SetColor(c);
        return brush_.Get();
    }

    float MeasureTextWidth(const std::wstring& text, IDWriteTextFormat* fmt) const {
        if (!dwrite_ || !fmt || text.empty()) return 0.0f;
        ComPtr<IDWriteTextLayout> layout;
        if (FAILED(dwrite_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()),
                                             fmt, 2000.0f, 200.0f, layout.GetAddressOf()))) return 0.0f;
        layout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TEXT_METRICS m{};
        if (SUCCEEDED(layout->GetMetrics(&m))) return m.widthIncludingTrailingWhitespace;
        return 0.0f;
    }

    void DrawTextEllipsis(const std::wstring& text, IDWriteTextFormat* fmt, const D2D1_RECT_F& rect,
                          const D2D1_COLOR_F& color, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
                          DWRITE_PARAGRAPH_ALIGNMENT valign = DWRITE_PARAGRAPH_ALIGNMENT_CENTER) {
        if (!d2d_ctx_ || !dwrite_ || !fmt || text.empty()) return;
        float w = theme::RectW(rect);
        float h = theme::RectH(rect);
        if (w <= 1.0f || h <= 1.0f) return;
        ComPtr<IDWriteTextLayout> layout;
        if (FAILED(dwrite_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()),
                                             fmt, w, h, layout.GetAddressOf()))) return;
        layout->SetTextAlignment(align);
        layout->SetParagraphAlignment(valign);
        layout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
        ComPtr<IDWriteInlineObject> sign;
        dwrite_->CreateEllipsisTrimmingSign(fmt, sign.GetAddressOf());
        layout->SetTrimming(&trim, sign.Get());
        d2d_ctx_->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), layout.Get(), Solid(color),
                                 D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    void DrawTextWrapped(const std::wstring& text, IDWriteTextFormat* fmt, const D2D1_RECT_F& rect,
                         const D2D1_COLOR_F& color, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
                         DWRITE_PARAGRAPH_ALIGNMENT valign = DWRITE_PARAGRAPH_ALIGNMENT_NEAR) {
        if (!d2d_ctx_ || !dwrite_ || !fmt || text.empty()) return;
        float w = theme::RectW(rect);
        float h = theme::RectH(rect);
        if (w <= 1.0f || h <= 1.0f) return;
        ComPtr<IDWriteTextLayout> layout;
        if (FAILED(dwrite_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()),
                                             fmt, w, h, layout.GetAddressOf()))) return;
        layout->SetTextAlignment(align);
        layout->SetParagraphAlignment(valign);
        layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        d2d_ctx_->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), layout.Get(), Solid(color),
                                 D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    ID2D1DeviceContext* Ctx() const { return d2d_ctx_.Get(); }
    ID2D1Bitmap1* BackBuffer() const { return target_bitmap_.Get(); }
    IDWriteFactory* DWrite() const { return dwrite_.Get(); }
    const FontSet& Fonts() const { return fonts_; }
    float Dpi() const { return dpi_; }
    float Scale() const { return dpi_ / 96.0f; }
    float WidthDip() const { return static_cast<float>(width_px_) * 96.0f / dpi_; }
    float HeightDip() const { return static_cast<float>(height_px_) * 96.0f / dpi_; }
    uint32_t WidthPx() const { return width_px_; }
    uint32_t HeightPx() const { return height_px_; }
    uint64_t DeviceEpoch() const { return device_epoch_; }
    const std::wstring& AdapterName() const { return adapter_name_; }
    bool IsDirectComposition() const { return dcomp_device_.Get() != nullptr; }
    bool IsWarpSoftware() const { return is_warp_; }
    uint64_t PresentCount() const { return present_count_; }
    uint64_t PresentVsyncCount() const { return present_vsync_count_; }
    uint64_t PresentNoSyncCount() const { return present_nosync_count_; }
    uint64_t PresentStallCount() const { return present_stall_count_; }
    uint64_t RecreateCount() const { return recreate_count_; }
    double LastPresentMs() const { return last_present_ms_; }
    double MaxPresentMs() const { return max_present_ms_; }
    double AvgPresentMs() const { return present_count_ > 0 ? (present_ms_sum_ / static_cast<double>(present_count_)) : 0.0; }
    HRESULT LastEndDrawHr() const { return last_end_draw_hr_; }
    HRESULT LastPresentHr() const { return last_present_hr_; }
    void MarkNeedFullPresent() { need_full_present_ = true; }

private:
    ComPtr<ID2D1Bitmap> DecodeFrameToBitmap(IWICBitmapDecoder* decoder, uint32_t max_dim) {
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(0, frame.GetAddressOf()))) return nullptr;
        UINT fw = 0, fh = 0;
        frame->GetSize(&fw, &fh);
        if (fw == 0 || fh == 0) return nullptr;

        IWICBitmapSource* src = frame.Get();
        ComPtr<IWICBitmapScaler> scaler;
        if (fw > max_dim || fh > max_dim) {
            float sc = static_cast<float>(max_dim) / static_cast<float>(std::max(fw, fh));
            UINT nw = std::max<UINT>(1, static_cast<UINT>(fw * sc));
            UINT nh = std::max<UINT>(1, static_cast<UINT>(fh * sc));
            if (SUCCEEDED(wic_->CreateBitmapScaler(scaler.GetAddressOf())) &&
                SUCCEEDED(scaler->Initialize(frame.Get(), nw, nh, WICBitmapInterpolationModeFant))) {
                src = scaler.Get();
            }
        }

        ComPtr<IWICFormatConverter> conv;
        if (FAILED(wic_->CreateFormatConverter(conv.GetAddressOf()))) return nullptr;
        if (FAILED(conv->Initialize(src, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                    nullptr, 0.0f, WICBitmapPaletteTypeCustom)))
            return nullptr;

        ComPtr<ID2D1Bitmap> bmp;
        if (FAILED(d2d_ctx_->CreateBitmapFromWicBitmap(conv.Get(), nullptr, bmp.GetAddressOf())))
            return nullptr;
        return bmp;
    }

    bool CreateTextFmt(const wchar_t* family, DWRITE_FONT_WEIGHT weight, float dip_size, ComPtr<IDWriteTextFormat>& out) {
        HRESULT hr = dwrite_->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                               DWRITE_FONT_STRETCH_NORMAL, dip_size, L"ja-JP", out.GetAddressOf());
        if (FAILED(hr)) {
            hr = dwrite_->CreateTextFormat(L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                           DWRITE_FONT_STRETCH_NORMAL, dip_size, L"ja-JP", out.GetAddressOf());
        }
        return SUCCEEDED(hr);
    }

    bool CreateFonts() {
        const wchar_t* ui = L"Yu Gothic UI";
        const wchar_t* disp = L"Segoe UI Variable Display";
        const wchar_t* mono = L"Cascadia Mono";
        bool ok = true;
        ok &= CreateTextFmt(ui,   DWRITE_FONT_WEIGHT_REGULAR,   13.0f, fonts_.ui_reg);
        ok &= CreateTextFmt(ui,   DWRITE_FONT_WEIGHT_MEDIUM,    13.0f, fonts_.ui_med);
        ok &= CreateTextFmt(ui,   DWRITE_FONT_WEIGHT_SEMI_BOLD, 13.0f, fonts_.ui_bold);
        ok &= CreateTextFmt(ui,   DWRITE_FONT_WEIGHT_REGULAR,   11.5f, fonts_.ui_small);
        ok &= CreateTextFmt(ui,   DWRITE_FONT_WEIGHT_SEMI_BOLD, 10.5f, fonts_.ui_xs);
        ok &= CreateTextFmt(ui,   DWRITE_FONT_WEIGHT_SEMI_BOLD, 15.0f, fonts_.card_title);
        ok &= CreateTextFmt(ui,   DWRITE_FONT_WEIGHT_MEDIUM,    11.5f, fonts_.card_sub);
        ok &= CreateTextFmt(disp, DWRITE_FONT_WEIGHT_BOLD,      27.0f, fonts_.display_hero);
        ok &= CreateTextFmt(ui,   DWRITE_FONT_WEIGHT_BOLD,      21.0f, fonts_.display_big);
        ok &= CreateTextFmt(ui,   DWRITE_FONT_WEIGHT_SEMI_BOLD, 16.0f, fonts_.display_med);
        ok &= CreateTextFmt(ui,   DWRITE_FONT_WEIGHT_BOLD,      22.5f, fonts_.lyric_active);
        ok &= CreateTextFmt(ui,   DWRITE_FONT_WEIGHT_MEDIUM,    16.5f, fonts_.lyric_near);
        ok &= CreateTextFmt(ui,   DWRITE_FONT_WEIGHT_REGULAR,   15.0f, fonts_.lyric_far);
        ok &= CreateTextFmt(mono, DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.0f, fonts_.mono_reg);
        ok &= CreateTextFmt(mono, DWRITE_FONT_WEIGHT_REGULAR,   10.5f, fonts_.mono_small);
        ok &= CreateTextFmt(mono, DWRITE_FONT_WEIGHT_BOLD,      20.0f, fonts_.mono_big);
        return ok;
    }

    bool CreateDeviceResources() {
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        D3D_FEATURE_LEVEL levels[] = {
            D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
            D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0
        };
        D3D_FEATURE_LEVEL obtained{};
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                                       levels, 4, D3D11_SDK_VERSION,
                                       d3d_device_.GetAddressOf(), &obtained, d3d_ctx_.GetAddressOf());
        if (FAILED(hr)) {
            hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags,
                                   levels, 4, D3D11_SDK_VERSION,
                                   d3d_device_.GetAddressOf(), &obtained, d3d_ctx_.GetAddressOf());
            if (FAILED(hr)) return false;
            is_warp_ = true;
        } else {
            is_warp_ = false;
        }

        ComPtr<IDXGIDevice1> dxgi_dev;
        if (FAILED(d3d_device_->QueryInterface(__uuidof(IDXGIDevice1), reinterpret_cast<void**>(dxgi_dev.GetAddressOf()))))
            return false;
        dxgi_dev->SetMaximumFrameLatency(1);

        ComPtr<IDXGIAdapter> adapter;
        if (SUCCEEDED(dxgi_dev->GetAdapter(adapter.GetAddressOf()))) {
            DXGI_ADAPTER_DESC desc{};
            if (SUCCEEDED(adapter->GetDesc(&desc))) adapter_name_ = desc.Description;
        }

        ComPtr<IDXGIFactory2> dxgi_factory;
        if (!adapter || FAILED(adapter->GetParent(__uuidof(IDXGIFactory2), reinterpret_cast<void**>(dxgi_factory.GetAddressOf()))))
            return false;

        if (FAILED(d2d_factory_->CreateDevice(dxgi_dev.Get(), d2d_device_.GetAddressOf())))
            return false;
        if (FAILED(d2d_device_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, d2d_ctx_.GetAddressOf())))
            return false;

        d2d_ctx_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        d2d_ctx_->SetUnitMode(D2D1_UNIT_MODE_DIPS);
        d2d_ctx_->SetDpi(dpi_, dpi_);

        if (FAILED(d2d_ctx_->CreateSolidColorBrush(theme::TextPrimary, brush_.GetAddressOf())))
            return false;

        // Try DirectComposition + Flip-Model SwapChain first (zero-glitch smooth live resize!)
        DXGI_SWAP_CHAIN_DESC1 sc_desc{};
        sc_desc.Width = width_px_;
        sc_desc.Height = height_px_;
        sc_desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sc_desc.Stereo = FALSE;
        sc_desc.SampleDesc.Count = 1;
        sc_desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sc_desc.BufferCount = 2;
        sc_desc.Scaling = DXGI_SCALING_STRETCH;
        sc_desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        sc_desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

        bool dcomp_ok = false;
        if (SUCCEEDED(DCompositionCreateDevice(dxgi_dev.Get(), __uuidof(IDCompositionDevice),
                                               reinterpret_cast<void**>(dcomp_device_.GetAddressOf())))) {
            if (SUCCEEDED(dxgi_factory->CreateSwapChainForComposition(d3d_device_.Get(), &sc_desc, nullptr,
                                                                      swap_chain_.GetAddressOf()))) {
                if (SUCCEEDED(dcomp_device_->CreateTargetForHwnd(hwnd_, TRUE, dcomp_target_.GetAddressOf())) &&
                    SUCCEEDED(dcomp_device_->CreateVisual(dcomp_visual_.GetAddressOf())) &&
                    SUCCEEDED(dcomp_visual_->SetContent(swap_chain_.Get())) &&
                    SUCCEEDED(dcomp_target_->SetRoot(dcomp_visual_.Get())) &&
                    SUCCEEDED(dcomp_device_->Commit())) {
                    dcomp_ok = true;
                    dcomp_committed_ = true;
                }
            }
        }

        if (!dcomp_ok) {
            dcomp_visual_.Reset();
            dcomp_target_.Reset();
            dcomp_device_.Reset();
            swap_chain_.Reset();
            sc_desc.Scaling = DXGI_SCALING_NONE;
            sc_desc.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;
            if (FAILED(dxgi_factory->CreateSwapChainForHwnd(d3d_device_.Get(), hwnd_, &sc_desc,
                                                            nullptr, nullptr, swap_chain_.GetAddressOf()))) {
                return false;
            }
        }

        dxgi_factory->MakeWindowAssociation(hwnd_, DXGI_MWA_NO_ALT_ENTER);
        need_full_present_ = true;
        return BindBackBuffer();
    }

    bool BindBackBuffer() {
        ComPtr<IDXGISurface> back_surface;
        if (FAILED(swap_chain_->GetBuffer(0, __uuidof(IDXGISurface),
                                          reinterpret_cast<void**>(back_surface.GetAddressOf()))))
            return false;
        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
            dpi_, dpi_);
        if (FAILED(d2d_ctx_->CreateBitmapFromDxgiSurface(back_surface.Get(), &props,
                                                         target_bitmap_.GetAddressOf())))
            return false;
        d2d_ctx_->SetTarget(target_bitmap_.Get());
        return true;
    }

    void DiscardDeviceResources() {
        if (d2d_ctx_) d2d_ctx_->SetTarget(nullptr);
        target_bitmap_.Reset();
        brush_.Reset();
        dcomp_visual_.Reset();
        dcomp_target_.Reset();
        dcomp_device_.Reset();
        swap_chain_.Reset();
        d2d_ctx_.Reset();
        d2d_device_.Reset();
        d3d_ctx_.Reset();
        d3d_device_.Reset();
        dcomp_committed_ = false;
    }

    HWND hwnd_ = nullptr;
    float dpi_ = 96.0f;
    uint32_t width_px_ = 1280;
    uint32_t height_px_ = 850;
    uint64_t device_epoch_ = 1;
    bool need_full_present_ = true;
    bool dcomp_committed_ = false;
    bool is_warp_ = false;
    uint64_t present_count_ = 0;
    uint64_t present_vsync_count_ = 0;
    uint64_t present_nosync_count_ = 0;
    uint64_t present_stall_count_ = 0;
    uint64_t recreate_count_ = 0;
    double last_present_ms_ = 0.0;
    double max_present_ms_ = 0.0;
    double present_ms_sum_ = 0.0;
    HRESULT last_end_draw_hr_ = S_OK;
    HRESULT last_present_hr_ = S_OK;
    std::wstring adapter_name_;

    ComPtr<ID2D1Factory1> d2d_factory_;
    ComPtr<IDWriteFactory> dwrite_;
    ComPtr<IWICImagingFactory> wic_;
    ComPtr<ID3D11Device> d3d_device_;
    ComPtr<ID3D11DeviceContext> d3d_ctx_;
    ComPtr<ID2D1Device> d2d_device_;
    ComPtr<ID2D1DeviceContext> d2d_ctx_;
    ComPtr<IDXGISwapChain1> swap_chain_;
    ComPtr<ID2D1Bitmap1> target_bitmap_;
    ComPtr<ID2D1SolidColorBrush> brush_;
    ComPtr<IDCompositionDevice> dcomp_device_;
    ComPtr<IDCompositionTarget> dcomp_target_;
    ComPtr<IDCompositionVisual> dcomp_visual_;
    FontSet fonts_;
};

} // namespace aurallis

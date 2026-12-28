#pragma once

#include <d2d1_1.h>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>
#include "gpu_context.hpp"
#include "theme.hpp"

namespace aurallis {

// Per-region GPU offscreen texture cache + incremental layout/damage tracker.
// Key optimization:
//   - If a region's (width, height) did NOT change during window resize (only its x/y moved),
//     its cached ID2D1Bitmap1 stays valid and is simply GPU-blitted at the new position!
//   - If only dynamic regions (e.g. Spectrum OLED or Seek Bar) changed, static cards are NOT
//     re-rasterized at all, and only the dirty sub-rect is updated & passed to Present1!
struct CachedRegion {
    D2D1_RECT_F rect{};
    D2D1_RECT_F prev_rect{};
    uint32_t bmp_px_w = 0;
    uint32_t bmp_px_h = 0;
    uint64_t epoch = 0;
    float cached_dpi = 0.0f;
    bool visual_dirty = true;
    bool moved_or_resized = true;
    bool visible = false;
    ComPtr<ID2D1Bitmap1> cache_bmp;

    void MarkDirty() { visual_dirty = true; }

    // Update layout rectangle; only invalidates GPU cache if width/height or DPI changed!
    bool SetBounds(const D2D1_RECT_F& next_rect, float dpi, bool is_visible = true) {
        bool was_visible = visible;
        visible = is_visible;
        if (!visible) {
            moved_or_resized = was_visible;
            return moved_or_resized;
        }
        bool size_chg = theme::RectSizeChanged(rect, next_rect) || std::fabs(cached_dpi - dpi) > 0.5f;
        bool pos_chg = theme::RectMoved(rect, next_rect);
        prev_rect = rect;
        rect = next_rect;
        if (size_chg || !was_visible) {
            visual_dirty = true;
            moved_or_resized = true;
            return true;
        }
        if (pos_chg) {
            // Pure translation: GPU texture cache stays 100% valid — no re-rasterization!
            moved_or_resized = true;
            return true;
        }
        moved_or_resized = false;
        return false;
    }

    // Re-rasterize offscreen texture ONLY when dirty or size/device changed.
    // Returns true if GPU rasterization occurred this frame.
    bool EnsureRendered(GpuContext& gpu, const std::function<void(ID2D1DeviceContext*, float w, float h)>& draw_fn) {
        if (!visible) return false;
        float w_dip = theme::RectW(rect);
        float h_dip = theme::RectH(rect);
        if (w_dip < 1.0f || h_dip < 1.0f) return false;

        float scale = gpu.Scale();
        uint32_t need_w = std::max<uint32_t>(1, static_cast<uint32_t>(std::ceil(w_dip * scale)));
        uint32_t need_h = std::max<uint32_t>(1, static_cast<uint32_t>(std::ceil(h_dip * scale)));

        bool realloc = (!cache_bmp) || (epoch != gpu.DeviceEpoch()) ||
                       (bmp_px_w != need_w) || (bmp_px_h != need_h) ||
                       (std::fabs(cached_dpi - gpu.Dpi()) > 0.5f);

        if (!realloc && !visual_dirty) return false;

        if (realloc) {
            cache_bmp = gpu.CreateOffscreenTarget(need_w, need_h);
            bmp_px_w = need_w;
            bmp_px_h = need_h;
            epoch = gpu.DeviceEpoch();
            cached_dpi = gpu.Dpi();
        }
        if (!cache_bmp) return false;

        ID2D1DeviceContext* ctx = gpu.Ctx();
        ComPtr<ID2D1Image> prev_target;
        ctx->GetTarget(prev_target.GetAddressOf());
        D2D1_MATRIX_3X2_F prev_xform{};
        ctx->GetTransform(&prev_xform);

        ctx->SetTarget(cache_bmp.Get());
        ctx->SetTransform(D2D1::Matrix3x2F::Identity());
        ctx->BeginDraw();
        ctx->Clear(D2D1::ColorF(0, 0, 0, 0));
        draw_fn(ctx, w_dip, h_dip);
        HRESULT hr = ctx->EndDraw();

        ctx->SetTarget(prev_target.Get());
        ctx->SetTransform(prev_xform);
        if (SUCCEEDED(hr)) {
            visual_dirty = false;
            return true;
        }
        return false;
    }

    void BlitTo(ID2D1DeviceContext* ctx, float opacity = 1.0f, float offset_x = 0.0f, float offset_y = 0.0f) const {
        if (!visible || !cache_bmp) return;
        D2D1_RECT_F dst = D2D1::RectF(
            rect.left + offset_x,
            rect.top + offset_y,
            rect.right + offset_x,
            rect.bottom + offset_y);
        D2D1_RECT_F src = D2D1::RectF(0.0f, 0.0f, theme::RectW(rect), theme::RectH(rect));
        ctx->DrawBitmap(cache_bmp.Get(), dst, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, src);
    }

    void ClearCache() {
        cache_bmp.Reset();
        bmp_px_w = 0;
        bmp_px_h = 0;
        visual_dirty = true;
    }
};

// Tracks double-buffered DXGI dirty rectangles so Present1 only presents changed pixels
class DirtyTracker {
public:
    void MarkFull() { full_cur_ = true; }

    void AddRectDip(const D2D1_RECT_F& r, float scale, uint32_t max_w_px, uint32_t max_h_px) {
        if (full_cur_) return;
        RECT px{};
        px.left   = std::clamp<LONG>(static_cast<LONG>(std::floor(r.left * scale)) - 2, 0, static_cast<LONG>(max_w_px));
        px.top    = std::clamp<LONG>(static_cast<LONG>(std::floor(r.top * scale)) - 2, 0, static_cast<LONG>(max_h_px));
        px.right  = std::clamp<LONG>(static_cast<LONG>(std::ceil(r.right * scale)) + 2, 0, static_cast<LONG>(max_w_px));
        px.bottom = std::clamp<LONG>(static_cast<LONG>(std::ceil(r.bottom * scale)) + 2, 0, static_cast<LONG>(max_h_px));
        if (px.right > px.left && px.bottom > px.top) {
            cur_.push_back(px);
        }
    }

    bool IsEmpty() const { return !full_cur_ && cur_.empty(); }
    bool IsFull() const { return full_cur_ || full_prev_; }

    // For a 2-buffer DXGI Flip-Sequential swapchain, the current backbuffer needs both
    // the previous frame's dirty rects AND this frame's dirty rects painted.
    std::vector<RECT> BuildPaintRects() const {
        if (full_cur_ || full_prev_) return {};
        std::vector<RECT> out = cur_;
        out.insert(out.end(), prev_.begin(), prev_.end());
        return out;
    }

    const std::vector<RECT>& PresentRects() const { return cur_; }

    void AdvanceFrame() {
        prev_ = cur_;
        full_prev_ = full_cur_;
        cur_.clear();
        full_cur_ = false;
    }

private:
    std::vector<RECT> cur_;
    std::vector<RECT> prev_;
    bool full_cur_ = true;
    bool full_prev_ = true;
};

} // namespace aurallis

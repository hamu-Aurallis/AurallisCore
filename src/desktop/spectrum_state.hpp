#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <string>

namespace aurallis {

struct SpectrumFrame {
    double due_sec = 0.0;
    float vu_l = 0.0f;
    float vu_r = 0.0f;
    float db_l = -99.9f;
    float db_r = -99.9f;
    int ovr_mask = 0;
    std::array<float, 32> bands{};
};

// 32-band OLED spectrum + L/R VU ballistics with audio-delay sync, 2s peak hold, OVR clip indicator
class SpectrumState {
public:
    void Reset() {
        queue_.clear();
        target_bands_.fill(0.0f);
        disp_bands_.fill(0.0f);
        peak_bands_.fill(0.0f);
        peak_hold_.fill(0.0f);
        target_l_ = target_r_ = 0.0f;
        disp_l_ = disp_r_ = 0.0f;
        peak_l_ = peak_r_ = 0.0f;
        peak_hold_l_ = peak_hold_r_ = 0.0f;
        db_l_ = db_r_ = -99.9f;
        peak_db_l_ = peak_db_r_ = -99.9f;
        peak_db_hold_l_ = peak_db_hold_r_ = 0.0f;
        ovr_timer_l_ = ovr_timer_r_ = 0.0f;
        active_ = false;
    }

    void PushFrame(double now_sec, float l, float r, const std::array<float, 32>& b,
                   int delay_ms, float db_l, float db_r, int ovr_mask) {
        SpectrumFrame f;
        int d = delay_ms >= 0 ? std::clamp(delay_ms, 0, 25000) : sync_delay_ms_;
        f.due_sec = now_sec + d * 0.001;
        f.vu_l = std::clamp(l, 0.0f, 1.0f);
        f.vu_r = std::clamp(r, 0.0f, 1.0f);
        f.db_l = db_l;
        f.db_r = db_r;
        f.ovr_mask = ovr_mask;
        f.bands = b;
        queue_.push_back(f);
        while (queue_.size() > 1200) queue_.pop_front();
        active_ = true;
    }

    // Returns true if visual levels changed enough to warrant redraw
    bool Step(double now_sec, float dt_sec) {
        dt_sec = std::clamp(dt_sec, 0.001f, 0.10f);
        bool popped = false;
        while (!queue_.empty() && queue_.front().due_sec <= now_sec) {
            const auto& f = queue_.front();
            target_l_ = f.vu_l;
            target_r_ = f.vu_r;
            db_l_ = f.db_l;
            db_r_ = f.db_r;
            if (f.db_l >= peak_db_l_) { peak_db_l_ = f.db_l; peak_db_hold_l_ = 1.85f; }
            if (f.db_r >= peak_db_r_) { peak_db_r_ = f.db_r; peak_db_hold_r_ = 1.85f; }
            if (f.ovr_mask & 1) ovr_timer_l_ = 2.0f;
            if (f.ovr_mask & 2) ovr_timer_r_ = 2.0f;
            target_bands_ = f.bands;
            queue_.pop_front();
            popped = true;
        }
        if (!popped && queue_.empty() && !active_) {
            // Decay gently to zero
            target_l_ = target_r_ = 0.0f;
            db_l_ = db_r_ = -99.9f;
            target_bands_.fill(0.0f);
        }

        float rise = 1.0f - std::exp(-dt_sec * 34.0f);
        float fall = 1.0f - std::exp(-dt_sec * 9.5f);
        float vu_peak_fall = dt_sec * 0.42f;
        float spec_peak_fall = dt_sec * 0.78f;
        float delta = 0.0f;

        auto smooth_val = [&](float& disp, float target, float& peak, float& hold, float hold_dur, float pk_fall) {
            float prev = disp;
            float alpha = (target >= disp) ? rise : fall;
            disp += (target - disp) * alpha;
            if (disp < 0.002f && target < 0.002f) disp = 0.0f;
            if (disp >= peak) {
                peak = disp;
                hold = hold_dur;
            } else if (hold > 0.0f) {
                hold = std::max(0.0f, hold - dt_sec);
            } else {
                peak = std::max(disp, peak - pk_fall);
            }
            delta += std::fabs(disp - prev) + std::fabs(peak - disp) * 0.01f;
        };

        // L/R VU dB meter retains ~1.85s hold; 32-band spectrum uses snappier 0.65s hold
        smooth_val(disp_l_, target_l_, peak_l_, peak_hold_l_, 1.85f, vu_peak_fall);
        smooth_val(disp_r_, target_r_, peak_r_, peak_hold_r_, 1.85f, vu_peak_fall);
        for (size_t i = 0; i < 32; ++i) {
            smooth_val(disp_bands_[i], target_bands_[i], peak_bands_[i], peak_hold_[i], 0.65f, spec_peak_fall);
        }

        if (ovr_timer_l_ > 0.0f) { ovr_timer_l_ = std::max(0.0f, ovr_timer_l_ - dt_sec); delta += 0.05f; }
        if (ovr_timer_r_ > 0.0f) { ovr_timer_r_ = std::max(0.0f, ovr_timer_r_ - dt_sec); delta += 0.05f; }

        // Synchronize numeric dB peak-hold readout with L/R VU meter peak hold (1.85s hold + smooth fall)
        auto step_peak_db = [&](float cur_db, float& pk_db, float& hold) {
            if (cur_db >= pk_db) {
                pk_db = cur_db;
                hold = 1.85f;
            } else if (hold > 0.0f) {
                hold = std::max(0.0f, hold - dt_sec);
            } else if (pk_db > cur_db) {
                float prev = pk_db;
                pk_db = std::max(cur_db, pk_db - dt_sec * 24.0f);
                if (pk_db < -98.5f && cur_db <= -99.0f) pk_db = -99.9f;
                delta += std::fabs(pk_db - prev) * 0.005f;
            }
        };
        step_peak_db(db_l_, peak_db_l_, peak_db_hold_l_);
        step_peak_db(db_r_, peak_db_r_, peak_db_hold_r_);

        bool any_nonzero = (disp_l_ > 0.002f || disp_r_ > 0.002f || peak_l_ > 0.002f || peak_r_ > 0.002f ||
                            peak_db_l_ > -99.0f || peak_db_r_ > -99.0f);
        for (size_t i = 0; i < 32 && !any_nonzero; ++i) {
            if (disp_bands_[i] > 0.002f || peak_bands_[i] > 0.002f) any_nonzero = true;
        }
        return popped || any_nonzero || delta > 0.001f;
    }

    void SetSyncDelayMs(int ms) { sync_delay_ms_ = std::clamp(ms, 0, 25000); }
    void SetActive(bool a) { active_ = a; }

    const std::array<float, 32>& Bands() const { return disp_bands_; }
    const std::array<float, 32>& Peaks() const { return peak_bands_; }
    float VuL() const { return disp_l_; }
    float VuR() const { return disp_r_; }
    float PeakL() const { return peak_l_; }
    float PeakR() const { return peak_r_; }
    float DbL() const { return db_l_; }
    float DbR() const { return db_r_; }
    float PeakDbL() const { return peak_db_l_; }
    float PeakDbR() const { return peak_db_r_; }
    bool OvrL() const { return ovr_timer_l_ > 0.0f; }
    bool OvrR() const { return ovr_timer_r_ > 0.0f; }
    bool HasEnergy() const {
        if (disp_l_ > 0.002f || disp_r_ > 0.002f || !queue_.empty()) return true;
        for (float v : peak_bands_) if (v > 0.002f) return true;
        return false;
    }

private:
    int sync_delay_ms_ = 750;
    bool active_ = false;
    std::deque<SpectrumFrame> queue_;
    std::array<float, 32> target_bands_{};
    std::array<float, 32> disp_bands_{};
    std::array<float, 32> peak_bands_{};
    std::array<float, 32> peak_hold_{};
    float target_l_ = 0.0f, target_r_ = 0.0f;
    float disp_l_ = 0.0f, disp_r_ = 0.0f;
    float peak_l_ = 0.0f, peak_r_ = 0.0f;
    float peak_hold_l_ = 0.0f, peak_hold_r_ = 0.0f;
    float db_l_ = -99.9f, db_r_ = -99.9f;
    float peak_db_l_ = -99.9f, peak_db_r_ = -99.9f;
    float peak_db_hold_l_ = 0.0f, peak_db_hold_r_ = 0.0f;
    float ovr_timer_l_ = 0.0f, ovr_timer_r_ = 0.0f;
};

} // namespace aurallis

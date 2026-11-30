// Copyright (C) 2026 Isamu Sam (isamutheguitar)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <https://www.gnu.org/licenses/>.
// HarmDsp.cpp: v2.0.0 48kHz Native STFT + SIPL + 8-pt Blackman-Sinc + 32-band Formant
//              + 48kHz refined YIN Diatonic Harmonizer with Wet Tone EQ & Pre-Delay.
#include "HarmDsp.hpp"
#include <resona/math.h>

namespace {

constexpr float kTwoPi = 6.28318530717959f;
constexpr float kPi = 3.14159265358979f;
constexpr float kInvTwoPi = 1.0f / kTwoPi;
constexpr float kNoiseGatePower = 1.0e-6f;  // -60 dBFS
constexpr float kYinThreshold = 0.15f;

// 6 Diatonic scales (semitones from root):
//   0: Major, 1: Natural Minor, 2: Harmonic Minor, 3: Melodic Minor, 4: Dorian, 5: Mixolydian
constexpr int kScales[6][7] = {
    {0, 2, 4, 5, 7, 9, 11},  // 0: Major
    {0, 2, 3, 5, 7, 8, 10},  // 1: Natural Minor
    {0, 2, 3, 5, 7, 8, 11},  // 2: Harmonic Minor
    {0, 2, 3, 5, 7, 9, 11},  // 3: Melodic Minor
    {0, 2, 3, 5, 7, 9, 10},  // 4: Dorian
    {0, 2, 4, 5, 7, 9, 10},  // 5: Mixolydian
};

// Interval index (0..9) -> diatonic degree offset
constexpr int kDiatonicSteps[10] = {
    -7, -5, -4, -3, -2, 2, 3, 4, 5, 7
};

// 32 Bark-scaled perceptual bands covering ~70 Hz (bin 3) to ~13.1 kHz (bin 560) @ 48kHz / N=2048
constexpr uint16_t kClarityEdges[HarmDsp::kFormantBands + 1u] = {
    3,   5,   7,   9,   11,  14,  17,  21,  25,  30,  36,  43,
    51,  60,  70,  81,  94,  109, 126, 144, 164, 186, 210, 236,
    265, 296, 330, 366, 405, 446, 488, 524, 560
};

constexpr uint16_t kClarityCenters[HarmDsp::kFormantBands] = {
    4,   6,   8,   10,  12,  15,  19,  23,  27,  33,  39,  47,
    55,  65,  75,  87,  101, 117, 135, 154, 175, 198, 223, 250,
    280, 313, 348, 385, 425, 467, 506, 542
};

inline float absf(float x)
{
    return x < 0.0f ? -x : x;
}

inline float clampf(float x, float lo, float hi)
{
    if (!(x == x)) return lo;
    return x < lo ? lo : (x > hi ? hi : x);
}

inline int32_t clampi(int32_t x, int32_t lo, int32_t hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

inline int floor_div(int a, int b)
{
    int q = a / b;
    int r = a % b;
    if (r < 0) q -= 1;
    return q;
}

inline int pos_mod(int a, int b)
{
    int r = a % b;
    return r < 0 ? r + b : r;
}

inline float wrap_pi(float a) __attribute__((always_inline));
inline float wrap_pi(float a)
{
    const float k = static_cast<float>(static_cast<int32_t>(a * kInvTwoPi + (a >= 0.0f ? 0.5f : -0.5f)));
    return a - k * kTwoPi;
}

inline float fast_atan2f(float y, float x) __attribute__((always_inline));
inline float fast_atan2f(float y, float x)
{
    const float ax = absf(x);
    const float ay = absf(y);
    if (ax < 1e-12f && ay < 1e-12f) return 0.0f;
    const float mn = ax < ay ? ax : ay;
    const float mx = ax > ay ? ax : ay;
    const float a = mn / mx;
    const float s = a * a;
    float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) r = 1.57079637f - r;
    if (x < 0.0f) r = kPi - r;
    if (y < 0.0f) r = -r;
    return r;
}

inline float fast_hypot_l1(float re, float im)
{
    const float ar = absf(re);
    const float ai = absf(im);
    return (ar > ai) ? (ar + 0.414f * ai) : (ai + 0.414f * ar);
}

inline void lut_sincos(float angle_rad, const float *tc, const float *ts, uint32_t n_mask,
                       float &out_c, float &out_s)
{
    const float scaled = angle_rad * (static_cast<float>(n_mask + 1u) * kInvTwoPi);
    const int32_t ii = static_cast<int32_t>(scaled + (scaled >= 0.0f ? 0.5f : -0.5f));
    const uint32_t idx = static_cast<uint32_t>(ii) & n_mask;
    out_c = tc[idx];
    out_s = ts[idx];
}

static inline void radix4_stage_inlined(float *re, float *im, uint32_t len_c, uint32_t tw_n,
                                        const float *twid_cos, const float *twid_sin,
                                        uint32_t len, float inv_sign, bool inverse) __attribute__((always_inline));
static inline void radix4_stage_inlined(float *re, float *im, uint32_t len_c, uint32_t tw_n,
                                        const float *twid_cos, const float *twid_sin,
                                        uint32_t len, float inv_sign, bool inverse)
{
    const uint32_t q = len >> 2u;
    const uint32_t tw_step = tw_n / len;
    const uint32_t n_mask = tw_n - 1u;
    for (uint32_t i = 0u; i < len_c; i += len) {
        uint32_t idx1 = 0u;
        for (uint32_t j = 0u; j < q; ++j) {
            const uint32_t idx2 = (idx1 << 1u) & n_mask;
            const uint32_t idx3 = (idx1 + idx2) & n_mask;
            const float w1r = twid_cos[idx1], w1i = inv_sign * twid_sin[idx1];
            const float w2r = twid_cos[idx2], w2i = inv_sign * twid_sin[idx2];
            const float w3r = twid_cos[idx3], w3i = inv_sign * twid_sin[idx3];

            const uint32_t p0 = i + j;
            const uint32_t p1 = p0 + q;
            const uint32_t p2 = p1 + q;
            const uint32_t p3 = p2 + q;

            const float x0r = re[p0], x0i = im[p0];
            const float x1r = re[p1] * w1r - im[p1] * w1i;
            const float x1i = re[p1] * w1i + im[p1] * w1r;
            const float x2r = re[p2] * w2r - im[p2] * w2i;
            const float x2i = re[p2] * w2i + im[p2] * w2r;
            const float x3r = re[p3] * w3r - im[p3] * w3i;
            const float x3i = re[p3] * w3i + im[p3] * w3r;

            const float t0r = x0r + x2r, t0i = x0i + x2i;
            const float t1r = x0r - x2r, t1i = x0i - x2i;
            const float t2r = x1r + x3r, t2i = x1i + x3i;
            const float t3r = x1r - x3r, t3i = x1i - x3i;

            const float j3r = inverse ? -t3i : t3i;
            const float j3i = inverse ? t3r : -t3r;

            re[p0] = t0r + t2r; im[p0] = t0i + t2i;
            re[p1] = t1r + j3r; im[p1] = t1i + j3i;
            re[p2] = t0r - t2r; im[p2] = t0i - t2i;
            re[p3] = t1r - j3r; im[p3] = t1i - j3i;

            idx1 += tw_step;
        }
    }
}

static inline void smooth_band_env(float *env, uint32_t n)
{
    float tmp[HarmDsp::kFormantBands];
    for (int pass = 0; pass < 2; ++pass) {
        for (uint32_t b = 0u; b < n; ++b) {
            const float xm1 = env[b > 0u ? (b - 1u) : 0u];
            const float xp1 = env[(b + 1u < n) ? (b + 1u) : (n - 1u)];
            tmp[b] = 0.25f * xm1 + 0.50f * env[b] + 0.25f * xp1;
        }
        for (uint32_t b = 0u; b < n; ++b) env[b] = tmp[b];
    }
}

uint32_t find_local_min_in_range(const float *diff, uint32_t lo, uint32_t hi, float *out_val)
{
    if (lo < HarmDsp::kTauMin) lo = HarmDsp::kTauMin;
    if (hi > HarmDsp::kTauMax) hi = HarmDsp::kTauMax;
    if (lo > hi) lo = hi;
    uint32_t best = lo;
    float best_val = diff[lo];
    for (uint32_t t = lo + 1u; t <= hi; ++t) {
        if (diff[t] < best_val) {
            best_val = diff[t];
            best = t;
        }
    }
    *out_val = best_val;
    return best;
}

}  // namespace

void HarmDsp::init_tables()
{
    // 1) 48 kHz 35 Hz audio Butterworth HPF
    {
        const float w0 = kTwoPi * 35.0f / fs_;
        const float cs = resona_cosf(w0);
        const float sn = resona_sinf(w0);
        const float aq = sn / 1.41421356f;
        const float inv = 1.0f / (1.0f + aq);
        hpf_b0_ = (0.5f * (1.0f + cs)) * inv;
        hpf_b1_ = -(1.0f + cs) * inv;
        hpf_b2_ = hpf_b0_;
        hpf_a1_ = (-2.0f * cs) * inv;
        hpf_a2_ = (1.0f - aq) * inv;
    }

    // 2) YIN sidechain 75 Hz Butterworth HPF + 600 Hz Butterworth LPF
    {
        const float w0 = kTwoPi * 75.0f / fs_;
        const float cs = resona_cosf(w0);
        const float sn = resona_sinf(w0);
        const float aq = sn / 1.41421356f;
        const float inv = 1.0f / (1.0f + aq);
        yhp_b0_ = (0.5f * (1.0f + cs)) * inv;
        yhp_b1_ = -(1.0f + cs) * inv;
        yhp_b2_ = yhp_b0_;
        yhp_a1_ = (-2.0f * cs) * inv;
        yhp_a2_ = (1.0f - aq) * inv;
    }
    {
        const float w0 = kTwoPi * 600.0f / fs_;
        const float cs = resona_cosf(w0);
        const float sn = resona_sinf(w0);
        const float aq = sn / 1.41421356f;
        const float inv = 1.0f / (1.0f + aq);
        ylp_b0_ = (0.5f * (1.0f - cs)) * inv;
        ylp_b1_ = (1.0f - cs) * inv;
        ylp_b2_ = ylp_b0_;
        ylp_a1_ = (-2.0f * cs) * inv;
        ylp_a2_ = (1.0f - aq) * inv;
    }

    // 3) Full [0, 2*pi) cosine/sine LUT of length kN = 2048
    for (uint32_t k = 0u; k < kN; ++k) {
        const float ang = kTwoPi * static_cast<float>(k) / static_cast<float>(kN);
        twid_cos_[k] = resona_cosf(ang);
        twid_sin_[k] = resona_sinf(ang);
    }

    // 4) Palindromic Radix-4^5 bit-reversal for kHalfN = 1024
    for (uint32_t i = 0u; i < kHalfN; ++i) {
        uint32_t r = ((i >> 0u) & 3u) << 8u;
        r |= ((i >> 2u) & 3u) << 6u;
        r |= ((i >> 4u) & 3u) << 4u;
        r |= ((i >> 6u) & 3u) << 2u;
        r |= ((i >> 8u) & 3u);
        bitrev_[i] = static_cast<uint16_t>(r);
    }

    // 5) Asymmetric 48 kHz Analysis window wa[0..2047] (low-latency synthesis center nc = kN - kM/2)
    constexpr uint32_t kWaTail = kM / 2u;
    const uint32_t nc = kN - kWaTail;
    for (uint32_t n = 0u; n < kN; ++n) {
        if (n < nc) {
            const float u = static_cast<float>(n) / static_cast<float>(nc);
            wa_[n] = 0.5f * (1.0f - resona_cosf(kPi * u));
        } else {
            const float u = static_cast<float>(n - nc) / static_cast<float>(kWaTail);
            wa_[n] = 0.5f * (1.0f + resona_cosf(kPi * u));
        }
    }

    // 6) Right-aligned Hann synthesis window ws[0..kM-1] with exact per-phase COLA normalization
    for (uint32_t m = 0u; m < kM; ++m) {
        const float u = static_cast<float>(m + 1u) / static_cast<float>(kM + 1u);
        ws_[m] = 0.5f * (1.0f - resona_cosf(kTwoPi * u));
    }
    float colasum[kH];
    for (uint32_t r = 0u; r < kH; ++r) colasum[r] = 0.0f;
    for (uint32_t m = 0u; m < kM; ++m) {
        const uint32_t n_idx = (kN - kM) + m;
        colasum[m % kH] += wa_[n_idx] * ws_[m];
    }
    const float inv_halfn = 1.0f / static_cast<float>(kHalfN);
    for (uint32_t m = 0u; m < kM; ++m) {
        const float s = colasum[m % kH];
        if (s > 1e-6f) ws_[m] = (ws_[m] / s) * inv_halfn;
    }

    // 7) 8-point Blackman-Windowed Sinc LUT (129 x 8)
    for (uint32_t fi = 0u; fi <= kKernelLutN; ++fi) {
        const float f = static_cast<float>(fi) / static_cast<float>(kKernelLutN);
        float w[8];
        float wsum = 0.0f;
        for (int32_t j = 0; j < 8; ++j) {
            const float d = static_cast<float>(j - 3) - f;
            const float ad = absf(d);
            float kw = 0.0f;
            if (ad < 1e-5f) {
                kw = 1.0f;
            } else if (ad < 4.0f) {
                const float win = 0.42f + 0.50f * resona_cosf(kPi * d * 0.25f) + 0.08f * resona_cosf(kPi * d * 0.50f);
                kw = (resona_sinf(kPi * d) / (kPi * d)) * win;
            }
            w[j] = kw;
            wsum += kw;
        }
        const float inv_sum = (wsum > 1e-6f) ? (1.0f / wsum) : 1.0f;
        for (int32_t j = 0; j < 8; ++j) {
            kernel_lut_[fi][j] = w[j] * inv_sum;
        }
    }
}

void HarmDsp::update_mix_gains()
{
    const float m = clampf(mix_pct_, 0.0f, 100.0f);
    if (m <= 50.0f) {
        dry_gain_ = 1.0f;
        wet_gain_ = m * 0.02f;
    } else {
        dry_gain_ = (100.0f - m) * 0.02f;
        wet_gain_ = 1.0f;
    }
}

void HarmDsp::update_tone_eq()
{
    const float t = clampf(tone_pct_, -100.0f, 100.0f);
    if (absf(t) < 0.5f) {
        tone_active_ = false;
        // Unity bypass
        tone_b0_ = 1.0f; tone_b1_ = 0.0f; tone_b2_ = 0.0f; tone_a1_ = 0.0f; tone_a2_ = 0.0f;
        tone_lo_b0_ = 1.0f; tone_lo_b1_ = 0.0f; tone_lo_b2_ = 0.0f; tone_lo_a1_ = 0.0f; tone_lo_a2_ = 0.0f;
        return;
    }
    tone_active_ = true;

    if (t < 0.0f) {
        // Dark direction: smooth 2nd-order LPF sweeping 12000 Hz -> 1800 Hz + mild 180 Hz warmth
        const float u = -t * 0.01f;
        const float fc = 12000.0f * resona_exp2f(u * resona_log2f(1800.0f / 12000.0f));
        const float w0 = kTwoPi * fc / fs_;
        const float cs = resona_cosf(w0);
        const float sn = resona_sinf(w0);
        const float aq = sn / 1.41421356f;
        const float inv = 1.0f / (1.0f + aq);
        tone_b0_ = (0.5f * (1.0f - cs)) * inv;
        tone_b1_ = (1.0f - cs) * inv;
        tone_b2_ = tone_b0_;
        tone_a1_ = (-2.0f * cs) * inv;
        tone_a2_ = (1.0f - aq) * inv;

        // Slight warm low-shelf (+2.5 dB max at 220 Hz)
        const float gain_db = 2.5f * u;
        const float A = resona_exp2f(gain_db * (0.025f * 3.32192809f));
        const float wl = kTwoPi * 220.0f / fs_;
        const float csl = resona_cosf(wl);
        const float snl = resona_sinf(wl);
        const float al = snl * 0.70710678f;
        const float sqA = resona_sqrtf(A);
        const float a0_inv = 1.0f / ((A + 1.0f) + (A - 1.0f) * csl + 2.0f * sqA * al);
        tone_lo_b0_ = A * ((A + 1.0f) - (A - 1.0f) * csl + 2.0f * sqA * al) * a0_inv;
        tone_lo_b1_ = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * csl) * a0_inv;
        tone_lo_b2_ = A * ((A + 1.0f) - (A - 1.0f) * csl - 2.0f * sqA * al) * a0_inv;
        tone_lo_a1_ = -2.0f * ((A - 1.0f) + (A + 1.0f) * csl) * a0_inv;
        tone_lo_a2_ = ((A + 1.0f) + (A - 1.0f) * csl - 2.0f * sqA * al) * a0_inv;
    } else {
        // Bright direction: 2.2 kHz high-shelf (+6 dB max) + gentle 180 Hz low-shelf trim (-3 dB max)
        const float u = t * 0.01f;
        const float gain_db = 6.0f * u;
        const float A = resona_exp2f(gain_db * (0.025f * 3.32192809f));
        const float w0 = kTwoPi * 2200.0f / fs_;
        const float cs = resona_cosf(w0);
        const float sn = resona_sinf(w0);
        const float al = sn * 0.70710678f;
        const float sqA = resona_sqrtf(A);
        const float a0_inv = 1.0f / ((A + 1.0f) - (A - 1.0f) * cs + 2.0f * sqA * al);
        tone_b0_ = A * ((A + 1.0f) + (A - 1.0f) * cs + 2.0f * sqA * al) * a0_inv;
        tone_b1_ = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cs) * a0_inv;
        tone_b2_ = A * ((A + 1.0f) + (A - 1.0f) * cs - 2.0f * sqA * al) * a0_inv;
        tone_a1_ = 2.0f * ((A - 1.0f) - (A + 1.0f) * cs) * a0_inv;
        tone_a2_ = ((A + 1.0f) - (A - 1.0f) * cs - 2.0f * sqA * al) * a0_inv;

        const float gdb_lo = -3.0f * u;
        const float Al = resona_exp2f(gdb_lo * (0.025f * 3.32192809f));
        const float wl = kTwoPi * 180.0f / fs_;
        const float csl = resona_cosf(wl);
        const float snl = resona_sinf(wl);
        const float all = snl * 0.70710678f;
        const float sqAl = resona_sqrtf(Al);
        const float a0l_inv = 1.0f / ((Al + 1.0f) + (Al - 1.0f) * csl + 2.0f * sqAl * all);
        tone_lo_b0_ = Al * ((Al + 1.0f) - (Al - 1.0f) * csl + 2.0f * sqAl * all) * a0l_inv;
        tone_lo_b1_ = 2.0f * Al * ((Al - 1.0f) - (Al + 1.0f) * csl) * a0l_inv;
        tone_lo_b2_ = Al * ((Al + 1.0f) - (Al - 1.0f) * csl - 2.0f * sqAl * all) * a0l_inv;
        tone_lo_a1_ = -2.0f * ((Al - 1.0f) + (Al + 1.0f) * csl) * a0l_inv;
        tone_lo_a2_ = ((Al + 1.0f) + (Al - 1.0f) * csl - 2.0f * sqAl * all) * a0l_inv;
    }
}

void HarmDsp::init(float sample_rate)
{
    fs_ = (sample_rate > 8000.0f) ? sample_rate : 48000.0f;
    bypass_fade_step_ = 1.0f / (0.010f * fs_); // 10 ms fade

    bypassed_ = false;
    key_ = 0u;
    scale_ = 0u;
    interval_ = 4u;
    mix_pct_ = 50.0f;
    detune_ct_ = 0.0f;
    tone_pct_ = 0.0f;
    predelay_ms_ = 12.0f;
    formant_pct_ = 100.0f;

    predelay_samples_tgt_ = predelay_ms_ * 0.001f * fs_;
    update_mix_gains();
    init_tables();
    update_tone_eq();
    reset();
}

void HarmDsp::reset()
{
    bypass_fade_ = bypassed_ ? 0.0f : 1.0f;
    target_ratio_ = 1.25992105f;
    smooth_ratio_ = target_ratio_;
    predelay_samples_sm_ = predelay_samples_tgt_;

    hpf_z1_ = hpf_z2_ = 0.0f;
    yhp_z1_ = yhp_z2_ = 0.0f;
    ylp_z1_ = ylp_z2_ = 0.0f;
    tone_z1_ = tone_z2_ = 0.0f;
    tone_lo_z1_ = tone_lo_z2_ = 0.0f;

    for (uint32_t i = 0u; i < kYinBufSize; ++i) yin_buf_[i] = 0.0f;
    for (uint32_t i = 0u; i < kYinRawSize; ++i) yin_raw_buf_[i] = 0.0f;
    for (uint32_t i = 0u; i <= kTauMax; ++i) yin_diff_[i] = 0.0f;
    yin_diff_[0] = 1.0f;
    yin_write_ = 0u;
    yin_raw_write_ = 0u;
    yin_snap_write_ = 0u;
    yin_ds_cnt_ = 0u;
    yin_ds_acc_ = 0.0f;
    yin_tau_ = 1u;
    yin_finish_pending_ = false;
    block_energy_ = 0.0f;
    energy_cnt_ = 0u;
    yin_running_sum_ = 0.0f;
    env_fast_ = 0.0f;
    env_slow_ = 0.0f;
    attack_hold_ = 0u;
    last_period48_ = 0.0f;
    cand_period48_ = 0.0f;
    cand_count_ = 0u;
    locked_midi_ = 60;
    has_locked_midi_ = false;

    for (uint32_t i = 0u; i < kN; ++i) in_ring_[i] = 0.0f;
    in_wr_ = 0u;
    for (uint32_t i = 0u; i < kOlaCap; ++i) ola_ring_[i] = 0.0f;
    ola_rd_ = (kOlaCap - (kM - 1u)) & (kOlaCap - 1u);
    hop_cnt_ = 0u;

    for (uint32_t b = 0u; b < 2u; ++b) {
        for (uint32_t k = 0u; k < kHistLen; ++k) {
            spec_buf_re_[b][k] = 0.0f;
            spec_buf_im_[b][k] = 0.0f;
        }
        for (uint32_t k = 0u; k < kSpecMax + 4u; ++k) {
            mag_buf_[b][k] = 0.0f;
        }
    }
    for (uint32_t k = 0u; k < kHalfN; ++k) {
        out_re_[k] = 0.0f;
        out_im_[k] = 0.0f;
    }
    for (uint32_t k = 0u; k < kSpecMax + 4u; ++k) synth_angle_[k] = 0.0f;
    hist_idx_ = 0u;

    for (uint32_t b = 0u; b < kFormantBands; ++b) formant_gain_sm_[b] = 1.0f;
    prev_hf_flux_ = 0.0f;
    prev_total_mag_ = 0.0f;
    transient_hold_ = 0u;
    onset_cooldown_ = 0u;
    stage_max_mag_ = 0.0f;
    stage_in_transient_ = false;
    stage_onset_trig_ = false;
    stage_klim_ = kSpecMax;
    stage_n_peaks_ = 0u;

    for (uint32_t i = 0u; i < kPreDelaySize; ++i) wet_delay_buf_[i] = 0.0f;
    wet_delay_wr_ = 0u;
}

void HarmDsp::set_param(uint32_t index, float value)
{
    switch (index) {
        case P_BYPASS:
            bypassed_ = (value >= 0.5f);
            break;
        case P_KEY:
            key_ = static_cast<uint32_t>(clampi(static_cast<int32_t>(clampf(value, 0.0f, 11.0f) + 0.5f), 0, 11));
            break;
        case P_SCALE:
            scale_ = static_cast<uint32_t>(clampi(static_cast<int32_t>(clampf(value, 1.0f, 6.0f) + 0.5f), 1, 6) - 1);
            break;
        case P_INTERVAL:
            interval_ = static_cast<uint32_t>(clampi(static_cast<int32_t>(clampf(value, 0.0f, 9.0f) + 0.5f), 0, 9));
            break;
        case P_MIX:
            mix_pct_ = clampf(value, 0.0f, 100.0f);
            update_mix_gains();
            break;
        case P_DETUNE:
            detune_ct_ = clampf(value, -20.0f, 20.0f);
            break;
        case P_TONE:
            tone_pct_ = clampf(value, -100.0f, 100.0f);
            update_tone_eq();
            break;
        case P_PREDELAY:
            predelay_ms_ = clampf(value, 0.0f, 60.0f);
            predelay_samples_tgt_ = predelay_ms_ * 0.001f * fs_;
            break;
        case P_FORMANT:
            formant_pct_ = clampf(value, 0.0f, 100.0f);
            break;
        default:
            break;
    }
}

float HarmDsp::compute_target_ratio(float midi_f)
{
    // MIDI note boundary hysteresis (+/- 18 cents beyond semitone edge = +/- 0.68 semitones)
    const int32_t nearest = static_cast<int32_t>(midi_f + (midi_f >= 0.0f ? 0.5f : -0.5f));
    if (!has_locked_midi_) {
        locked_midi_ = nearest;
        has_locked_midi_ = true;
    } else if (absf(midi_f - static_cast<float>(locked_midi_)) > 0.68f) {
        locked_midi_ = nearest;
    }

    const uint32_t iv = interval_ < 10u ? interval_ : 4u;
    const uint32_t sc = scale_ < 6u ? scale_ : 0u;
    const int *scale_notes = kScales[sc];
    const int key = static_cast<int>(key_ < 12u ? key_ : 0u);
    const int midi_in = static_cast<int>(locked_midi_);
    const int diff = midi_in - key;
    const int oct = floor_div(diff, 12);
    const int rel = pos_mod(diff, 12);

    // Snap to nearest scale degree
    int best_deg = 0;
    int best_dist = 99;
    for (int i = 0; i < 7; ++i) {
        int dist = rel - scale_notes[i];
        if (dist < 0) dist = -dist;
        if (dist < best_dist) {
            best_dist = dist;
            best_deg = i;
        }
    }

    const int target_deg = best_deg + kDiatonicSteps[iv];
    const int target_oct = oct + floor_div(target_deg, 7);
    const int wrapped_deg = pos_mod(target_deg, 7);
    const int midi_harm = key + target_oct * 12 + scale_notes[wrapped_deg];

    // Continuous bend tracking: the input waveform already carries fractional bend (midi_f - midi_in).
    // Keeping exact diatonic semitone offset around locked_midi_ lets vibrato & bends glide smoothly,
    // while +/-18ct hysteresis + 12ms ratio slew avoids chattering or abrupt jumps across scale degrees!
    const float shift_semitones = static_cast<float>(midi_harm - midi_in) + (detune_ct_ * 0.01f);
    return clampf(resona_exp2f(shift_semitones / 12.0f), 0.25f, 4.0f);
}

void HarmDsp::finish_yin_and_update_ratio()
{
    uint32_t best_tau16 = 0u;
    float min_val = 1.0e9f;
    uint32_t min_tau = kTauMin;

    for (uint32_t tau = kTauMin; tau < kTauMax; ++tau) {
        const float val = yin_diff_[tau];
        if (val < min_val) {
            min_val = val;
            min_tau = tau;
        }
        if (val < kYinThreshold) {
            while (tau + 1u < kTauMax && yin_diff_[tau + 1u] < yin_diff_[tau]) {
                ++tau;
            }
            best_tau16 = tau;
            break;
        }
    }

    if (best_tau16 == 0u) {
        if (min_val < 0.22f && last_period48_ > 0.0f) {
            const float r = (static_cast<float>(min_tau) * 3.0f) / last_period48_;
            if (r >= 0.78f && r <= 1.28f) {
                best_tau16 = min_tau;
            } else {
                return;
            }
        } else {
            return;
        }
    }

    // Octave-error guard 1: 2*tau / 3*tau check
    if (yin_diff_[best_tau16] >= 0.025f) {
        if (best_tau16 * 2u <= kTauMax) {
            const uint32_t d_lo = best_tau16 * 2u > 2u ? best_tau16 * 2u - 2u : kTauMin;
            const uint32_t d_hi = best_tau16 * 2u + 2u;
            float val_2x = 1.0f;
            const uint32_t tau_2x = find_local_min_in_range(yin_diff_, d_lo, d_hi, &val_2x);
            if (val_2x < 0.12f && val_2x < yin_diff_[best_tau16] * 0.65f) {
                best_tau16 = tau_2x;
            }
        }
        if (best_tau16 * 3u <= kTauMax) {
            const uint32_t d_lo = best_tau16 * 3u > 2u ? best_tau16 * 3u - 2u : kTauMin;
            const uint32_t d_hi = best_tau16 * 3u + 2u;
            float val_3x = 1.0f;
            const uint32_t tau_3x = find_local_min_in_range(yin_diff_, d_lo, d_hi, &val_3x);
            if (val_3x < 0.12f && val_3x < yin_diff_[best_tau16] * 0.65f) {
                best_tau16 = tau_3x;
            }
        }
    }

    // Octave-error guard 2: Prevent half/double jump during sustain
    if (last_period48_ > 0.0f) {
        const float ratio = (static_cast<float>(best_tau16) * 3.0f) / last_period48_;
        if ((ratio > 0.44f && ratio < 0.58f) || ratio > 1.75f) {
            const uint32_t lp16 = static_cast<uint32_t>(last_period48_ * (1.0f / 3.0f) + 0.5f);
            const uint32_t p_lo = static_cast<uint32_t>(static_cast<float>(lp16) * 0.88f);
            const uint32_t p_hi = static_cast<uint32_t>(static_cast<float>(lp16) * 1.12f);
            float val_prev = 1.0f;
            const uint32_t tau_prev = find_local_min_in_range(yin_diff_, p_lo, p_hi, &val_prev);
            if (val_prev < 0.18f && (ratio > 1.75f || yin_diff_[best_tau16] > val_prev * 0.60f)) {
                best_tau16 = tau_prev;
            }
        }
    }

    // 48 kHz Sub-sample Fine Refinement (+/- 2 samples at 48 kHz around 3 * best_tau16)
    const int32_t center48 = clampi(static_cast<int32_t>(best_tau16 * 3u), 36, 592);
    const int32_t fine_lo = center48 - 2;
    static constexpr uint32_t kFineWin = 128u;
    const uint32_t raw_mask = kYinRawSize - 1u;
    float fine_err[5];

    for (int32_t idx = 0; idx < 5; ++idx) {
        const uint32_t tau48 = static_cast<uint32_t>(fine_lo + idx);
        float err = 0.0f;
        uint32_t p0 = (yin_raw_write_ - 1u - tau48) & raw_mask;
        uint32_t p1 = (yin_raw_write_ - 1u) & raw_mask;
        for (uint32_t j = 0u; j < kFineWin; ++j) {
            const float d = yin_raw_buf_[p0] - yin_raw_buf_[p1];
            err += d * d;
            p0 = (p0 - 1u) & raw_mask;
            p1 = (p1 - 1u) & raw_mask;
        }
        fine_err[idx] = err;
    }

    int32_t min_i = 0;
    for (int32_t idx = 1; idx < 5; ++idx) {
        if (fine_err[idx] < fine_err[min_i]) min_i = idx;
    }

    float tau48_est = static_cast<float>(fine_lo + min_i);
    if (min_i > 0 && min_i < 4) {
        const float y0 = fine_err[min_i - 1];
        const float y1 = fine_err[min_i];
        const float y2 = fine_err[min_i + 1];
        const float denom = 2.0f * (y0 - 2.0f * y1 + y2);
        if (absf(denom) > 1e-12f) {
            tau48_est += clampf((y0 - y2) / denom, -0.5f, 0.5f);
        }
    }

    if (tau48_est < 32.0f || tau48_est > 600.0f) return;

    // 2-cycle confirm for large discrete note jumps (> 25%)
    if (last_period48_ > 0.0f) {
        const float rel = tau48_est / last_period48_;
        if (rel < 0.80f || rel > 1.25f) {
            const float cand_rel = (cand_period48_ > 0.0f) ? (tau48_est / cand_period48_) : 0.0f;
            if (cand_count_ >= 1u && cand_rel >= 0.85f && cand_rel <= 1.18f) {
                cand_count_ = 0u;
            } else {
                cand_period48_ = tau48_est;
                cand_count_ = 1u;
                return;
            }
        } else {
            cand_count_ = 0u;
        }
    }

    last_period48_ = tau48_est;
    const float f0 = fs_ / tau48_est;
    const float midi_f = 69.0f + 12.0f * resona_log2f(f0 / 440.0f);
    target_ratio_ = compute_target_ratio(midi_f);
}

void HarmDsp::step_yin_incremental()
{
    if (env_fast_ < 2.0e-7f && last_period48_ <= 0.0f) {
        // Silence gate: skip CMNDF calculation completely when input is idle
        yin_tau_ = 1u;
        yin_finish_pending_ = false;
        block_energy_ = 0.0f;
        energy_cnt_ = 0u;
        return;
    }

    if (yin_tau_ <= kTauMax) {
        const uint32_t W = kYinWindow;
        const uint32_t mask = kYinBufSize - 1u;
        const uint32_t tau = yin_tau_++;
        if (tau == 1u) {
            yin_snap_write_ = yin_write_;
            yin_running_sum_ = 0.0f;
        }
        const uint32_t w_base = yin_snap_write_;
        float sum = 0.0f;
        for (uint32_t j = 0u; j < W; ++j) {
            const float x0 = yin_buf_[(w_base - 1u - j) & mask];
            const float x1 = yin_buf_[(w_base - 1u - j - tau) & mask];
            const float diff = x0 - x1;
            sum += diff * diff;
        }
        yin_running_sum_ += sum;
        yin_diff_[tau] = (yin_running_sum_ > 1e-12f) ? (sum * (static_cast<float>(tau) / yin_running_sum_)) : 1.0f;
    } else {
        const float mean_power = (energy_cnt_ > 0u) ? (block_energy_ / static_cast<float>(energy_cnt_)) : 0.0f;
        block_energy_ = 0.0f;
        energy_cnt_ = 0u;
        yin_tau_ = 1u;
        if (mean_power <= kNoiseGatePower) {
            last_period48_ = 0.0f;
            cand_count_ = 0u;
            has_locked_midi_ = false;
            yin_finish_pending_ = false;
        } else if (attack_hold_ == 0u) {
            // Defer pitch peak search to non-STFT midpoint samples (hop_cnt == 32 or 96)
            yin_finish_pending_ = true;
        }
    }
}

void HarmDsp::fft_1024_r4(float *re, float *im, bool inverse) const
{
    const float inv_sign = inverse ? 1.0f : -1.0f;
    radix4_stage_inlined(re, im, kHalfN, kN, twid_cos_, twid_sin_, 4u,    inv_sign, inverse);
    radix4_stage_inlined(re, im, kHalfN, kN, twid_cos_, twid_sin_, 16u,   inv_sign, inverse);
    radix4_stage_inlined(re, im, kHalfN, kN, twid_cos_, twid_sin_, 64u,   inv_sign, inverse);
    radix4_stage_inlined(re, im, kHalfN, kN, twid_cos_, twid_sin_, 256u,  inv_sign, inverse);
    radix4_stage_inlined(re, im, kHalfN, kN, twid_cos_, twid_sin_, 1024u, inv_sign, inverse);
}

void HarmDsp::run_stft_stage0()
{
    constexpr uint32_t kWaTail = kM / 2u;
    const uint32_t nc = kN - kWaTail;
    const uint32_t mask = kN - 1u;

    hist_idx_ ^= 1u;
    const uint32_t cur = hist_idx_;
    const uint32_t prv = hist_idx_ ^ 1u;
    float *spec_re = spec_buf_re_[cur];
    float *spec_im = spec_buf_im_[cur];
    const float *prev_spec_re = spec_buf_re_[prv];
    const float *prev_spec_im = spec_buf_im_[prv];
    float *mag = mag_buf_[cur];
    const float *prev_mag = mag_buf_[prv];

    for (uint32_t r = 0u; r < kHalfN; ++r) {
        const uint32_t br2 = 2u * bitrev_[r];
        const uint32_t n0 = (br2 + nc) & mask;
        const uint32_t n1 = (n0 + 1u) & mask;
        out_re_[r] = in_ring_[(in_wr_ + n0) & mask] * wa_[n0];
        out_im_[r] = in_ring_[(in_wr_ + n1) & mask] * wa_[n1];
    }

    fft_1024_r4(out_re_, out_im_, false);

    // Unpack 2048-pt Real FFT spectrum into [0..kHistLen-1]
    {
        const uint32_t mid = kHalfN >> 1u;
        const float z0r = out_re_[0], z0i = out_im_[0];
        spec_re[0] = z0r + z0i;
        spec_im[0] = 0.0f;
        spec_re[mid] = out_re_[mid];
        spec_im[mid] = -out_im_[mid];

        for (uint32_t k = 1u; k < mid; ++k) {
            const uint32_t nk = kHalfN - k;
            const float ar = out_re_[k], ai = out_im_[k];
            const float br = out_re_[nk], bi = -out_im_[nk];
            const float er = 0.5f * (ar + br);
            const float ei = 0.5f * (ai + bi);
            const float or_ = 0.5f * (ai - bi);
            const float oi  = 0.5f * (br - ar);

            const float wc = twid_cos_[k];
            const float ws_ = -twid_sin_[k];
            const float tr = wc * or_ - ws_ * oi;
            const float ti = wc * oi  + ws_ * or_;

            spec_re[k] = er + tr;
            spec_im[k] = ei + ti;
            if (nk < kHistLen) {
                spec_re[nk] = er - tr;
                spec_im[nk] = -ei + ti;
            }
        }
    }

    const uint32_t k_lim = kSpecMax;
    float max_mag = 0.0f;
    float hf_flux = 0.0f;
    float hf_mag_sum = 0.0f;
    float total_mag = 0.0f;

    mag[0] = 0.0f;
    mag[1] = 0.0f;
    for (uint32_t k = 2u; k <= k_lim + 2u; ++k) {
        const float m = fast_hypot_l1(spec_re[k], spec_im[k]);
        mag[k] = m;
        total_mag += m;
        if (m > max_mag) max_mag = m;
        if (k >= 32u) {
            hf_mag_sum += m;
            const float diff = m - prev_mag[k];
            if (diff > 0.0f) hf_flux += diff;
        }
    }

    // Transient / onset detection for HF phase reset
    bool onset_trig = false;
    if (onset_cooldown_ > 0u) --onset_cooldown_;
    if (onset_cooldown_ == 0u &&
        total_mag > prev_total_mag_ * 1.12f &&
        hf_flux > 2.60f * prev_hf_flux_ && hf_flux > 0.25f * hf_mag_sum &&
        hf_flux > 2.0f && max_mag > 0.35f) {
        onset_trig = true;
        transient_hold_ = 2u;
        onset_cooldown_ = 12u;
    }
    prev_hf_flux_ += (hf_flux - prev_hf_flux_) * 0.16f;
    prev_total_mag_ += (total_mag - prev_total_mag_) * 0.25f;
    const bool in_transient = (transient_hold_ > 0u);
    if (transient_hold_ > 0u) --transient_hold_;

    uint32_t n_peaks = 0u;
    const float rel_floor = max_mag * 2e-3f;
    const float peak_floor = (rel_floor > 2e-3f) ? rel_floor : 2e-3f;
    for (uint32_t k = 2u; k < k_lim; ++k) {
        const float m = mag[k];
        if (m > peak_floor && m >= mag[k - 1u] && m >= mag[k + 1u]) {
            if (n_peaks < kMaxPeaks) stage_peaks_[n_peaks++] = static_cast<uint16_t>(k);
        }
    }

    if (n_peaks == 0u || max_mag <= 1e-4f) {
        for (uint32_t k = 0u; k <= k_lim + 2u; ++k) synth_angle_[k] = 0.0f;
    }

    stage_n_peaks_ = n_peaks;
    stage_max_mag_ = max_mag;
    stage_in_transient_ = in_transient;
    stage_onset_trig_ = onset_trig;
    stage_klim_ = k_lim;
}

void HarmDsp::run_stft_stage1()
{
    const uint32_t n_peaks = stage_n_peaks_;
    const float max_mag = stage_max_mag_;
    if (n_peaks == 0u || max_mag <= 1e-4f) {
        return;
    }

    const uint32_t cur = hist_idx_;
    const uint32_t prv = hist_idx_ ^ 1u;
    const float *spec_re = spec_buf_re_[cur];
    const float *spec_im = spec_buf_im_[cur];
    const float *prev_spec_re = spec_buf_re_[prv];
    const float *prev_spec_im = spec_buf_im_[prv];
    const float *mag = mag_buf_[cur];
    const float alpha = smooth_ratio_;
    const uint32_t k_lim = stage_klim_;
    const bool onset_trig = stage_onset_trig_;

    const float nom_scale = kTwoPi * static_cast<float>(kH) / static_cast<float>(kN);
    uint32_t prev_b_end = 2u;
    float next_psi[kMaxPeaks];
    float next_rot_ang[kMaxPeaks];

    for (uint32_t pi = 0u; pi < n_peaks; ++pi) {
        const uint32_t p = stage_peaks_[pi];
        uint32_t b_end = k_lim;
        if (pi + 1u < n_peaks) {
            const uint32_t p_next = stage_peaks_[pi + 1u];
            uint32_t vmin_idx = (p + p_next) >> 1u;
            float vmin = mag[vmin_idx];
            for (uint32_t r = p + 1u; r < p_next; ++r) {
                if (mag[r] < vmin) {
                    vmin = mag[r];
                    vmin_idx = r;
                }
            }
            b_end = vmin_idx + 1u;
        }
        uint32_t roi_s = prev_b_end;
        uint32_t roi_e = b_end;
        prev_b_end = b_end;

        const float ml = mag[p - 1u], mc = mag[p], mr = mag[p + 1u];
        const float denom = ml - 2.0f * mc + mr;
        const float delta_p = (absf(denom) > 1e-6f) ? clampf(0.5f * (ml - mr) / denom, -0.5f, 0.5f) : 0.0f;
        const float k_exact = static_cast<float>(p) + delta_p;

        if (pi > 0u && (p - stage_peaks_[pi - 1u]) <= 7u) {
            if (p > 1u && roi_s < p - 1u) roi_s = p - 1u;
        }
        if (pi + 1u < n_peaks && (stage_peaks_[pi + 1u] - p) <= 7u) {
            if (roi_e > p + 2u) roi_e = p + 2u;
        }
        stage_roi_s_[pi] = static_cast<uint16_t>(roi_s);
        stage_roi_e_[pi] = static_cast<uint16_t>(roi_e);

        const float cur_re = spec_re[p];
        const float cur_im = spec_im[p];
        const float pr = prev_spec_re[p];
        const float pii = prev_spec_im[p];
        const float zr = cur_re * pr + cur_im * pii;
        const float zi = cur_im * pr - cur_re * pii;

        const float nom_p = k_exact * nom_scale;
        const float dphi = fast_atan2f(zi, zr);
        const float dev = wrap_pi(dphi - nom_p);
        const float true_adv = nom_p + dev;

        const float theta_cur = fast_atan2f(cur_im, cur_re);
        float psi = wrap_pi(synth_angle_[p] + alpha * true_adv);
        if (onset_trig && p >= 32u) {
            psi = wrap_pi(psi + 0.65f * wrap_pi(theta_cur - psi));
        }

        const float rot_ang = wrap_pi(psi - theta_cur);
        next_psi[pi] = psi;
        next_rot_ang[pi] = rot_ang;
        lut_sincos(rot_ang, twid_cos_, twid_sin_, kN - 1u, stage_rot_re_[pi], stage_rot_im_[pi]);
    }

    for (uint32_t pi = 0u; pi < n_peaks; ++pi) {
        const uint32_t p = stage_peaks_[pi];
        const float rot_ang = next_rot_ang[pi];
        const uint32_t roi_s = stage_roi_s_[pi];
        const uint32_t roi_e = stage_roi_e_[pi];

        synth_angle_[p] = next_psi[pi];
        if (p >= 4u && p - 2u >= roi_s) {
            synth_angle_[p - 2u] = wrap_pi(fast_atan2f(spec_im[p - 2u], spec_re[p - 2u]) + rot_ang);
        }
        if (p > 2u && p - 1u >= roi_s) {
            synth_angle_[p - 1u] = wrap_pi(fast_atan2f(spec_im[p - 1u], spec_re[p - 1u]) + rot_ang);
        }
        if (p + 1u < roi_e) {
            synth_angle_[p + 1u] = wrap_pi(fast_atan2f(spec_im[p + 1u], spec_re[p + 1u]) + rot_ang);
        }
        if (p + 2u < roi_e) {
            synth_angle_[p + 2u] = wrap_pi(fast_atan2f(spec_im[p + 2u], spec_re[p + 2u]) + rot_ang);
        }
    }

    for (uint32_t k = 0u; k < kHalfN; ++k) {
        out_re_[k] = 0.0f;
        out_im_[k] = 0.0f;
    }

    // Continuous 8-pt Blackman-Sinc scatter with strict Nyquist upshift anti-alias guard
    const float rel_skip = max_mag * 2e-5f;
    const float bin_skip = (rel_skip > 5e-4f) ? rel_skip : 5e-4f;
    const float lut_scale = static_cast<float>(kKernelLutN);
    const int32_t max_dst = static_cast<int32_t>(kHalfN) - 6;

    for (uint32_t pi = 0u; pi < n_peaks; ++pi) {
        const uint32_t roi_s = stage_roi_s_[pi];
        const uint32_t roi_e = stage_roi_e_[pi];
        const float rot_re = stage_rot_re_[pi];
        const float rot_im = stage_rot_im_[pi];

        for (uint32_t k = roi_s; k < roi_e; ++k) {
            if (mag[k] < bin_skip) continue;

            const float kf = static_cast<float>(k) * alpha;
            const int32_t m0 = static_cast<int32_t>(kf);
            if (m0 > max_dst) break;  // Prevent upshift aliasing past Nyquist

            const float yr = spec_re[k] * rot_re - spec_im[k] * rot_im;
            const float yi = spec_re[k] * rot_im + spec_im[k] * rot_re;

            const float f = kf - static_cast<float>(m0);
            uint32_t kidx = static_cast<uint32_t>(f * lut_scale + 0.5f);
            if (kidx > kKernelLutN) kidx = kKernelLutN;
            const float *w = kernel_lut_[kidx];

            if (m0 >= 5) {
                out_re_[m0 - 3] += yr * w[0]; out_im_[m0 - 3] += yi * w[0];
                out_re_[m0 - 2] += yr * w[1]; out_im_[m0 - 2] += yi * w[1];
                out_re_[m0 - 1] += yr * w[2]; out_im_[m0 - 1] += yi * w[2];
                out_re_[m0]     += yr * w[3]; out_im_[m0]     += yi * w[3];
                out_re_[m0 + 1] += yr * w[4]; out_im_[m0 + 1] += yi * w[4];
                out_re_[m0 + 2] += yr * w[5]; out_im_[m0 + 2] += yi * w[5];
                out_re_[m0 + 3] += yr * w[6]; out_im_[m0 + 3] += yi * w[6];
                out_re_[m0 + 4] += yr * w[7]; out_im_[m0 + 4] += yi * w[7];
            } else {
                for (int32_t j = 0; j < 8; ++j) {
                    const int32_t dst_b = m0 + (j - 3);
                    if (dst_b >= 2 && dst_b < static_cast<int32_t>(kHalfN) - 1) {
                        out_re_[dst_b] += yr * w[j];
                        out_im_[dst_b] += yi * w[j];
                    }
                }
            }
        }
    }
}

void HarmDsp::run_stft_stage2()
{
    if (stage_n_peaks_ == 0u || stage_max_mag_ <= 1e-4f) {
        return;
    }

    constexpr uint32_t kWaTail = kM / 2u;
    const uint32_t mask = kN - 1u;
    const uint32_t cur = hist_idx_;
    const float *spec_re = spec_buf_re_[cur];
    const float *spec_im = spec_buf_im_[cur];
    const float *mag = mag_buf_[cur];
    const float formant_amt = formant_pct_ * 0.01f;
    const float max_mag = stage_max_mag_;
    const bool in_transient = stage_in_transient_;
    const uint32_t k_lim = stage_klim_;

    // Continuous 32-band Formant Preservation (FORMANT 0..100%)
    if (formant_amt > 0.01f && max_mag > 1e-4f) {
        float env_in[kFormantBands];
        float env_out[kFormantBands];
        for (uint32_t b = 0u; b < kFormantBands; ++b) {
            const uint32_t b0 = kClarityEdges[b];
            const uint32_t b1 = kClarityEdges[b + 1u];
            float isum = 0.0f, osum = 0.0f;
            for (uint32_t k = b0; k < b1; ++k) {
                isum += mag[k];
                osum += fast_hypot_l1(out_re_[k], out_im_[k]);
            }
            const float inv_len = (b1 > b0) ? (1.0f / static_cast<float>(b1 - b0)) : 1.0f;
            env_in[b] = isum * inv_len;
            env_out[b] = osum * inv_len;
        }
        smooth_band_env(env_in, kFormantBands);
        smooth_band_env(env_out, kFormantBands);

        const float noise_gate = max_mag * 0.012f + 1e-4f;
        const float gamma_base = formant_amt * 0.85f;
        for (uint32_t b = 0u; b < kFormantBands; ++b) {
            float band_weight = 1.0f;
            if (b < 6u) band_weight = 0.45f + 0.09f * static_cast<float>(b);

            float g = 1.0f;
            if (env_in[b] > noise_gate && env_out[b] > noise_gate) {
                float ratio = (env_in[b] + noise_gate) / (env_out[b] + noise_gate);
                ratio = clampf(ratio, 0.38f, 2.25f);
                g = 1.0f + (gamma_base * band_weight) * (ratio - 1.0f);
            }
            g = clampf(g, 0.38f, 2.30f);
            formant_gain_sm_[b] += (g - formant_gain_sm_[b]) * 0.16f;
        }

        for (uint32_t k = 2u; k < kClarityCenters[0]; ++k) {
            out_re_[k] *= formant_gain_sm_[0];
            out_im_[k] *= formant_gain_sm_[0];
        }
        for (uint32_t b = 0u; b + 1u < kFormantBands; ++b) {
            const uint32_t c0 = kClarityCenters[b];
            const uint32_t c1 = kClarityCenters[b + 1u];
            const float g0 = formant_gain_sm_[b];
            const float g1 = formant_gain_sm_[b + 1u];
            if (c1 > c0) {
                const float dg = (g1 - g0) / static_cast<float>(c1 - c0);
                float gk = g0;
                for (uint32_t k = c0; k < c1; ++k) {
                    out_re_[k] *= gk;
                    out_im_[k] *= gk;
                    gk += dg;
                }
            }
        }
        const float g_hi = formant_gain_sm_[kFormantBands - 1u];
        for (uint32_t k = kClarityCenters[kFormantBands - 1u]; k < kHalfN - 1u; ++k) {
            out_re_[k] *= g_hi;
            out_im_[k] *= g_hi;
        }
    }

    // Mild transient attack HF preservation
    if (in_transient) {
        const float hf_blend = 0.08f;
        for (uint32_t k = 128u; k < k_lim; ++k) {
            out_re_[k] += spec_re[k] * hf_blend;
            out_im_[k] += spec_im[k] * hf_blend;
        }
    }

    out_re_[0] = 0.0f; out_im_[0] = 0.0f;
    out_re_[1] = 0.0f; out_im_[1] = 0.0f;

    // Inverse Real FFT (1024-pt complex Radix-4) & Synchronous Short-Window OLA (M=512)
    if (stage_n_peaks_ > 0u && max_mag > 1e-4f) {
        const uint32_t mid = kHalfN >> 1u;
        const float y0 = out_re_[0];
        out_re_[0] = 0.5f * y0;
        out_im_[0] = 0.5f * y0;
        out_im_[mid] = -out_im_[mid];

        for (uint32_t k = 1u; k < mid; ++k) {
            const uint32_t nk = kHalfN - k;
            const float ykr = out_re_[k],  yki = out_im_[k];
            const float ynr = out_re_[nk], yni = -out_im_[nk];
            const float er = 0.5f * (ykr + ynr);
            const float ei = 0.5f * (yki + yni);
            const float dr = 0.5f * (ykr - ynr);
            const float di = 0.5f * (yki - yni);

            const float wc = twid_cos_[k];
            const float ws_ = twid_sin_[k];
            const float or_ = wc * dr - ws_ * di;
            const float oi  = wc * di + ws_ * dr;

            out_re_[k]  = er - oi;
            out_im_[k]  = ei + or_;
            out_re_[nk] = er + oi;
            out_im_[nk] = -ei + or_;
        }

        for (uint32_t i = 0u; i < kHalfN; ++i) {
            const uint32_t j = bitrev_[i];
            if (i < j) {
                const float tr = out_re_[i]; out_re_[i] = out_re_[j]; out_re_[j] = tr;
                const float ti = out_im_[i]; out_im_[i] = out_im_[j]; out_im_[j] = ti;
            }
        }

        fft_1024_r4(out_re_, out_im_, true);

        const uint32_t ola_mask = kOlaCap - 1u;
        for (uint32_t m = 0u; m < kM; ++m) {
            const uint32_t t = (m + kN + kWaTail - kM) & mask;
            const float samp = (t & 1u) ? out_im_[t >> 1u] : out_re_[t >> 1u];
            const uint32_t dst = (ola_rd_ + m) & ola_mask;
            ola_ring_[dst] += samp * ws_[m];
        }
    }
}

void HarmDsp::process(const float *in, float *out, uint32_t frames)
{
    if (!in || !out) return;

    const uint32_t in_mask = kN - 1u;
    const uint32_t ola_mask = kOlaCap - 1u;
    const uint32_t raw_mask = kYinRawSize - 1u;
    const uint32_t yin_mask = kYinBufSize - 1u;

    for (uint32_t i = 0u; i < frames; ++i) {
        float x = in[i];
        if (!(x == x) || absf(x) > 1e6f) x = 0.0f;
        x = clampf(x, -8.0f, 8.0f);

        // 1. 48 kHz Audio 35 Hz HPF -> feeds STFT
        const float y_hp = hpf_b0_ * x + hpf_z1_;
        const float z1n = hpf_b1_ * x - hpf_a1_ * y_hp + hpf_z2_;
        const float z2n = hpf_b2_ * x - hpf_a2_ * y_hp;
        hpf_z1_ = (absf(z1n) < 1e-20f) ? 0.0f : z1n;
        hpf_z2_ = (absf(z2n) < 1e-20f) ? 0.0f : z2n;

        // 2. Sidechain Pitch Tracking (Attack hold + 75 Hz HPF + 600 Hz LPF -> 16 kHz / 48 kHz YIN)
        const float p_inst = x * x;
        env_fast_ += 0.05f * (p_inst - env_fast_);
        env_slow_ += 0.0008f * (p_inst - env_slow_);
        if (attack_hold_ > 0u) {
            --attack_hold_;
        } else if (last_period48_ > 0.0f && env_fast_ > env_slow_ * 6.0f && env_fast_ > 1.0e-4f) {
            attack_hold_ = 600u;
        }

        const float y_yhp = yhp_b0_ * x + yhp_z1_;
        const float yh1 = yhp_b1_ * x - yhp_a1_ * y_yhp + yhp_z2_;
        const float yh2 = yhp_b2_ * x - yhp_a2_ * y_yhp;
        yhp_z1_ = (absf(yh1) < 1e-20f) ? 0.0f : yh1;
        yhp_z2_ = (absf(yh2) < 1e-20f) ? 0.0f : yh2;

        const float y_ylp = ylp_b0_ * y_yhp + ylp_z1_;
        const float yl1 = ylp_b1_ * y_yhp - ylp_a1_ * y_ylp + ylp_z2_;
        const float yl2 = ylp_b2_ * y_yhp - ylp_a2_ * y_ylp;
        ylp_z1_ = (absf(yl1) < 1e-20f) ? 0.0f : yl1;
        ylp_z2_ = (absf(yl2) < 1e-20f) ? 0.0f : yl2;

        yin_raw_buf_[yin_raw_write_] = y_ylp;
        yin_raw_write_ = (yin_raw_write_ + 1u) & raw_mask;

        block_energy_ += p_inst;
        ++energy_cnt_;

        yin_ds_acc_ += y_ylp;
        if (++yin_ds_cnt_ >= 3u) {
            yin_ds_cnt_ = 0u;
            yin_buf_[yin_write_] = yin_ds_acc_ * (1.0f / 3.0f);
            yin_ds_acc_ = 0.0f;
            yin_write_ = (yin_write_ + 1u) & yin_mask;
            step_yin_incremental();
        }

        // Smooth pitch ratio slew (~15 ms time constant)
        smooth_ratio_ += 0.0014f * (target_ratio_ - smooth_ratio_);

        // 3. STFT ring & 3-stage 64-sample interleaved execution (H = 192 -> 3 blocks/hop)
        in_ring_[in_wr_] = y_hp;
        in_wr_ = (in_wr_ + 1u) & in_mask;
        ++hop_cnt_;
        if (hop_cnt_ == 64u) {
            run_stft_stage0();
        } else if (hop_cnt_ == 96u && yin_finish_pending_) {
            yin_finish_pending_ = false;
            finish_yin_and_update_ratio();
        } else if (hop_cnt_ == 128u) {
            run_stft_stage1();
        } else if (hop_cnt_ >= kH) {
            hop_cnt_ = 0u;
            run_stft_stage2();
        }

        float wet = ola_ring_[ola_rd_];
        ola_ring_[ola_rd_] = 0.0f;
        ola_rd_ = (ola_rd_ + 1u) & ola_mask;

        // 4. Wet TONE Shaping (skipped cleanly when TONE == 0%)
        float wt2 = wet;
        if (tone_active_) {
            const float wt1 = tone_lo_b0_ * wet + tone_lo_z1_;
            const float wt1_z1 = tone_lo_b1_ * wet - tone_lo_a1_ * wt1 + tone_lo_z2_;
            const float wt1_z2 = tone_lo_b2_ * wet - tone_lo_a2_ * wt1;
            tone_lo_z1_ = (absf(wt1_z1) < 1e-20f) ? 0.0f : wt1_z1;
            tone_lo_z2_ = (absf(wt1_z2) < 1e-20f) ? 0.0f : wt1_z2;

            wt2 = tone_b0_ * wt1 + tone_z1_;
            const float wt2_z1 = tone_b1_ * wt1 - tone_a1_ * wt2 + tone_z2_;
            const float wt2_z2 = tone_b2_ * wt1 - tone_a2_ * wt2;
            tone_z1_ = (absf(wt2_z1) < 1e-20f) ? 0.0f : wt2_z1;
            tone_z2_ = (absf(wt2_z2) < 1e-20f) ? 0.0f : wt2_z2;
        }

        // 5. Wet PRE-DELAY (0 .. 60 ms smoothed fractional delay)
        wet_delay_buf_[wet_delay_wr_] = wt2;
        predelay_samples_sm_ += 0.002f * (predelay_samples_tgt_ - predelay_samples_sm_);
        const int32_t d_int = static_cast<int32_t>(predelay_samples_sm_);
        const float d_frac = predelay_samples_sm_ - static_cast<float>(d_int);
        const uint32_t rd0 = (wet_delay_wr_ - static_cast<uint32_t>(d_int)) & kPreDelayMask;
        const uint32_t rd1 = (rd0 - 1u) & kPreDelayMask;
        const float wet_delayed = wet_delay_buf_[rd0] + d_frac * (wet_delay_buf_[rd1] - wet_delay_buf_[rd0]);
        wet_delay_wr_ = (wet_delay_wr_ + 1u) & kPreDelayMask;

        // 6. Zero-Latency Dry Mix & 10 ms Bypass Crossfade
        const float bp_tgt = bypassed_ ? 0.0f : 1.0f;
        if (bypass_fade_ < bp_tgt) {
            bypass_fade_ += bypass_fade_step_;
            if (bypass_fade_ > bp_tgt) bypass_fade_ = bp_tgt;
        } else if (bypass_fade_ > bp_tgt) {
            bypass_fade_ -= bypass_fade_step_;
            if (bypass_fade_ < bp_tgt) bypass_fade_ = bp_tgt;
        }

        const float dry_eff = 1.0f + (dry_gain_ - 1.0f) * bypass_fade_;
        const float wet_eff = wet_gain_ * bypass_fade_;
        float y = dry_eff * x + wet_eff * wet_delayed;
        if (!(y == y) || absf(y) > 4.0f) y = 0.0f;
        out[i] = y;
    }
}

// dsp.cpp: Intelligent Harmonizer DSP implementation (3x-downsampled incremental YIN + Diatonic Mapping + Dual-Tap Shifter).
#include "dsp.h"

#include <resona/math.h>

namespace {

static constexpr float kSampleRate = 48000.0f;
static constexpr float kYinSampleRate = 16000.0f;
static constexpr float kNoiseGatePower = 1.0e-6f;  // -60 dB RMS squared
static constexpr float kYinThreshold = 0.15f;
static constexpr float kYinMaxAccept = 0.45f;
static constexpr float kShiftWindow = 1440.0f;     // 30 ms at 48 kHz
static constexpr float kBaseDelay = 64.0f;
static constexpr float kBypassStep = 1.0f / 480.0f;  // 10 ms at 48 kHz
static constexpr float kRatioSmoothAlpha = 0.0014f;  // ~15 ms time constant

// Diatonic scale intervals (semitones from root)
static const int kScales[4][7] = {
    {0, 2, 4, 5, 7, 9, 11},  // 0 (param 1): Major
    {0, 2, 3, 5, 7, 8, 10},  // 1 (param 2): Natural Minor
    {0, 2, 3, 5, 7, 8, 11},  // 2 (param 3): Harmonic Minor
    {0, 2, 3, 5, 7, 9, 11},  // 3 (param 4): Melodic Minor
};

// Interval index (0..9) -> diatonic scale degree offset
static const int kDiatonicSteps[10] = {
    -7, -5, -4, -3, -2, 2, 3, 4, 5, 7
};

static inline float clampf(float x, float lo, float hi)
{
    if (!(x == x)) {
        return 0.0f;
    }
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline int clampi(int x, int lo, int hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline int floor_div(int a, int b)
{
    int q = a / b;
    int r = a % b;
    if (r < 0) {
        q -= 1;
    }
    return q;
}

static inline int pos_mod(int a, int b)
{
    int r = a % b;
    return r < 0 ? r + b : r;
}

static void update_mix_gains(Dsp &d)
{
    const float m = clampf(d.mix, 0.0f, 100.0f);
    if (m <= 50.0f) {
        d.dry_gain = 1.0f;
        d.wet_gain = m * 0.02f;
    } else {
        d.dry_gain = (100.0f - m) * 0.02f;
        d.wet_gain = 1.0f;
    }
}

static void compute_lpf_coeffs(Dsp &d)
{
    // 2nd-order Butterworth LPF at fc = 600 Hz, fs = 48000 Hz to suppress 2nd harmonic dominance
    const float fc = 600.0f;
    const float w0 = 2.0f * RESONA_PI * fc / kSampleRate;
    const float cos_w0 = resona_cosf(w0);
    const float sin_w0 = resona_sinf(w0);
    const float alpha = sin_w0 / 1.41421356f;  // Q = 1 / sqrt(2)
    const float a0_inv = 1.0f / (1.0f + alpha);

    d.lpf_b0 = ((1.0f - cos_w0) * 0.5f) * a0_inv;
    d.lpf_b1 = (1.0f - cos_w0) * a0_inv;
    d.lpf_b2 = d.lpf_b0;
    d.lpf_a1 = (-2.0f * cos_w0) * a0_inv;
    d.lpf_a2 = (1.0f - alpha) * a0_inv;
}

static float compute_target_ratio(const Dsp &d, int midi_in)
{
    const uint32_t iv = d.interval < 10u ? d.interval : 5u;
    const uint32_t scale_idx = d.scale < 4u ? d.scale : 0u;
    const int *scale_notes = kScales[scale_idx];
    const int key = (int)(d.key < 12u ? d.key : 0u);
    const int diff = midi_in - key;
    const int oct = floor_div(diff, 12);
    const int rel = pos_mod(diff, 12);

    // Snap to nearest scale degree
    int best_deg = 0;
    int best_dist = 99;
    for (int i = 0; i < 7; ++i) {
        int dist = rel - scale_notes[i];
        if (dist < 0) {
            dist = -dist;
        }
        if (dist < best_dist) {
            best_dist = dist;
            best_deg = i;
        }
    }

    const int target_deg = best_deg + kDiatonicSteps[iv];
    const int target_oct = oct + floor_div(target_deg, 7);
    const int wrapped_deg = pos_mod(target_deg, 7);
    const int midi_out = key + target_oct * 12 + scale_notes[wrapped_deg];
    const float shift_semitones = (float)(midi_out - midi_in);

    const float total_semitones = shift_semitones + (d.detune * 0.01f);
    return clampf(resona_exp2f(total_semitones / 12.0f), 0.25f, 4.0f);
}

static uint32_t find_local_min_in_range(const float *diff, uint32_t lo, uint32_t hi, float *out_val)
{
    if (lo < Dsp::kTauMin) lo = Dsp::kTauMin;
    if (hi > Dsp::kTauMax) hi = Dsp::kTauMax;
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

static void finish_yin_and_update_ratio(Dsp &d)
{
    // CMNDF values in d.yin_diff[1..kTauMax] were already computed incrementally.
    // Absolute threshold search within [kTauMin, kTauMax]
    uint32_t best_tau = 0u;
    float min_val = 1.0e9f;
    uint32_t min_tau = Dsp::kTauMin;

    for (uint32_t tau = Dsp::kTauMin; tau < Dsp::kTauMax; ++tau) {
        const float val = d.yin_diff[tau];
        if (val < min_val) {
            min_val = val;
            min_tau = tau;
        }
        if (val < kYinThreshold) {
            while (tau + 1u < Dsp::kTauMax && d.yin_diff[tau + 1u] < d.yin_diff[tau]) {
                ++tau;
            }
            best_tau = tau;
            break;
        }
    }

    if (best_tau == 0u) {
        if (min_val < 0.20f && d.last_period > 0.0f) {
            const float r = (float)min_tau / d.last_period;
            if (r >= 0.80f && r <= 1.25f) {
                best_tau = min_tau;
            } else {
                return;
            }
        } else {
            return;
        }
    }

    // Octave-error guard 1: Check 2*tau and 3*tau only when dip is imperfect (>= 0.025)
    if (d.yin_diff[best_tau] >= 0.025f) {
        if (best_tau * 2u <= Dsp::kTauMax) {
            const uint32_t d_lo = best_tau * 2u > 2u ? best_tau * 2u - 2u : Dsp::kTauMin;
            const uint32_t d_hi = best_tau * 2u + 2u;
            float val_2x = 1.0f;
            const uint32_t tau_2x = find_local_min_in_range(d.yin_diff, d_lo, d_hi, &val_2x);
            if (val_2x < 0.12f && val_2x < d.yin_diff[best_tau] * 0.65f) {
                best_tau = tau_2x;
            }
        }
        if (best_tau * 3u <= Dsp::kTauMax) {
            const uint32_t d_lo = best_tau * 3u > 2u ? best_tau * 3u - 2u : Dsp::kTauMin;
            const uint32_t d_hi = best_tau * 3u + 2u;
            float val_3x = 1.0f;
            const uint32_t tau_3x = find_local_min_in_range(d.yin_diff, d_lo, d_hi, &val_3x);
            if (val_3x < 0.12f && val_3x < d.yin_diff[best_tau] * 0.65f) {
                best_tau = tau_3x;
            }
        }
    }

    // Octave-error guard 2: Prevent sudden jump to half-period (1 octave up) or 2x/3x period during sustain
    if (d.last_period > 0.0f) {
        const float ratio = (float)best_tau / d.last_period;
        if ((ratio > 0.44f && ratio < 0.58f) || ratio > 1.75f) {
            const uint32_t p_lo = (uint32_t)(d.last_period * 0.88f);
            const uint32_t p_hi = (uint32_t)(d.last_period * 1.12f);
            float val_prev = 1.0f;
            const uint32_t tau_prev = find_local_min_in_range(d.yin_diff, p_lo, p_hi, &val_prev);
            if (val_prev < 0.18f && (ratio > 1.75f || d.yin_diff[best_tau] > val_prev * 0.60f)) {
                best_tau = tau_prev;
            }
        }
    }

    // Parabolic interpolation
    float tau_est = (float)best_tau;
    if (best_tau > Dsp::kTauMin && best_tau < Dsp::kTauMax) {
        const float s0 = d.yin_diff[best_tau - 1u];
        const float s1 = d.yin_diff[best_tau];
        const float s2 = d.yin_diff[best_tau + 1u];
        const float denom = 2.0f * (s0 - 2.0f * s1 + s2);
        if (resona_fabsf(denom) > 1.0e-9f) {
            const float delta = (s0 - s2) / denom;
            if (delta > -1.0f && delta < 1.0f) {
                tau_est += delta;
            }
        }
    }

    if (tau_est < (float)Dsp::kTauMin || tau_est > (float)Dsp::kTauMax) {
        return;
    }

    // 2-cycle confirmation for large pitch jumps (> 25%) to eliminate sustain glitches
    if (d.last_period > 0.0f) {
        const float rel = tau_est / d.last_period;
        if (rel < 0.80f || rel > 1.25f) {
            const float cand_rel = (d.cand_period > 0.0f) ? (tau_est / d.cand_period) : 0.0f;
            if (d.cand_count >= 1u && cand_rel >= 0.85f && cand_rel <= 1.18f) {
                d.cand_count = 0u;
            } else {
                d.cand_period = tau_est;
                d.cand_count = 1u;
                return;
            }
        } else {
            d.cand_count = 0u;
        }
    }

    d.last_period = tau_est;
    const float f0 = kYinSampleRate / tau_est;
    const float midi_f = 69.0f + 12.0f * resona_log2f(f0 / 440.0f);
    const int midi_in = (int)(midi_f + (midi_f >= 0.0f ? 0.5f : -0.5f));
    d.target_ratio = compute_target_ratio(d, midi_in);
}

static void step_yin_incremental(Dsp &d)
{
    if (d.yin_tau <= Dsp::kTauMax) {
        const uint32_t W = Dsp::kYinWindow;
        const uint32_t mask = Dsp::kYinBufMask;

        // Evaluate 1 lag per 48 kHz sample (128 MACs/sample) against fixed snapshot
        const uint32_t tau = d.yin_tau++;
        if (tau == 1u) {
            d.yin_snap_write = d.yin_write;
            d.yin_running_sum = 0.0f;
        }
        const uint32_t w_base = d.yin_snap_write;
        float sum = 0.0f;
        for (uint32_t j = 0u; j < W; ++j) {
            const float x0 = d.yin_buf[(w_base - 1u - j) & mask];
            const float x1 = d.yin_buf[(w_base - 1u - j - tau) & mask];
            const float diff = x0 - x1;
            sum += diff * diff;
        }
        d.yin_running_sum += sum;
        if (d.yin_running_sum > 1.0e-12f) {
            d.yin_diff[tau] = sum * ((float)tau / d.yin_running_sum);
        } else {
            d.yin_diff[tau] = 1.0f;
        }
    } else {
        const float mean_power = (d.energy_cnt > 0u) ? (d.block_energy / (float)d.energy_cnt) : 0.0f;
        d.block_energy = 0.0f;
        d.energy_cnt = 0u;
        d.yin_tau = 1u;
        if (mean_power <= kNoiseGatePower) {
            d.last_period = 0.0f;
            d.cand_count = 0u;
        } else if (d.attack_hold == 0u) {
            finish_yin_and_update_ratio(d);
        }
    }
}

static inline float read_delay_linear(const Dsp &d, float delay_samples)
{
    const float pos = (float)d.delay_write - delay_samples;
    const int i0 = (int)pos - (pos < 0.0f ? 1 : 0);
    const float frac = pos - (float)i0;
    const uint32_t idx0 = (uint32_t)i0 & Dsp::kDelayMask;
    const uint32_t idx1 = (idx0 + 1u) & Dsp::kDelayMask;
    return d.delay_buf[idx0] + frac * (d.delay_buf[idx1] - d.delay_buf[idx0]);
}

}  // namespace

void dsp_init(Dsp &d)
{
    d.bypass = 0u;
    d.key = 0u;
    d.scale = 0u;
    d.interval = 5u;
    d.mix = 50.0f;
    d.detune = 0.0f;
    update_mix_gains(d);
    compute_lpf_coeffs(d);
    dsp_reset(d);
}

void dsp_reset(Dsp &d)
{
    d.bypass_fade = d.bypass ? 0.0f : 1.0f;
    d.target_ratio = 1.25992105f;
    d.smooth_ratio = d.target_ratio;

    d.lpf_z1 = 0.0f;
    d.lpf_z2 = 0.0f;

    for (uint32_t i = 0u; i < Dsp::kYinBufSize; ++i) {
        d.yin_buf[i] = 0.0f;
    }
    for (uint32_t i = 0u; i <= Dsp::kTauMax; ++i) {
        d.yin_diff[i] = 0.0f;
    }
    d.yin_diff[0] = 1.0f;
    d.yin_write = 0u;
    d.yin_snap_write = 0u;
    d.yin_ds_cnt = 0u;
    d.yin_ds_acc = 0.0f;
    d.yin_tau = 1u;
    d.block_energy = 0.0f;
    d.energy_cnt = 0u;
    d.yin_running_sum = 0.0f;
    d.env_fast = 0.0f;
    d.env_slow = 0.0f;
    d.attack_hold = 0u;

    for (uint32_t i = 0u; i < Dsp::kDelaySize; ++i) {
        d.delay_buf[i] = 0.0f;
    }
    d.delay_write = 0u;
    d.shift_phase = 0.0f;
    d.last_period = 0.0f;
    d.cand_period = 0.0f;
    d.cand_count = 0u;
}

void dsp_param(Dsp &d, uint32_t index, float value)
{
    switch (index) {
    case P_BYPASS:
        d.bypass = (value >= 0.5f) ? 1u : 0u;
        break;
    case P_KEY:
        d.key = (uint32_t)clampi((int)(clampf(value, 0.0f, 11.0f) + 0.5f), 0, 11);
        break;
    case P_SCALE:
        d.scale = (uint32_t)(clampi((int)(clampf(value, 1.0f, 4.0f) + 0.5f), 1, 4) - 1);
        break;
    case P_INTERVAL:
        d.interval = (uint32_t)clampi((int)(clampf(value, 0.0f, 9.0f) + 0.5f), 0, 9);
        break;
    case P_MIX:
        d.mix = clampf(value, 0.0f, 100.0f);
        update_mix_gains(d);
        break;
    case P_DETUNE:
        d.detune = clampf(value, -20.0f, 20.0f);
        break;
    default:
        break;
    }
}

void dsp_process(Dsp &d, const float *in, float *out, uint32_t frames)
{
    for (uint32_t i = 0u; i < frames; ++i) {
        const float x = clampf(in[i], -8.0f, 8.0f);
        const float p_inst = x * x;

        // Attack transient detector: hold only on rising edge when already playing
        d.env_fast += 0.05f * (p_inst - d.env_fast);
        d.env_slow += 0.0008f * (p_inst - d.env_slow);
        if (d.attack_hold > 0u) {
            --d.attack_hold;
        } else if (d.last_period > 0.0f && d.env_fast > d.env_slow * 6.0f && d.env_fast > 1.0e-4f) {
            d.attack_hold = 600u;
        }

        // Sidechain 2nd-order LPF (Direct Form II Transposed)
        const float y_lpf = d.lpf_b0 * x + d.lpf_z1;
        d.lpf_z1 = d.lpf_b1 * x - d.lpf_a1 * y_lpf + d.lpf_z2;
        d.lpf_z2 = d.lpf_b2 * x - d.lpf_a2 * y_lpf;

        // 3-sample averaged 16 kHz downsampling (48 kHz -> 16 kHz)
        d.yin_ds_acc += y_lpf;
        if (++d.yin_ds_cnt >= 3u) {
            d.yin_ds_cnt = 0u;
            d.yin_buf[d.yin_write] = d.yin_ds_acc * (1.0f / 3.0f);
            d.yin_ds_acc = 0.0f;
            d.yin_write = (d.yin_write + 1u) & Dsp::kYinBufMask;
        }

        d.block_energy += p_inst;
        ++d.energy_cnt;
        step_yin_incremental(d);

        // Smooth pitch shift ratio
        d.smooth_ratio += kRatioSmoothAlpha * (d.target_ratio - d.smooth_ratio);

        // Write input into pitch shifter delay line
        d.delay_buf[d.delay_write] = x;

        // Dual-tap windowed delay line pitch shifter
        const float phase_inc = (1.0f - d.smooth_ratio) / kShiftWindow;
        d.shift_phase += phase_inc;
        if (d.shift_phase >= 1.0f) {
            d.shift_phase -= 1.0f;
        } else if (d.shift_phase < 0.0f) {
            d.shift_phase += 1.0f;
        }

        const float phi0 = d.shift_phase;
        float phi1 = phi0 + 0.5f;
        if (phi1 >= 1.0f) {
            phi1 -= 1.0f;
        }

        const float s0 = read_delay_linear(d, kBaseDelay + phi0 * kShiftWindow);
        const float s1 = read_delay_linear(d, kBaseDelay + phi1 * kShiftWindow);
        const float w0 = 0.5f * (1.0f - resona_cosf(2.0f * RESONA_PI * phi0));
        const float w1 = 1.0f - w0;
        const float wet = w0 * s0 + w1 * s1;

        d.delay_write = (d.delay_write + 1u) & Dsp::kDelayMask;

        // 10 ms linear bypass fade
        if (d.bypass) {
            d.bypass_fade -= kBypassStep;
            if (d.bypass_fade < 0.0f) {
                d.bypass_fade = 0.0f;
            }
        } else {
            d.bypass_fade += kBypassStep;
            if (d.bypass_fade > 1.0f) {
                d.bypass_fade = 1.0f;
            }
        }

        const float dry_eff = 1.0f + (d.dry_gain - 1.0f) * d.bypass_fade;
        const float wet_eff = d.wet_gain * d.bypass_fade;
        out[i] = clampf(dry_eff * x + wet_eff * wet, -8.0f, 8.0f);
    }
}

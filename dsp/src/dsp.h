// dsp.h: state and entry points for Intelligent Harmonizer DSP.
#ifndef DSP_H
#define DSP_H

#include <stdint.h>

#include "params.h"

struct Dsp {
    // Parameters
    uint32_t bypass;    // 0: active, 1: bypassed
    uint32_t key;       // 0..11 (C..B)
    uint32_t scale;     // 0..6
    uint32_t interval;  // 0..9
    float mix;          // 0..100
    float detune;       // -20..20 cents

    // Precomputed gains & smoothing
    float dry_gain;
    float wet_gain;
    float bypass_fade;      // 1.0 = active, 0.0 = bypassed (10ms linear ramp)
    float target_ratio;     // target pitch shift ratio
    float smooth_ratio;     // smoothed pitch shift ratio

    // Sidechain 2nd-order Butterworth LPF (~1000 Hz at 48 kHz)
    float lpf_b0, lpf_b1, lpf_b2;
    float lpf_a1, lpf_a2;
    float lpf_z1, lpf_z2;

    // 3x downsampled (16 kHz) YIN pitch detector with incremental lag evaluation
    static constexpr uint32_t kYinBufSize = 1024u;
    static constexpr uint32_t kYinBufMask = kYinBufSize - 1u;
    static constexpr uint32_t kYinWindow = 128u;
    static constexpr uint32_t kTauMin = 12u;
    static constexpr uint32_t kTauMax = 196u;
    float yin_buf[kYinBufSize];
    float yin_diff[kTauMax + 1u];
    uint32_t yin_write;
    uint32_t yin_snap_write;
    uint32_t yin_ds_cnt;
    float yin_ds_acc;
    uint32_t yin_tau;
    float block_energy;
    uint32_t energy_cnt;
    float yin_running_sum;
    float cand_period;
    uint32_t cand_count;
    float env_fast;
    float env_slow;
    uint32_t attack_hold;

    // Dual-tap windowed delay line pitch shifter
    static constexpr uint32_t kDelaySize = 4096u;
    static constexpr uint32_t kDelayMask = kDelaySize - 1u;
    float delay_buf[kDelaySize];
    uint32_t delay_write;
    float shift_phase;
    float last_period;
};

void dsp_init(Dsp &d);
void dsp_reset(Dsp &d);
void dsp_param(Dsp &d, uint32_t index, float value);
void dsp_process(Dsp &d, const float *in, float *out, uint32_t frames);

#endif

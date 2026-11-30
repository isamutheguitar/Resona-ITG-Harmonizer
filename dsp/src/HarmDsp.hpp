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
// HarmDsp.hpp: v2.0.0 48kHz Native STFT + SIPL + 8-pt Blackman-Sinc + 32-band Formant
//              + 48kHz refined YIN Diatonic Harmonizer with Wet Tone EQ & Pre-Delay.
#ifndef HARM_DSP_HPP
#define HARM_DSP_HPP

#include <stdint.h>
#include "params.h"

class HarmDsp {
public:
    static constexpr uint32_t kN = 2048u;
    static constexpr uint32_t kHalfN = 1024u;
    static constexpr uint32_t kM = 576u;
    static constexpr uint32_t kH = 192u;
    static constexpr uint32_t kOlaCap = 1024u;
    static constexpr uint32_t kSpecMax = 560u;       // ~13.13 kHz analysis range @ 48kHz
    static constexpr uint32_t kHistLen = 568u;
    static constexpr uint32_t kMaxPeaks = 64u;
    static constexpr uint32_t kFormantBands = 32u;
    static constexpr uint32_t kKernelLutN = 128u;    // 129 x 8 Blackman-Sinc LUT

    // Sidechain YIN detector (16kHz CMNDF + 48kHz sub-sample refinement)
    static constexpr uint32_t kYinBufSize = 1024u;
    static constexpr uint32_t kYinRawSize = 1024u;   // Covers 21.3 ms @ 48 kHz
    static constexpr uint32_t kYinWindow = 80u;
    static constexpr uint32_t kTauMin = 12u;         // ~1333 Hz
    static constexpr uint32_t kTauMax = 196u;        // ~81.6 Hz

    // Wet Pre-Delay ring (up to 60 ms = 2880 samples @ 48kHz -> 4096 ring)
    static constexpr uint32_t kPreDelaySize = 4096u;
    static constexpr uint32_t kPreDelayMask = kPreDelaySize - 1u;

    void init(float sample_rate);
    void reset();
    void set_param(uint32_t index, float value);
    void process(const float *in, float *out, uint32_t frames);

private:
    void init_tables();
    void update_mix_gains();
    void update_tone_eq();
    void step_yin_incremental();
    void finish_yin_and_update_ratio();
    float compute_target_ratio(float midi_f);

    void fft_1024_r4(float *re, float *im, bool inverse) const;
    void run_stft_stage0();
    void run_stft_stage1();
    void run_stft_stage2();

    float fs_;

    // Parameters
    bool bypassed_;
    uint32_t key_;          // 0..11
    uint32_t scale_;        // 0..5
    uint32_t interval_;     // 0..9
    float mix_pct_;         // 0..100
    float detune_ct_;       // -20..20
    float tone_pct_;        // -100..100
    float predelay_ms_;     // 0..60
    float formant_pct_;     // 0..100 (10% step)

    // Smooth control gains & ratios
    float dry_gain_;
    float wet_gain_;
    float bypass_fade_;
    float bypass_fade_step_;
    float target_ratio_;
    float smooth_ratio_;
    float predelay_samples_tgt_;
    float predelay_samples_sm_;

    // 48 kHz 35 Hz audio HPF
    float hpf_b0_, hpf_b1_, hpf_b2_, hpf_a1_, hpf_a2_;
    float hpf_z1_, hpf_z2_;

    // YIN sidechain 75 Hz HPF + 600 Hz LPF
    float yhp_b0_, yhp_b1_, yhp_b2_, yhp_a1_, yhp_a2_;
    float yhp_z1_, yhp_z2_;
    float ylp_b0_, ylp_b1_, ylp_b2_, ylp_a1_, ylp_a2_;
    float ylp_z1_, ylp_z2_;

    // Wet TONE EQ (Tilt / LPF + Presence Shelf)
    bool tone_active_;
    float tone_b0_, tone_b1_, tone_b2_, tone_a1_, tone_a2_;
    float tone_z1_, tone_z2_;
    float tone_lo_b0_, tone_lo_b1_, tone_lo_b2_, tone_lo_a1_, tone_lo_a2_;
    float tone_lo_z1_, tone_lo_z2_;

    // YIN Pitch Tracker state
    float yin_buf_[kYinBufSize];
    float yin_raw_buf_[kYinRawSize];
    float yin_diff_[kTauMax + 1u];
    uint32_t yin_write_;
    uint32_t yin_raw_write_;
    uint32_t yin_snap_write_;
    uint32_t yin_ds_cnt_;
    float yin_ds_acc_;
    uint32_t yin_tau_;
    bool yin_finish_pending_;
    float block_energy_;
    uint32_t energy_cnt_;
    float yin_running_sum_;
    float env_fast_;
    float env_slow_;
    uint32_t attack_hold_;
    float last_period48_;
    float cand_period48_;
    uint32_t cand_count_;
    int32_t locked_midi_;
    bool has_locked_midi_;

    // Main 48 kHz STFT ring & OLA
    float in_ring_[kN];
    uint32_t in_wr_;
    float ola_ring_[kOlaCap];
    uint32_t ola_rd_;
    uint32_t hop_cnt_;

    // Precomputed windows & FFT LUTs
    float wa_[kN];
    float ws_[kM];
    float twid_cos_[kN];
    float twid_sin_[kN];
    uint16_t bitrev_[kHalfN];
    float kernel_lut_[kKernelLutN + 1u][8];

    // STFT spectral history & work buffers
    float spec_buf_re_[2][kHistLen];
    float spec_buf_im_[2][kHistLen];
    float out_re_[kHalfN];
    float out_im_[kHalfN];
    float mag_buf_[2][kSpecMax + 4u];
    float synth_angle_[kSpecMax + 4u];
    uint8_t hist_idx_;

    // Formant & Transient state
    float formant_gain_sm_[kFormantBands];
    float prev_hf_flux_;
    float prev_total_mag_;
    uint32_t transient_hold_;
    uint32_t onset_cooldown_;
    float stage_max_mag_;
    bool stage_in_transient_;
    bool stage_onset_trig_;
    uint32_t stage_klim_;
    uint32_t stage_n_peaks_;
    uint16_t stage_peaks_[kMaxPeaks];
    uint16_t stage_roi_s_[kMaxPeaks];
    uint16_t stage_roi_e_[kMaxPeaks];
    float stage_rot_re_[kMaxPeaks];
    float stage_rot_im_[kMaxPeaks];

    // Wet Pre-Delay ring
    float wet_delay_buf_[kPreDelaySize];
    uint32_t wet_delay_wr_;
};

#endif

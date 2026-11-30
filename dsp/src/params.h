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
// params.h: parameters for ITG Harmonizer DSP v2.0.0 (org.itg.harmonizer-dsp).
#ifndef PARAMS_H
#define PARAMS_H

#include <stdint.h>
#include <resona/module.h>

enum Param : uint32_t {
    P_BYPASS = 0,    // 0: active, 1: bypassed
    P_KEY = 1,       // 0..11: C..B
    P_SCALE = 2,     // 1..6: Major, NatMin, HarmMin, MelMin, Dorian, Mixolydian
    P_INTERVAL = 3,  // 0..9: -1Oct .. +1Oct
    P_MIX = 4,       // 0..100 %
    P_DETUNE = 5,    // -20..20 ct
    P_TONE = 6,      // -100..100 % (Wet harmony tone shaping)
    P_PREDELAY = 7,  // 0..60 ms (Wet harmony pre-delay)
    P_FORMANT = 8,   // 0..100 % (step 10%, Formant preservation)
    P_COUNT,
};

// name (12 characters at most), minimum, maximum, default, unit
const resona_param kParams[P_COUNT] = {
    {"BYPASS",     0.0f,   1.0f,   0.0f, ""},
    {"KEY",        0.0f,  11.0f,   0.0f, ""},
    {"SCALE",      1.0f,   6.0f,   1.0f, ""},
    {"INTERVAL",   0.0f,   9.0f,   4.0f, ""},
    {"MIX",        0.0f, 100.0f,  50.0f, "%"},
    {"DETUNE",   -20.0f,  20.0f,   0.0f, "ct"},
    {"TONE",    -100.0f, 100.0f,   0.0f, "%"},
    {"PRE-DELAY",  0.0f,  60.0f,  12.0f, "ms"},
    {"FORMANT",    0.0f, 100.0f, 100.0f, "%"},
};

static const char *const kKeyChoices[12] = {
    "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
};

static const char *const kScaleChoices[6] = {
    "MAJOR", "NAT MINOR", "HARM MIN", "MEL MINOR", "DORIAN", "MIXOLYDIAN"
};

static const char *const kIntervalChoices[10] = {
    "-1 OCT", "-6TH", "-5TH", "-4TH", "-3RD", "+3RD", "+4TH", "+5TH", "+6TH", "+1 OCT"
};

static const resona_param_ext kParamExt[P_COUNT] = {
    {RESONA_PARAM_TOGGLE,  1.0f, 0u,  nullptr},          // P_BYPASS
    {RESONA_PARAM_CHOICE,  1.0f, 12u, kKeyChoices},      // P_KEY
    {RESONA_PARAM_CHOICE,  1.0f, 6u,  kScaleChoices},    // P_SCALE
    {RESONA_PARAM_CHOICE,  1.0f, 10u, kIntervalChoices}, // P_INTERVAL
    {RESONA_PARAM_STEPPED, 2.0f, 0u,  nullptr},          // P_MIX
    {RESONA_PARAM_STEPPED, 1.0f, 0u,  nullptr},          // P_DETUNE
    {RESONA_PARAM_STEPPED, 5.0f, 0u,  nullptr},          // P_TONE
    {RESONA_PARAM_STEPPED, 1.0f, 0u,  nullptr},          // P_PREDELAY
    {RESONA_PARAM_STEPPED, 10.0f, 0u, nullptr},          // P_FORMANT
};

#endif

// params.h: parameters for Harmonizer DSP (org.itg.harmonizer-dsp).
#ifndef PARAMS_H
#define PARAMS_H

#include <stdint.h>

#include <resona/module.h>

enum Param : uint32_t {
    P_BYPASS = 0,
    P_KEY,
    P_SCALE,
    P_INTERVAL,
    P_MIX,
    P_DETUNE,
    P_COUNT,
};

// name (12 characters at most), minimum, maximum, default, unit
const resona_param kParams[P_COUNT] = {
    {"BYPASS",      0.0f,   1.0f,  0.0f, ""},
    {"KEY (0=C)",   0.0f,  11.0f,  0.0f, "st"},
    {"SCALE 1M/2m", 1.0f,   4.0f,  1.0f, ""},
    {"INTERVAL",    0.0f,   9.0f,  5.0f, ""},
    {"MIX",         0.0f, 100.0f, 50.0f, "%"},
    {"DETUNE",    -20.0f,  20.0f,  0.0f, "ct"},
};

#endif

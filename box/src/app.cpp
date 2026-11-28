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
// app.cpp: Dedicated Box App for Intelligent Harmonizer (org.itg.harmonizer-box).
#include <resona/effects.hpp>
#include <resona/libc.h>
#include <resona/math.h>
#include <resona/platform.h>
#include <resona/rgb.h>
#include <resona/startup_helpers.h>
#include "itg_splash.h"

namespace {

static constexpr uint32_t kStoreMagic = 0x484D5A31u;  // 'HMZ1'
static constexpr uint16_t kStoreVersion = 1u;
static constexpr uint32_t kMaxPresets = 32u;
static constexpr uint32_t kNameMaxLen = 15u;          // 15 chars + NUL = 16 bytes
static constexpr const char *kPackId = "org.itg.harmonizer-dsp";

enum ParamIndex : uint32_t {
    P_BYPASS = 0,
    P_KEY = 1,
    P_SCALE = 2,
    P_INTERVAL = 3,
    P_MIX = 4,
    P_DETUNE = 5,
};

enum Enc2Mode : uint8_t {
    ENC2_TOGGLE = 0,
    ENC2_MOMENTARY1 = 1,
    ENC2_KEY_SHIFT = 2,
    ENC2_MODE_COUNT = 3,
};

enum ScreenMode : uint8_t {
    SCR_MAIN = 0,
    SCR_MENU = 1,
    SCR_RENAME = 2,
};

enum MainFocus : uint8_t {
    FOCUS_PRESET = 0,
    FOCUS_KEY1 = 1,
    FOCUS_KEY2 = 2,
    FOCUS_SCALE = 3,
    FOCUS_INTERVAL = 4,
    FOCUS_ENC2_MODE = 5,
    FOCUS_COUNT = 6,
};

enum MenuRow : uint8_t {
    MENU_RENAME = 0,
    MENU_SAVE = 1,
    MENU_LOAD = 2,
    MENU_DETUNE = 3,
    MENU_MIDI_CH = 4,
    MENU_BACK = 5,
    MENU_COUNT = 6,
};

struct HarmonizerPreset {
    char name[16];      // Preset name (NUL-terminated)
    uint8_t key1;       // 0..11
    uint8_t key2;       // 0..11
    uint8_t scale;      // 0..6
    uint8_t interval;   // 0..9
    uint8_t mix;        // 0..100
    uint8_t enc2_mode;  // 0:Toggle, 1:Momentary1(ON), 2:Momentary2(Key1/2)
    int8_t detune;      // -20..20
    uint8_t reserved[9];
};

struct AppStoreData {
    uint32_t magic;
    uint16_t version;
    uint8_t active_slot;
    uint8_t midi_channel;  // 0 = OMNI, 1..16
    HarmonizerPreset presets[kMaxPresets];
};

static const char *const kKeyNames[12] = {
    "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
};

static const char *const kScaleNames[4] = {
    "MAJOR", "NAT MINOR", "HARM MIN", "MEL MINOR"
};

static const char *const kIntervalNames[10] = {
    "-1 OCT", "-6TH", "-5TH", "-4TH", "-3RD", "+3RD", "+4TH", "+5TH", "+6TH", "+1 OCT"
};

static const char *const kEnc2ModeNames[3] = {
    "TOGGLE", "MOM-ON", "KEY1/2"
};

static const char kCharset[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_ /";
static constexpr int kCharsetLen = (int)(sizeof(kCharset) - 1u);

// Colors (RGB565)
static constexpr uint16_t COL_BG       = RESONA_RGB(12, 15, 22);
static constexpr uint16_t COL_PANEL    = RESONA_RGB(22, 28, 40);
static constexpr uint16_t COL_HEADER   = RESONA_RGB(18, 22, 32);
static constexpr uint16_t COL_BORDER   = RESONA_RGB(52, 66, 92);
static constexpr uint16_t COL_FOCUS    = RESONA_RGB(255, 200, 40);
static constexpr uint16_t COL_EDIT     = RESONA_RGB(60, 235, 140);
static constexpr uint16_t COL_CYAN     = RESONA_RGB(0, 220, 255);
static constexpr uint16_t COL_AMBER    = RESONA_RGB(255, 165, 20);
static constexpr uint16_t COL_RED      = RESONA_RGB(240, 60, 60);
static constexpr uint16_t COL_WHITE    = RESONA_RGB(245, 248, 255);
static constexpr uint16_t COL_MUTED    = RESONA_RGB(130, 142, 165);
static constexpr uint16_t COL_DARK     = RESONA_RGB(35, 42, 56);
static constexpr uint16_t COL_GREEN    = RESONA_RGB(50, 220, 110);

struct AppState {
    const resona_platform *p;
    resona::Effects fx;
    uint32_t dsp_handle;
    bool dsp_ready;
    int dsp_error;

    AppStoreData store;
    HarmonizerPreset cur;
    uint8_t cur_slot;
    uint8_t active_key_idx;  // 0 = Key 1, 1 = Key 2
    bool bypassed;

    ScreenMode screen;
    MainFocus focus;
    bool editing;

    MenuRow menu_row;
    bool menu_editing;
    uint8_t rename_cursor;
    bool rename_char_edit;
    char rename_buf[16];

    char toast[32];
    uint32_t toast_until_ms;
    uint32_t now_ms;
    bool has_ev_key;
    uint32_t dsp_fault;
    bool dirty;
};

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static void set_toast(AppState *st, const char *msg, uint32_t duration_ms = 1400u)
{
    st->p->format(st->toast, sizeof(st->toast), "%s", msg);
    st->toast_until_ms = st->now_ms + duration_ms;
    st->dirty = true;
}

static void init_default_store(AppStoreData &s)
{
    memset(&s, 0, sizeof(s));
    s.magic = kStoreMagic;
    s.version = kStoreVersion;
    s.active_slot = 0u;
    s.midi_channel = 0u;  // OMNI

    const char *names[6] = {
        "SOLO LEAD", "DUAL 3RD", "POWER 5TH", "OCTAVE UP", "OCTAVE DOWN", "THICK CHORUS"
    };
    for (uint32_t i = 0u; i < kMaxPresets; ++i) {
        HarmonizerPreset &pr = s.presets[i];
        memset(&pr, 0, sizeof(pr));
        if (i < 6u) {
            memcpy(pr.name, names[i], strlen(names[i]));
        } else {
            pr.name[0] = 'P';
            pr.name[1] = 'R';
            pr.name[2] = 'E';
            pr.name[3] = 'S';
            pr.name[4] = 'E';
            pr.name[5] = 'T';
            pr.name[6] = ' ';
            pr.name[7] = (char)('0' + ((i + 1u) / 10u));
            pr.name[8] = (char)('0' + ((i + 1u) % 10u));
        }
        pr.key1 = 0u;      // C
        pr.key2 = 7u;      // G
        pr.scale = 0u;     // Major
        pr.interval = (i == 2u) ? 7u : (i == 3u) ? 9u : (i == 4u) ? 0u : 5u;
        pr.mix = (i == 5u) ? 35u : 50u;
        pr.enc2_mode = ENC2_TOGGLE;
        pr.detune = (i == 5u) ? 10 : 0;
    }
}

static void save_store(AppState *st)
{
    if (!st->p->app_store_write) {
        return;
    }
    const uint32_t cap = st->p->app_store_size ? st->p->app_store_size() : 0u;
    if (cap >= sizeof(AppStoreData)) {
        st->p->app_store_write(0u, &st->store, sizeof(AppStoreData));
    }
}

static void load_store(AppState *st)
{
    const uint32_t cap = st->p->app_store_size ? st->p->app_store_size() : 0u;
    if (st->p->app_store_read && cap >= sizeof(AppStoreData)) {
        if (st->p->app_store_read(0u, &st->store, sizeof(AppStoreData)) == RESONA_OK &&
            st->store.magic == kStoreMagic &&
            st->store.version == kStoreVersion) {
            if (st->store.active_slot >= kMaxPresets) {
                st->store.active_slot = 0u;
            }
            if (st->store.midi_channel > 16u) {
                st->store.midi_channel = 0u;
            }
            return;
        }
    }
    init_default_store(st->store);
    save_store(st);
}

static void update_rgb(AppState *st)
{
    if (!st->p->rgb_set) {
        return;
    }
    if (st->bypassed) {
        resona_rgb_config c = {
            RESONA_RGB_VERSION, sizeof(resona_rgb_config),
            RESONA_RGB_BLINK, 600u,
            255u, 20u, 20u, 180u,
            25u, 0u, 0u, 0u
        };
        st->p->rgb_set(&c);
    } else if (st->active_key_idx == 0u) {
        resona_rgb_config c = resona_rgb_solid(0u, 220u, 255u, 200u);
        st->p->rgb_set(&c);
    } else {
        resona_rgb_config c = resona_rgb_solid(255u, 160u, 0u, 200u);
        st->p->rgb_set(&c);
    }
}

static void sync_all_dsp_params(AppState *st)
{
    if (!st->dsp_ready) {
        return;
    }
    const uint8_t active_key = (st->active_key_idx == 0u) ? st->cur.key1 : st->cur.key2;
    st->fx.param(st->dsp_handle, P_BYPASS, st->bypassed ? 1.0f : 0.0f);
    st->fx.param(st->dsp_handle, P_KEY, (float)active_key);
    st->fx.param(st->dsp_handle, P_SCALE, (float)(st->cur.scale + 1u));
    st->fx.param(st->dsp_handle, P_INTERVAL, (float)st->cur.interval);
    st->fx.param(st->dsp_handle, P_MIX, (float)st->cur.mix);
    st->fx.param(st->dsp_handle, P_DETUNE, (float)st->cur.detune);
}

static void sync_input_policy(AppState *st);

static void load_preset_slot(AppState *st, uint8_t slot)
{
    if (slot >= kMaxPresets) {
        slot = 0u;
    }
    st->cur_slot = slot;
    st->store.active_slot = slot;
    st->cur = st->store.presets[slot];
    st->cur.key1 %= 12u;
    st->cur.key2 %= 12u;
    if (st->cur.scale >= 4u) st->cur.scale = 0u;
    if (st->cur.interval > 9u) st->cur.interval = 5u;
    if (st->cur.mix > 100u) st->cur.mix = 50u;
    if (st->cur.enc2_mode >= ENC2_MODE_COUNT) st->cur.enc2_mode = ENC2_TOGGLE;
    st->cur.detune = (int8_t)clampi(st->cur.detune, -20, 20);
    st->cur.name[15] = '\0';

    st->active_key_idx = 0u;
    if (st->cur.enc2_mode == ENC2_MOMENTARY1) {
        st->bypassed = true;
    }
    sync_input_policy(st);
    sync_all_dsp_params(st);
    update_rgb(st);
    st->dirty = true;
}

static void save_current_to_slot(AppState *st, uint8_t slot)
{
    if (slot >= kMaxPresets) {
        return;
    }
    st->store.presets[slot] = st->cur;
    st->store.active_slot = slot;
    save_store(st);
    set_toast(st, "PRESET SAVED");
}

static void set_bypass(AppState *st, bool bypassed)
{
    st->bypassed = bypassed;
    if (st->dsp_ready) {
        st->fx.param(st->dsp_handle, P_BYPASS, bypassed ? 1.0f : 0.0f);
    }
    update_rgb(st);
    st->dirty = true;
}

static void set_active_key_idx(AppState *st, uint8_t idx)
{
    st->active_key_idx = idx ? 1u : 0u;
    const uint8_t key = (st->active_key_idx == 0u) ? st->cur.key1 : st->cur.key2;
    if (st->dsp_ready) {
        st->fx.param(st->dsp_handle, P_KEY, (float)key);
    }
    update_rgb(st);
    st->dirty = true;
}

static void sync_input_policy(AppState *st)
{
    if (!st->p->input_config) {
        return;
    }
    st->p->input_config(RESONA_INPUT_SELECTOR, 0u);
    const uint32_t flags = (st->cur.enc2_mode == ENC2_MOMENTARY1) ? 0u : RESONA_INPUT_PRESS_ON_DOWN;
    st->p->input_config(RESONA_INPUT_CUSTOMIZE, flags);
}

static void connect_dsp_pack(AppState *st)
{
    st->dsp_ready = false;
    st->dsp_handle = 0u;
    st->dsp_fault = 0u;
    st->dsp_error = st->fx.begin(st->p);
    if (st->dsp_error != RESONA_OK) {
        return;
    }
    st->dsp_handle = st->fx.pack(kPackId);
    if (!st->dsp_handle) {
        st->dsp_error = st->fx.error();
        return;
    }
    st->fx.clear_routes();
    st->fx.connect(st->fx.Guitar, st->dsp_handle);
    st->fx.output(st->dsp_handle);
    st->fx.capture(st->dsp_handle);
    st->dsp_error = st->fx.commit();
    if (st->dsp_error == RESONA_OK) {
        st->fx.enable(st->dsp_handle, true);
        st->dsp_ready = true;
        sync_all_dsp_params(st);
    }
}

static void send_sysex(AppState *st, uint32_t port, const uint8_t *buf, uint32_t len)
{
    if (st->p && st->p->midi_send && len > 0u) {
        st->p->midi_send(port, buf, len);
    }
}

static uint8_t sysex_xor(const uint8_t *buf, uint32_t start, uint32_t end)
{
    uint8_t x = 0u;
    for (uint32_t i = start; i < end; ++i) {
        x ^= (buf[i] & 0x7Fu);
    }
    return x & 0x7Fu;
}

static void handle_sysex(AppState *st, uint32_t port, const uint8_t *data, uint32_t len)
{
    // Custom SysEx prefix: F0 7D 49 54 47 48 ('ITGH') ... F7
    if (len < 8u || data[0] != 0xF0u || data[len - 1u] != 0xF7u) {
        return;
    }
    if (data[1] != 0x7Du || data[2] != 0x49u || data[3] != 0x54u || data[4] != 0x47u || data[5] != 0x48u) {
        return;
    }

    const uint8_t cmd = data[6];
    switch (cmd) {
    case 0x01u: {  // GET_META
        const uint8_t reply[15] = {
            0xF0u, 0x7Du, 0x49u, 0x54u, 0x47u, 0x48u, 0x11u,
            1u,                                          // protocol version
            (uint8_t)kMaxPresets,                        // 32 presets
            (uint8_t)(st->cur_slot & 0x7Fu),             // active slot
            (uint8_t)(st->store.midi_channel & 0x7Fu),   // midi channel (0..16)
            1u, 1u, 1u,                                  // app version 1.1.1
            0xF7u
        };
        send_sysex(st, port, reply, sizeof(reply));
        break;
    }
    case 0x02u: {  // GET_PRESET(slot)
        if (len < 9u || data[7] >= kMaxPresets) {
            const uint8_t err[10] = {0xF0u, 0x7Du, 0x49u, 0x54u, 0x47u, 0x48u, 0x1Fu, 0x02u, 0x02u, 0xF7u};
            send_sysex(st, port, err, sizeof(err));
            return;
        }
        const uint8_t slot = data[7];
        const HarmonizerPreset &pr = (slot == st->cur_slot) ? st->cur : st->store.presets[slot];
        uint8_t reply[32];
        reply[0] = 0xF0u;
        reply[1] = 0x7Du;
        reply[2] = 0x49u;
        reply[3] = 0x54u;
        reply[4] = 0x47u;
        reply[5] = 0x48u;
        reply[6] = 0x12u;
        reply[7] = slot;
        bool ended = false;
        for (uint32_t i = 0u; i < kNameMaxLen; ++i) {
            if (ended || pr.name[i] == '\0') {
                ended = true;
                reply[8u + i] = 0u;
            } else {
                const uint8_t c = (uint8_t)pr.name[i] & 0x7Fu;
                reply[8u + i] = (c >= 0x20u && c <= 0x7Eu) ? c : (uint8_t)' ';
            }
        }
        reply[23] = pr.key1 % 12u;
        reply[24] = pr.key2 % 12u;
        reply[25] = (pr.scale < 4u) ? pr.scale : 0u;
        reply[26] = (pr.interval <= 9u) ? pr.interval : 5u;
        reply[27] = (pr.mix <= 100u) ? pr.mix : 50u;
        reply[28] = (pr.enc2_mode < ENC2_MODE_COUNT) ? pr.enc2_mode : 0u;
        reply[29] = (uint8_t)(clampi((int)pr.detune, -20, 20) + 20);
        reply[30] = sysex_xor(reply, 6u, 30u);
        reply[31] = 0xF7u;
        send_sysex(st, port, reply, sizeof(reply));
        break;
    }
    case 0x03u: {  // SET_PRESET(slot, name[15], params[7], commit, checksum)
        if (len != 33u) {
            const uint8_t err[10] = {0xF0u, 0x7Du, 0x49u, 0x54u, 0x47u, 0x48u, 0x13u, 0x7Fu, 0x02u, 0xF7u};
            send_sysex(st, port, err, sizeof(err));
            return;
        }
        const uint8_t slot = data[7];
        if (slot >= kMaxPresets) {
            const uint8_t err[10] = {0xF0u, 0x7Du, 0x49u, 0x54u, 0x47u, 0x48u, 0x13u, 0x7Fu, 0x02u, 0xF7u};
            send_sysex(st, port, err, sizeof(err));
            return;
        }
        if (data[31] != sysex_xor(data, 6u, 31u)) {
            const uint8_t err[10] = {0xF0u, 0x7Du, 0x49u, 0x54u, 0x47u, 0x48u, 0x13u, slot, 0x01u, 0xF7u};
            send_sysex(st, port, err, sizeof(err));
            return;
        }

        HarmonizerPreset &pr = st->store.presets[slot];
        memset(pr.name, 0, sizeof(pr.name));
        int last_non_space = -1;
        for (uint32_t i = 0u; i < kNameMaxLen; ++i) {
            const uint8_t c = data[8u + i] & 0x7Fu;
            if (c == 0u) {
                break;
            }
            const char safe_c = (c >= 0x20u && c <= 0x7Eu) ? (char)c : ' ';
            pr.name[i] = safe_c;
            if (safe_c != ' ') {
                last_non_space = (int)i;
            }
        }
        if (last_non_space < 0) {
            memcpy(pr.name, "UNTITLED", 8);
            pr.name[8] = '\0';
        } else {
            pr.name[last_non_space + 1] = '\0';
        }

        pr.key1 = data[23] % 12u;
        pr.key2 = data[24] % 12u;
        pr.scale = (data[25] < 4u) ? data[25] : 0u;
        pr.interval = (data[26] <= 9u) ? data[26] : 5u;
        pr.mix = (data[27] <= 100u) ? data[27] : 50u;
        pr.enc2_mode = (data[28] < ENC2_MODE_COUNT) ? data[28] : 0u;
        pr.detune = (int8_t)(clampi((int)data[29], 0, 40) - 20);

        const uint8_t commit = data[30];
        if (commit != 0u) {
            save_store(st);
            set_toast(st, "PRESETS SAVED");
        }
        if (slot == st->cur_slot) {
            load_preset_slot(st, slot);
        } else {
            st->dirty = true;
        }

        const uint8_t ack[10] = {0xF0u, 0x7Du, 0x49u, 0x54u, 0x47u, 0x48u, 0x13u, slot, 0x00u, 0xF7u};
        send_sysex(st, port, ack, sizeof(ack));
        break;
    }
    case 0x04u: {  // SET_META(active_slot, midi_ch, reload_active)
        if (len < 11u) {
            return;
        }
        const uint8_t active_slot = (data[7] < kMaxPresets) ? data[7] : 0u;
        const uint8_t midi_ch = (data[8] <= 16u) ? data[8] : 0u;
        const uint8_t reload = data[9];
        st->store.midi_channel = midi_ch;
        st->store.active_slot = active_slot;
        save_store(st);
        if (reload != 0u) {
            load_preset_slot(st, active_slot);
        }
        set_toast(st, "WEB SYNC SAVED");
        const uint8_t ack[9] = {0xF0u, 0x7Du, 0x49u, 0x54u, 0x47u, 0x48u, 0x14u, 0x00u, 0xF7u};
        send_sysex(st, port, ack, sizeof(ack));
        break;
    }
    case 0x05u: {  // SELECT_SLOT(slot)
        if (len < 9u || data[7] >= kMaxPresets) {
            return;
        }
        const uint8_t slot = data[7];
        load_preset_slot(st, slot);
        save_store(st);
        const uint8_t ack[10] = {0xF0u, 0x7Du, 0x49u, 0x54u, 0x47u, 0x48u, 0x15u, slot, 0x00u, 0xF7u};
        send_sysex(st, port, ack, sizeof(ack));
        break;
    }
    default:
        break;
    }
}

static void handle_midi(AppState *st, uint32_t port, const uint8_t *data, uint32_t len)
{
    if (!data || len < 2u) {
        return;
    }
    if (data[0] == 0xF0u) {
        handle_sysex(st, port, data, len);
        return;
    }
    const uint8_t status = data[0];
    if ((status & 0x80u) == 0u || status >= 0xF0u) {
        return;
    }
    const uint8_t type = status & 0xF0u;
    const uint8_t ch = (status & 0x0Fu) + 1u;  // 1..16
    if (st->store.midi_channel != 0u && st->store.midi_channel != ch) {
        return;
    }

    if (type == 0xC0u) {
        // Program Change 0..31
        const uint8_t slot = data[1] & 0x7Fu;
        if (slot < kMaxPresets) {
            load_preset_slot(st, slot);
        }
    } else if (type == 0xB0u && len >= 3u) {
        const uint8_t cc = data[1] & 0x7Fu;
        const uint8_t val = data[2] & 0x7Fu;
        switch (cc) {
        case 80u:
            set_bypass(st, val < 64u);
            break;
        case 81u:
            set_active_key_idx(st, val >= 64u ? 1u : 0u);
            break;
        case 82u:
            st->cur.key1 = (uint8_t)clampi((int)val, 0, 11);
            if (st->active_key_idx == 0u && st->dsp_ready) {
                st->fx.param(st->dsp_handle, P_KEY, (float)st->cur.key1);
            }
            st->dirty = true;
            break;
        case 83u:
            st->cur.interval = (uint8_t)clampi((int)val, 0, 9);
            if (st->dsp_ready) {
                st->fx.param(st->dsp_handle, P_INTERVAL, (float)st->cur.interval);
            }
            st->dirty = true;
            break;
        case 84u:
            st->cur.mix = (uint8_t)((val * 100u + 63u) / 127u);
            if (st->dsp_ready) {
                st->fx.param(st->dsp_handle, P_MIX, (float)st->cur.mix);
            }
            st->dirty = true;
            break;
        default:
            break;
        }
    }
}

static void adjust_main_param(AppState *st, int delta)
{
    switch (st->focus) {
    case FOCUS_PRESET: {
        int next = ((int)st->cur_slot + delta) % (int)kMaxPresets;
        if (next < 0) next += (int)kMaxPresets;
        load_preset_slot(st, (uint8_t)next);
        break;
    }
    case FOCUS_KEY1: {
        int next = ((int)st->cur.key1 + delta) % 12;
        if (next < 0) next += 12;
        st->cur.key1 = (uint8_t)next;
        if (st->active_key_idx == 0u && st->dsp_ready) {
            st->fx.param(st->dsp_handle, P_KEY, (float)st->cur.key1);
        }
        break;
    }
    case FOCUS_KEY2: {
        int next = ((int)st->cur.key2 + delta) % 12;
        if (next < 0) next += 12;
        st->cur.key2 = (uint8_t)next;
        if (st->active_key_idx == 1u && st->dsp_ready) {
            st->fx.param(st->dsp_handle, P_KEY, (float)st->cur.key2);
        }
        break;
    }
    case FOCUS_SCALE: {
        int next = ((int)st->cur.scale + delta) % 4;
        if (next < 0) next += 4;
        st->cur.scale = (uint8_t)next;
        if (st->dsp_ready) {
            st->fx.param(st->dsp_handle, P_SCALE, (float)(st->cur.scale + 1u));
        }
        break;
    }
    case FOCUS_INTERVAL: {
        int next = clampi((int)st->cur.interval + delta, 0, 9);
        st->cur.interval = (uint8_t)next;
        if (st->dsp_ready) {
            st->fx.param(st->dsp_handle, P_INTERVAL, (float)st->cur.interval);
        }
        break;
    }
    case FOCUS_ENC2_MODE: {
        int next = ((int)st->cur.enc2_mode + delta) % (int)ENC2_MODE_COUNT;
        if (next < 0) next += (int)ENC2_MODE_COUNT;
        st->cur.enc2_mode = (uint8_t)next;
        if (st->cur.enc2_mode != ENC2_KEY_SHIFT && st->active_key_idx != 0u) {
            set_active_key_idx(st, 0u);
        }
        sync_input_policy(st);
        break;
    }
    default:
        break;
    }
    st->dirty = true;
}

static int find_charset_index(char ch)
{
    for (int i = 0; i < kCharsetLen; ++i) {
        if (kCharset[i] == ch) {
            return i;
        }
    }
    return kCharsetLen - 1;  // space
}

static void enter_rename_screen(AppState *st)
{
    memset(st->rename_buf, ' ', kNameMaxLen);
    st->rename_buf[kNameMaxLen] = '\0';
    for (uint32_t i = 0u; i < kNameMaxLen; ++i) {
        if (st->cur.name[i] == '\0') break;
        st->rename_buf[i] = st->cur.name[i];
    }
    st->rename_cursor = 0u;
    st->rename_char_edit = false;
    st->screen = SCR_RENAME;
    st->dirty = true;
}

static void finish_rename(AppState *st)
{
    int end = (int)kNameMaxLen;
    while (end > 0 && st->rename_buf[end - 1] == ' ') {
        --end;
    }
    memset(st->cur.name, 0, sizeof(st->cur.name));
    if (end > 0) {
        memcpy(st->cur.name, st->rename_buf, (size_t)end);
    } else {
        memcpy(st->cur.name, "UNTITLED", 8);
    }
    save_current_to_slot(st, st->cur_slot);
    st->screen = SCR_MAIN;
    st->dirty = true;
}

static void draw_rect_outline(const resona_ui *ui, int32_t x, int32_t y, int32_t w, int32_t h, uint16_t col)
{
    ui->rect(ui->ctx, x, y, w, 1, col);
    ui->rect(ui->ctx, x, y + h - 1, w, 1, col);
    ui->rect(ui->ctx, x, y, 1, h, col);
    ui->rect(ui->ctx, x + w - 1, y, 1, h, col);
}

static void draw_mix_knob(const resona_ui *ui, int32_t cx, int32_t cy, int32_t r, uint8_t mix, bool bypassed)
{
    const float start_deg = 135.0f;
    const float sweep_deg = 270.0f;
    const float deg2rad = RESONA_PI / 180.0f;
    const int steps = 36;
    const float val_ratio = (float)mix * 0.01f;
    const float active_end = start_deg + sweep_deg * val_ratio;

    // Draw background arc and active arc
    for (int i = 0; i < steps; ++i) {
        const float a0 = (start_deg + sweep_deg * ((float)i / (float)steps)) * deg2rad;
        const float a1 = (start_deg + sweep_deg * ((float)(i + 1) / (float)steps)) * deg2rad;
        const float deg_mid = start_deg + sweep_deg * (((float)i + 0.5f) / (float)steps);
        const uint16_t col = (deg_mid <= active_end) ? (bypassed ? COL_MUTED : COL_CYAN) : COL_DARK;

        for (int dr = -2; dr <= 0; ++dr) {
            const float rr = (float)(r + dr);
            const int32_t x0 = cx + (int32_t)(resona_cosf(a0) * rr);
            const int32_t y0 = cy + (int32_t)(resona_sinf(a0) * rr);
            const int32_t x1 = cx + (int32_t)(resona_cosf(a1) * rr);
            const int32_t y1 = cy + (int32_t)(resona_sinf(a1) * rr);
            ui->line(ui->ctx, x0, y0, x1, y1, col);
        }
    }

    // Inner knob circle
    ui->ellipse_fill(ui->ctx, cx, cy, r - 7, r - 7, COL_PANEL);
    ui->ellipse(ui->ctx, cx, cy, r - 7, r - 7, COL_BORDER);

    // Needle
    const float needle_rad = active_end * deg2rad;
    const int32_t nx0 = cx + (int32_t)(resona_cosf(needle_rad) * 5.0f);
    const int32_t ny0 = cy + (int32_t)(resona_sinf(needle_rad) * 5.0f);
    const int32_t nx1 = cx + (int32_t)(resona_cosf(needle_rad) * (float)(r - 9));
    const int32_t ny1 = cy + (int32_t)(resona_sinf(needle_rad) * (float)(r - 9));
    ui->line(ui->ctx, nx0, ny0, nx1, ny1, bypassed ? COL_MUTED : COL_WHITE);
}

static void draw_meter(const resona_ui *ui, int32_t x, int32_t y, const char *lbl, uint32_t lvl)
{
    ui->text(ui->ctx, x, y + 1, 1, COL_MUTED, lbl);
    const int32_t bx = x + 20;
    for (uint32_t i = 0u; i < 9u; ++i) {
        uint16_t col = COL_DARK;
        if (i < lvl) {
            col = (i >= 7u) ? COL_RED : (i >= 5u ? COL_AMBER : COL_GREEN);
        }
        ui->rect(ui->ctx, bx + (int32_t)i * 5, y + 1, 4, 7, col);
    }
}

static void draw_main_screen(AppState *st, const resona_ui *ui)
{
    char buf[48];
    const uint16_t focus_col = st->editing ? COL_EDIT : COL_FOCUS;

    // 1. Header bar (Y: 0..26)
    ui->rect(ui->ctx, 0, 0, 320, 26, COL_HEADER);
    ui->rect(ui->ctx, 0, 26, 320, 1, COL_BORDER);

    st->p->format(buf, sizeof(buf), "%02u %s", (unsigned)(st->cur_slot + 1u), st->cur.name);
    ui->text(ui->ctx, 8, 6, 2, (st->focus == FOCUS_PRESET) ? focus_col : COL_WHITE, buf);
    if (st->focus == FOCUS_PRESET) {
        draw_rect_outline(ui, 4, 2, 204, 22, focus_col);
    }

    uint8_t in_m = 0u, out_m = 0u, cpu_m = 0u;
    if (st->p->meters) {
        st->p->meters(&in_m, &out_m, &cpu_m);
    }
    draw_meter(ui, 248, 3, "IN", in_m);
    draw_meter(ui, 248, 14, "OUT", out_m);

    // 2. Main Area Left: Key, Scale, Interval (X: 8..210, Y: 32..140)
    ui->rect(ui->ctx, 8, 32, 202, 108, COL_PANEL);
    draw_rect_outline(ui, 8, 32, 202, 108, COL_BORDER);

    const uint8_t active_key = (st->active_key_idx == 0u) ? st->cur.key1 : st->cur.key2;
    const uint16_t active_col = st->bypassed ? COL_MUTED : (st->active_key_idx == 0u ? COL_CYAN : COL_AMBER);

    // Large Active Key
    ui->text(ui->ctx, 18, 42, 4, active_col, kKeyNames[active_key]);

    // K1 / K2 sub-boxes
    st->p->format(buf, sizeof(buf), "K1:%s", kKeyNames[st->cur.key1]);
    ui->rect(ui->ctx, 88, 38, 54, 18, (st->active_key_idx == 0u) ? COL_DARK : COL_PANEL);
    draw_rect_outline(ui, 88, 38, 54, 18,
                      (st->focus == FOCUS_KEY1) ? focus_col : ((st->active_key_idx == 0u) ? COL_CYAN : COL_BORDER));
    ui->text(ui->ctx, 93, 43, 1, (st->active_key_idx == 0u) ? COL_WHITE : COL_MUTED, buf);

    st->p->format(buf, sizeof(buf), "K2:%s", kKeyNames[st->cur.key2]);
    ui->rect(ui->ctx, 148, 38, 54, 18, (st->active_key_idx == 1u) ? COL_DARK : COL_PANEL);
    draw_rect_outline(ui, 148, 38, 54, 18,
                      (st->focus == FOCUS_KEY2) ? focus_col : ((st->active_key_idx == 1u) ? COL_AMBER : COL_BORDER));
    ui->text(ui->ctx, 153, 43, 1, (st->active_key_idx == 1u) ? COL_WHITE : COL_MUTED, buf);

    // Scale row
    ui->rect(ui->ctx, 14, 84, 190, 22, COL_DARK);
    if (st->focus == FOCUS_SCALE) {
        draw_rect_outline(ui, 14, 84, 190, 22, focus_col);
    }
    ui->text(ui->ctx, 20, 91, 1, COL_MUTED, "SCALE");
    ui->text(ui->ctx, 68, 88, 2, COL_WHITE, kScaleNames[st->cur.scale]);

    // Interval row
    ui->rect(ui->ctx, 14, 110, 190, 24, COL_DARK);
    if (st->focus == FOCUS_INTERVAL) {
        draw_rect_outline(ui, 14, 110, 190, 24, focus_col);
    }
    ui->text(ui->ctx, 20, 118, 1, COL_MUTED, "HARM");
    ui->text(ui->ctx, 68, 114, 2, st->bypassed ? COL_MUTED : active_col, kIntervalNames[st->cur.interval]);
    if (st->bypassed) {
        ui->rect(ui->ctx, 150, 114, 48, 16, COL_RED);
        ui->text(ui->ctx, 156, 118, 1, COL_WHITE, "BYPASS");
    }

    // 3. Main Area Right: MIX Knob (X: 215..312, Y: 32..140)
    ui->rect(ui->ctx, 215, 32, 97, 108, COL_PANEL);
    draw_rect_outline(ui, 215, 32, 97, 108, COL_BORDER);
    draw_mix_knob(ui, 263, 76, 30, st->cur.mix, st->bypassed);
    st->p->format(buf, sizeof(buf), "MIX %u%%", (unsigned)st->cur.mix);
    ui->text(ui->ctx, 232, 120, 1, COL_WHITE, buf);

    // 4. Footer bar (Y: 146..172)
    ui->rect(ui->ctx, 0, 146, 320, 26, COL_HEADER);
    ui->rect(ui->ctx, 0, 146, 320, 1, COL_BORDER);

    st->p->format(buf, sizeof(buf), "SW:%s", kEnc2ModeNames[st->cur.enc2_mode]);
    if (st->focus == FOCUS_ENC2_MODE) {
        draw_rect_outline(ui, 4, 149, 96, 19, focus_col);
    }
    ui->text(ui->ctx, 10, 155, 1, (st->focus == FOCUS_ENC2_MODE) ? focus_col : COL_CYAN, buf);

    if (!st->dsp_ready) {
        ui->rect(ui->ctx, 106, 149, 208, 19, COL_RED);
        ui->text(ui->ctx, 122, 155, 1, COL_WHITE, "INSTALL ITG HARMONIZER DSP");
    } else if (st->dsp_fault != 0u) {
        ui->rect(ui->ctx, 106, 149, 208, 19, COL_RED);
        st->p->format(buf, sizeof(buf), "DSP FAULT: %u", (unsigned)st->dsp_fault);
        ui->text(ui->ctx, 114, 155, 1, COL_WHITE, buf);
    } else if (st->now_ms < st->toast_until_ms) {
        ui->text(ui->ctx, 114, 155, 1, COL_GREEN, st->toast);
    } else {
        const char *sign = (st->cur.detune > 0) ? "+" : "";
        if (st->store.midi_channel) {
            st->p->format(buf, sizeof(buf), "DETUNE %s%dct  MIDI:%u", sign, (int)st->cur.detune,
                          (unsigned)st->store.midi_channel);
        } else {
            st->p->format(buf, sizeof(buf), "DETUNE %s%dct  MIDI:OMNI", sign, (int)st->cur.detune);
        }
        ui->text(ui->ctx, 112, 155, 1, COL_MUTED, buf);
    }
}

static void draw_menu_screen(AppState *st, const resona_ui *ui)
{
    char buf[48];
    const uint16_t focus_col = st->menu_editing ? COL_EDIT : COL_FOCUS;

    ui->rect(ui->ctx, 0, 0, 320, 26, COL_HEADER);
    ui->text(ui->ctx, 10, 6, 2, COL_CYAN, "PRESET & SETTINGS");
    ui->rect(ui->ctx, 0, 26, 320, 1, COL_BORDER);

    const char *labels[MENU_COUNT] = {
        "RENAME PRESET", "SAVE PRESET", "RELOAD PRESET", "DETUNE", "MIDI CHANNEL", "BACK TO PLAY"
    };

    for (uint32_t i = 0u; i < MENU_COUNT; ++i) {
        const int32_t y = 34 + (int32_t)i * 21;
        const bool sel = ((uint32_t)st->menu_row == i);
        ui->rect(ui->ctx, 12, y, 296, 19, sel ? COL_DARK : COL_PANEL);
        if (sel) {
            draw_rect_outline(ui, 12, y, 296, 19, focus_col);
        }
        ui->text(ui->ctx, 20, y + 6, 1, sel ? COL_WHITE : COL_MUTED, labels[i]);

        if (i == MENU_RENAME) {
            ui->text(ui->ctx, 180, y + 6, 1, COL_CYAN, st->cur.name);
        } else if (i == MENU_SAVE || i == MENU_LOAD) {
            st->p->format(buf, sizeof(buf), "SLOT %02u", (unsigned)(st->cur_slot + 1u));
            ui->text(ui->ctx, 180, y + 6, 1, COL_AMBER, buf);
        } else if (i == MENU_DETUNE) {
            st->p->format(buf, sizeof(buf), "%+d ct", (int)st->cur.detune);
            ui->text(ui->ctx, 180, y + 6, 1, sel ? focus_col : COL_WHITE, buf);
        } else if (i == MENU_MIDI_CH) {
            if (st->store.midi_channel == 0u) {
                st->p->format(buf, sizeof(buf), "OMNI");
            } else {
                st->p->format(buf, sizeof(buf), "CH %u", (unsigned)st->store.midi_channel);
            }
            ui->text(ui->ctx, 180, y + 6, 1, sel ? focus_col : COL_WHITE, buf);
        }
    }
}

static void draw_rename_screen(AppState *st, const resona_ui *ui)
{
    ui->rect(ui->ctx, 0, 0, 320, 26, COL_HEADER);
    ui->text(ui->ctx, 10, 6, 2, COL_AMBER, "RENAME PRESET");
    ui->rect(ui->ctx, 0, 26, 320, 1, COL_BORDER);

    for (uint32_t i = 0u; i < kNameMaxLen; ++i) {
        const int32_t x = 14 + (int32_t)i * 19;
        const int32_t y = 64;
        const bool sel = (i == st->rename_cursor);
        ui->rect(ui->ctx, x, y, 17, 28, sel ? COL_DARK : COL_PANEL);
        draw_rect_outline(ui, x, y, 17, 28,
                          sel ? (st->rename_char_edit ? COL_EDIT : COL_FOCUS) : COL_BORDER);
        char ch_str[2] = {st->rename_buf[i], '\0'};
        ui->text(ui->ctx, x + 3, y + 7, 2, sel ? COL_WHITE : COL_MUTED, ch_str);
    }

    ui->text(ui->ctx, 16, 122, 1, COL_MUTED, "TURN: MOVE/CHAR   CLICK: EDIT/OK");
    ui->text(ui->ctx, 16, 140, 1, COL_CYAN, "LONG PRESS: SAVE & EXIT");
}

static int app_init(void *state, const resona_platform *p)
{
    AppState *st = static_cast<AppState *>(state);
    memset(st, 0, sizeof(*st));
    st->p = p;
    const int splash = resona_startup_splash_apply(p, kItgSplash, sizeof kItgSplash);
    if (splash < 0 && splash != RESONA_ERR_UNSUPPORTED && p && p->log) {
        p->log("ITG Splash: boot animation could not be saved");
    }
    st->dirty = true;

    load_store(st);
    connect_dsp_pack(st);
    load_preset_slot(st, st->store.active_slot);
    sync_input_policy(st);
    return RESONA_OK;
}

static void handle_selector_event(AppState *st, const resona_event &ev)
{
    if (st->screen == SCR_MAIN) {
        if (ev.kind == RESONA_EVENT_TURN) {
            if (st->editing) {
                adjust_main_param(st, ev.value);
            } else {
                int next = ((int)st->focus + ev.value) % (int)FOCUS_COUNT;
                if (next < 0) next += (int)FOCUS_COUNT;
                st->focus = (MainFocus)next;
                st->dirty = true;
            }
        } else if (ev.kind == RESONA_EVENT_CLICK) {
            st->editing = !st->editing;
            st->dirty = true;
        } else if (ev.kind == RESONA_EVENT_LONG) {
            if (st->focus == FOCUS_PRESET) {
                enter_rename_screen(st);
            } else {
                st->screen = SCR_MENU;
                st->menu_row = MENU_RENAME;
                st->menu_editing = false;
                st->dirty = true;
            }
        }
    } else if (st->screen == SCR_MENU) {
        if (ev.kind == RESONA_EVENT_TURN) {
            if (st->menu_editing) {
                if (st->menu_row == MENU_DETUNE) {
                    st->cur.detune = (int8_t)clampi((int)st->cur.detune + ev.value, -20, 20);
                    if (st->dsp_ready) {
                        st->fx.param(st->dsp_handle, P_DETUNE, (float)st->cur.detune);
                    }
                } else if (st->menu_row == MENU_MIDI_CH) {
                    int next = ((int)st->store.midi_channel + ev.value) % 17;
                    if (next < 0) next += 17;
                    st->store.midi_channel = (uint8_t)next;
                    save_store(st);
                }
            } else {
                int next = ((int)st->menu_row + ev.value) % (int)MENU_COUNT;
                if (next < 0) next += (int)MENU_COUNT;
                st->menu_row = (MenuRow)next;
            }
            st->dirty = true;
        } else if (ev.kind == RESONA_EVENT_CLICK) {
            switch (st->menu_row) {
            case MENU_RENAME:
                enter_rename_screen(st);
                break;
            case MENU_SAVE:
                save_current_to_slot(st, st->cur_slot);
                st->screen = SCR_MAIN;
                break;
            case MENU_LOAD:
                load_preset_slot(st, st->cur_slot);
                set_toast(st, "PRESET RELOADED");
                st->screen = SCR_MAIN;
                break;
            case MENU_DETUNE:
            case MENU_MIDI_CH:
                st->menu_editing = !st->menu_editing;
                break;
            case MENU_BACK:
                st->screen = SCR_MAIN;
                break;
            default:
                break;
            }
            st->dirty = true;
        } else if (ev.kind == RESONA_EVENT_LONG) {
            st->screen = SCR_MAIN;
            st->menu_editing = false;
            st->dirty = true;
        }
    } else if (st->screen == SCR_RENAME) {
        if (ev.kind == RESONA_EVENT_TURN) {
            if (st->rename_char_edit) {
                int idx = find_charset_index(st->rename_buf[st->rename_cursor]);
                idx = (idx + ev.value) % kCharsetLen;
                if (idx < 0) idx += kCharsetLen;
                st->rename_buf[st->rename_cursor] = kCharset[idx];
            } else {
                int next = ((int)st->rename_cursor + ev.value) % (int)kNameMaxLen;
                if (next < 0) next += (int)kNameMaxLen;
                st->rename_cursor = (uint8_t)next;
            }
            st->dirty = true;
        } else if (ev.kind == RESONA_EVENT_CLICK) {
            st->rename_char_edit = !st->rename_char_edit;
            st->dirty = true;
        } else if (ev.kind == RESONA_EVENT_LONG) {
            finish_rename(st);
        }
    }
}

static void app_event(void *state, const resona_app_event *e)
{
    AppState *st = static_cast<AppState *>(state);
    st->now_ms = e->time_ms;

    switch (e->kind) {
    case RESONA_APP_EV_INPUT:
        if (e->u.input.input == RESONA_INPUT_SELECTOR) {
            handle_selector_event(st, e->u.input);
        } else if (e->u.input.input == RESONA_INPUT_CUSTOMIZE) {
            if (e->u.input.kind == RESONA_EVENT_TURN) {
                const int next = clampi((int)st->cur.mix + e->u.input.value, 0, 100);
                st->cur.mix = (uint8_t)next;
                if (st->dsp_ready) {
                    st->fx.param(st->dsp_handle, P_MIX, (float)st->cur.mix);
                }
                st->dirty = true;
            } else if (!st->has_ev_key &&
                       (e->u.input.kind == RESONA_EVENT_CLICK || e->u.input.kind == RESONA_EVENT_LONG)) {
                if (st->cur.enc2_mode == ENC2_KEY_SHIFT) {
                    set_active_key_idx(st, st->active_key_idx == 0u ? 1u : 0u);
                } else {
                    set_bypass(st, !st->bypassed);
                }
            }
        }
        break;

    case RESONA_APP_EV_KEY:
        if (e->u.key.key >= 1u) {  // ENC2 push (1) or footswitch (2..)
            st->has_ev_key = true;
            if (st->cur.enc2_mode == ENC2_TOGGLE) {
                if (e->u.key.down) {
                    set_bypass(st, !st->bypassed);
                }
            } else if (st->cur.enc2_mode == ENC2_MOMENTARY1) {
                set_bypass(st, e->u.key.down == 0u);
            } else if (st->cur.enc2_mode == ENC2_KEY_SHIFT) {
                if (e->u.key.down) {
                    set_active_key_idx(st, st->active_key_idx == 0u ? 1u : 0u);
                }
            }
        }
        break;

    case RESONA_APP_EV_MIDI:
        handle_midi(st, e->u.midi.port, e->u.midi.data, e->u.midi.len);
        break;

    case RESONA_APP_EV_CHANGED:
        if (e->u.changed.what == RESONA_CHANGED_MODELS) {
            connect_dsp_pack(st);
            st->dirty = true;
        }
        break;

    case RESONA_APP_EV_AUDIO:
        if (st->dsp_ready) {
            sync_all_dsp_params(st);
        }
        st->dirty = true;
        break;

    default:
        break;
    }
}

static void app_frame(void *state, uint32_t ms)
{
    AppState *st = static_cast<AppState *>(state);
    st->now_ms = ms;

    if (st->dsp_ready) {
        resona_effect_info info;
        if (st->fx.info(st->dsp_handle, &info) == RESONA_OK) {
            st->dsp_fault = info.fault;
        }
    }

    resona_ui *ui = st->p->screen_begin(nullptr, nullptr);
    if (!ui) {
        return;
    }

    ui->clear(ui->ctx, COL_BG);

    if (st->screen == SCR_MAIN) {
        draw_main_screen(st, ui);
    } else if (st->screen == SCR_MENU) {
        draw_menu_screen(st, ui);
    } else {
        draw_rename_screen(st, ui);
    }

    st->p->screen_present(0, 0, 320, 172);
    st->dirty = false;
}

const resona_app kApp = {
    RESONA_PLATFORM_VERSION,
    sizeof(resona_app),
    "org.itg.harmonizer-box",
    "ITG Harmonizer",
    "1.1.1",
    sizeof(AppState),
    16384u,
    app_init,
    app_event,
    app_frame,
};

}  // namespace

extern "C" RESONA_EXPORT const resona_app *resona_app_get(void)
{
    return &kApp;
}

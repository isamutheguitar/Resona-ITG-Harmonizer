// ITG Harmonizer SysEx protocol (USB / BLE MIDI).
// Prefix: F0 7D 49 54 47 48 ('ITGH') ... F7 (never starts with reserved F0 7D 4E 43)

export const SYSEX_HEADER = Object.freeze([0xF0, 0x7D, 0x49, 0x54, 0x47, 0x48]);
export const MAX_PRESETS = 32;
export const MAX_NAME_LEN = 15;

export const KEYS = Object.freeze(["C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"]);
export const SCALES = Object.freeze(["MAJOR", "NAT MINOR", "HARM MIN", "MEL MINOR"]);
export const INTERVALS = Object.freeze(["-1 OCT", "-6TH", "-5TH", "-4TH", "-3RD", "+3RD", "+4TH", "+5TH", "+6TH", "+1 OCT"]);
export const ENC2_MODES = Object.freeze(["TOGGLE", "MOM-ON", "KEY1/2"]);
export const CHARSET_RE = /[^A-Z0-9\-_ /]/g;

export const CMD = Object.freeze({
  GET_META: 0x01,
  GET_PRESET: 0x02,
  SET_PRESET: 0x03,
  SET_META: 0x04,
  SELECT_SLOT: 0x05,
});

export const REPLY = Object.freeze({
  META: 0x11,
  PRESET: 0x12,
  SET_PRESET_ACK: 0x13,
  SET_META_ACK: 0x14,
  SELECT_SLOT_ACK: 0x15,
  ERROR: 0x1F,
});

export function xorChecksum(bytes, start, end) {
  let x = 0;
  for (let i = start; i < end; i++) x ^= (bytes[i] & 0x7F);
  return x & 0x7F;
}

export function sanitizeName(name) {
  const up = String(name || "").toUpperCase().replace(CHARSET_RE, " ").trim().slice(0, MAX_NAME_LEN);
  return up || "UNTITLED";
}

export function clampInt(v, lo, hi, fallback) {
  const n = Number(v);
  if (!Number.isFinite(n)) return fallback;
  const r = Math.round(n);
  return r < lo ? lo : (r > hi ? hi : r);
}

export function isItghSysex(data) {
  if (!data || data.length < 8 || data[0] !== 0xF0 || data[data.length - 1] !== 0xF7) return false;
  for (let i = 0; i < SYSEX_HEADER.length; i++) {
    if (data[i] !== SYSEX_HEADER[i]) return false;
  }
  return true;
}

export const encodeGetMeta = () => new Uint8Array([...SYSEX_HEADER, CMD.GET_META, 0xF7]);

export const encodeGetPreset = (slot) => new Uint8Array([...SYSEX_HEADER, CMD.GET_PRESET, clampInt(slot, 0, 31, 0), 0xF7]);

export const encodeSelectSlot = (slot) => new Uint8Array([...SYSEX_HEADER, CMD.SELECT_SLOT, clampInt(slot, 0, 31, 0), 0xF7]);

export const encodeSetMeta = (activeSlot, midiChannel, reloadActive = true) => new Uint8Array([
  ...SYSEX_HEADER,
  CMD.SET_META,
  clampInt(activeSlot, 0, 31, 0),
  clampInt(midiChannel, 0, 16, 0),
  reloadActive ? 1 : 0,
  0xF7,
]);

export function encodeSetPreset(preset, commit = false) {
  const slot = clampInt(preset.slot, 0, 31, 0);
  const name = sanitizeName(preset.name);
  const out = new Uint8Array(33);
  out.set(SYSEX_HEADER, 0);
  out[6] = CMD.SET_PRESET;
  out[7] = slot;
  for (let i = 0; i < MAX_NAME_LEN; i++) {
    out[8 + i] = i < name.length ? (name.charCodeAt(i) & 0x7F) : 0;
  }
  out[23] = clampInt(preset.key1, 0, 11, 0);
  out[24] = clampInt(preset.key2, 0, 11, 7);
  out[25] = clampInt(preset.scale, 0, 3, 0);
  out[26] = clampInt(preset.interval, 0, 9, 5);
  out[27] = clampInt(preset.mix, 0, 100, 50);
  out[28] = clampInt(preset.enc2_mode, 0, 2, 0);
  out[29] = clampInt(preset.detune, -20, 20, 0) + 20;
  out[30] = commit ? 1 : 0;
  out[31] = xorChecksum(out, 6, 31);
  out[32] = 0xF7;
  return out;
}

export function decodeReply(data) {
  if (!isItghSysex(data)) return null;
  const cmd = data[6];
  if (cmd === REPLY.META && data.length >= 15) {
    return {
      type: "meta",
      protoVer: data[7],
      presetCount: data[8],
      activeSlot: data[9],
      midiChannel: data[10],
      appVersion: `${data[11]}.${data[12]}.${data[13]}`,
    };
  }
  if (cmd === REPLY.PRESET && data.length >= 32) {
    if (data[30] !== xorChecksum(data, 6, 30)) {
      return { type: "error", message: `Slot ${data[7] + 1}: Checksum error` };
    }
    let name = "";
    for (let i = 0; i < MAX_NAME_LEN; i++) {
      const c = data[8 + i];
      if (c === 0) break;
      name += String.fromCharCode(c);
    }
    return {
      type: "preset",
      preset: {
        slot: data[7],
        name: sanitizeName(name),
        key1: data[23] % 12,
        key2: data[24] % 12,
        scale: clampInt(data[25], 0, 3, 0),
        interval: clampInt(data[26], 0, 9, 5),
        mix: clampInt(data[27], 0, 100, 50),
        enc2_mode: clampInt(data[28], 0, 2, 0),
        detune: clampInt(data[29], 0, 40, 20) - 20,
      },
    };
  }
  if (cmd === REPLY.SET_PRESET_ACK && data.length >= 10) {
    return { type: "set_preset_ack", slot: data[7], status: data[8] };
  }
  if (cmd === REPLY.SET_META_ACK && data.length >= 9) {
    return { type: "set_meta_ack", status: data[7] };
  }
  if (cmd === REPLY.SELECT_SLOT_ACK && data.length >= 10) {
    return { type: "select_slot_ack", slot: data[7], status: data[8] };
  }
  if (cmd === REPLY.ERROR && data.length >= 10) {
    return { type: "error", op: data[7], code: data[8], message: `Device error (op=${data[7]}, code=${data[8]})` };
  }
  return null;
}

export function makeDefaultPresets() {
  const defaults = ["SOLO LEAD", "DUAL 3RD", "POWER 5TH", "OCTAVE UP", "OCTAVE DOWN", "THICK CHORUS"];
  return Array.from({ length: MAX_PRESETS }, (_, i) => ({
    slot: i,
    name: i < 6 ? defaults[i] : `PRESET ${String(i + 1).padStart(2, "0")}`,
    key1: 0,
    key2: 7,
    scale: 0,
    interval: i === 2 ? 7 : i === 3 ? 9 : i === 4 ? 0 : 5,
    mix: i === 5 ? 35 : 50,
    enc2_mode: 0,
    detune: i === 5 ? 10 : 0,
  }));
}

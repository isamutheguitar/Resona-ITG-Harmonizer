import {
  MAX_PRESETS, KEYS, SCALES, INTERVALS, ENC2_MODES,
  decodeReply, encodeGetMeta, encodeGetPreset, encodeSetPreset, encodeSetMeta, encodeSelectSlot,
  makeDefaultPresets, sanitizeName, clampInt,
} from './protocol.js';

export class HarmonizerEditorState extends EventTarget {
  connected = false;
  busy = false;
  transport = null;
  appVersion = '';
  activeSlot = 0;
  midiChannel = 0;
  selectedSlot = 0;
  presets = makeDefaultPresets();
  _pending = null;

  _emit(type = 'change', detail = undefined) {
    this.dispatchEvent(new CustomEvent(type, { detail }));
  }

  receive(bytes) {
    const msg = decodeReply(bytes);
    if (!msg) return;
    if (msg.type === 'error') {
      if (this._pending) {
        const p = this._pending;
        this._pending = null;
        p.reject(new Error(msg.message));
      }
      return;
    }
    if (this._pending && this._pending.expect === msg.type) {
      const p = this._pending;
      this._pending = null;
      p.resolve(msg);
    }
  }

  async _sendAndWait(packet, expect, timeoutMs = 1500, retries = 3) {
    let lastErr = null;
    for (let attempt = 0; attempt < retries; attempt++) {
      try {
        const res = await this._sendOnce(packet, expect, timeoutMs);
        await new Promise((r) => setTimeout(r, 8));
        return res;
      } catch (e) {
        lastErr = e;
        if (!this.connected || attempt === retries - 1) throw e;
        await new Promise((r) => setTimeout(r, 40));
      }
    }
    throw lastErr;
  }

  _sendOnce(packet, expect, timeoutMs) {
    if (!this.connected || !this.transport) {
      return Promise.reject(new Error('Resona Box に接続されていません。'));
    }
    if (this._pending) {
      return Promise.reject(new Error('通信中です。完了までお待ちください。'));
    }
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this._pending = null;
        reject(new Error('実機から応答がありません。ITG Harmonizer v1.1.0 以降が起動しているか確認してください。'));
      }, timeoutMs);
      this._pending = {
        expect,
        resolve: (v) => { clearTimeout(timer); resolve(v); },
        reject: (e) => { clearTimeout(timer); reject(e); },
      };
      Promise.resolve(this.transport.send(packet)).catch((e) => {
        if (this._pending) {
          clearTimeout(timer);
          this._pending = null;
          reject(e);
        }
      });
    });
  }

  async readAllFromDevice(onProgress) {
    this.busy = true;
    this._emit('busy');
    try {
      const meta = await this._sendAndWait(encodeGetMeta(), 'meta');
      this.appVersion = meta.appVersion;
      this.activeSlot = clampInt(meta.activeSlot, 0, MAX_PRESETS - 1, 0);
      this.midiChannel = clampInt(meta.midiChannel, 0, 16, 0);
      this.selectedSlot = this.activeSlot;

      const list = [];
      for (let i = 0; i < MAX_PRESETS; i++) {
        const r = await this._sendAndWait(encodeGetPreset(i), 'preset');
        list.push(r.preset);
        onProgress?.(i + 1, MAX_PRESETS);
      }
      this.presets = list;
      this._emit('change');
      return { meta, presets: list };
    } finally {
      this.busy = false;
      this._emit('busy');
    }
  }

  async writeAllToDevice(onProgress) {
    this.busy = true;
    this._emit('busy');
    try {
      for (let i = 0; i < MAX_PRESETS; i++) {
        const commit = false;
        const ack = await this._sendAndWait(encodeSetPreset(this.presets[i], commit), 'set_preset_ack');
        if (ack.status !== 0) {
          throw new Error(`スロット ${i + 1} の書き込みが拒否されました (status=${ack.status})`);
        }
        onProgress?.(i + 1, MAX_PRESETS);
      }
      await this._sendAndWait(encodeSetMeta(this.activeSlot, this.midiChannel, true), 'set_meta_ack');
      this._emit('change');
    } finally {
      this.busy = false;
      this._emit('busy');
    }
  }

  async writeSinglePreset(slot) {
    this.busy = true;
    this._emit('busy');
    try {
      const ack = await this._sendAndWait(encodeSetPreset(this.presets[slot], true), 'set_preset_ack');
      if (ack.status !== 0) {
        throw new Error(`スロット ${slot + 1} の書き込みが拒否されました (status=${ack.status})`);
      }
      this._emit('change');
    } finally {
      this.busy = false;
      this._emit('busy');
    }
  }

  async selectSlotOnDevice(slot) {
    const r = await this._sendAndWait(encodeSelectSlot(slot), 'select_slot_ack');
    this.activeSlot = r.slot;
    this.selectedSlot = r.slot;
    this._emit('change');
  }

  toExportObject() {
    return {
      format: 'itg-harmonizer-presets',
      version: 1,
      appId: 'org.itg.harmonizer-box',
      appVersion: this.appVersion || '1.1.0',
      exportedAt: new Date().toISOString(),
      activeSlot: this.activeSlot,
      midiChannel: this.midiChannel,
      presets: this.presets.map((p) => ({
        slot: p.slot + 1,
        name: sanitizeName(p.name),
        key1: KEYS[p.key1] ?? 'C',
        key1Index: p.key1,
        key2: KEYS[p.key2] ?? 'G',
        key2Index: p.key2,
        scale: SCALES[p.scale] ?? 'MAJOR',
        scaleIndex: p.scale,
        interval: INTERVALS[p.interval] ?? '+3RD',
        intervalIndex: p.interval,
        mix: p.mix,
        enc2Mode: ENC2_MODES[p.enc2_mode] ?? 'TOGGLE',
        enc2ModeIndex: p.enc2_mode,
        detune: p.detune,
      })),
    };
  }

  loadFromExportObject(obj) {
    if (!obj || !Array.isArray(obj.presets) || obj.presets.length === 0) {
      throw new Error('有効な ITG Harmonizer プリセット JSON ではありません。');
    }
    const base = makeDefaultPresets();
    for (let idx = 0; idx < obj.presets.length; idx++) {
      const raw = obj.presets[idx];
      if (!raw || typeof raw !== 'object') continue;
      const slot = raw.slot != null ? clampInt(Number(raw.slot) - 1, 0, 31, idx) : clampInt(idx, 0, 31, idx);
      const resolveIdx = (idxVal, strVal, table, fallback) => {
        if (idxVal != null && Number.isFinite(Number(idxVal))) return clampInt(idxVal, 0, table.length - 1, fallback);
        if (typeof strVal === 'string') {
          const found = table.indexOf(strVal.trim().toUpperCase());
          if (found >= 0) return found;
        }
        return fallback;
      };
      base[slot] = {
        slot,
        name: sanitizeName(raw.name),
        key1: resolveIdx(raw.key1Index, raw.key1, KEYS, 0),
        key2: resolveIdx(raw.key2Index, raw.key2, KEYS, 7),
        scale: resolveIdx(raw.scaleIndex, raw.scale, SCALES, 0),
        interval: resolveIdx(raw.intervalIndex, raw.interval, INTERVALS, 5),
        mix: clampInt(raw.mix, 0, 100, 50),
        enc2_mode: resolveIdx(raw.enc2ModeIndex ?? raw.enc2_mode, raw.enc2Mode, ENC2_MODES, 0),
        detune: clampInt(raw.detune, -20, 20, 0),
      };
    }
    this.presets = base;
    if (obj.activeSlot != null) this.activeSlot = clampInt(obj.activeSlot, 0, 31, 0);
    if (obj.midiChannel != null) this.midiChannel = clampInt(obj.midiChannel, 0, 16, 0);
    this.selectedSlot = this.activeSlot;
    this._emit('change');
  }

  disconnect() {
    if (this._pending) {
      this._pending.reject(new Error('Resona Box が切断されました。'));
      this._pending = null;
    }
    this.connected = false;
    this.busy = false;
    this.transport = null;
    this._emit('change');
  }
}

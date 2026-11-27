import './creator.js';
import './identity.js';
import {
  CMD, MAX_PRESETS, SYSEX_HEADER,
  encodeGetPreset, encodeGetMeta, encodeSetPreset, encodeSetMeta, encodeSelectSlot,
  makeDefaultPresets, xorChecksum, isItghSysex,
} from './protocol.js';

function createDemoTransport(onMessage) {
  let activeSlot = 0;
  let midiChannel = 0;
  const presets = makeDefaultPresets();

  const reply = (arr) => queueMicrotask(() => onMessage(new Uint8Array(arr)));

  return {
    transport: 'demo',
    send: async (bytes) => {
      if (!isItghSysex(bytes)) return;
      const cmd = bytes[6];
      if (cmd === CMD.GET_META) {
        reply([...SYSEX_HEADER, 0x11, 1, MAX_PRESETS, activeSlot, midiChannel, 1, 1, 0, 0xF7]);
      } else if (cmd === CMD.GET_PRESET) {
        const slot = bytes[7];
        const p = presets[slot] || presets[0];
        const out = new Uint8Array(32);
        out.set(SYSEX_HEADER, 0);
        out[6] = 0x12;
        out[7] = slot;
        for (let i = 0; i < 15; i++) out[8 + i] = i < p.name.length ? p.name.charCodeAt(i) : 0;
        out[23] = p.key1;
        out[24] = p.key2;
        out[25] = p.scale;
        out[26] = p.interval;
        out[27] = p.mix;
        out[28] = p.enc2_mode;
        out[29] = p.detune + 20;
        out[30] = xorChecksum(out, 6, 30);
        out[31] = 0xF7;
        reply(out);
      } else if (cmd === CMD.SET_PRESET && bytes.length === 33) {
        const slot = bytes[7];
        let name = '';
        for (let i = 0; i < 15 && bytes[8 + i] !== 0; i++) name += String.fromCharCode(bytes[8 + i]);
        presets[slot] = {
          slot,
          name: name || 'UNTITLED',
          key1: bytes[23],
          key2: bytes[24],
          scale: bytes[25],
          interval: bytes[26],
          mix: bytes[27],
          enc2_mode: bytes[28],
          detune: bytes[29] - 20,
        };
        reply([...SYSEX_HEADER, 0x13, slot, 0, 0xF7]);
      } else if (cmd === CMD.SET_META && bytes.length >= 11) {
        activeSlot = bytes[7];
        midiChannel = bytes[8];
        reply([...SYSEX_HEADER, 0x14, 0, 0xF7]);
      } else if (cmd === CMD.SELECT_SLOT) {
        activeSlot = bytes[7];
        reply([...SYSEX_HEADER, 0x15, activeSlot, 0, 0xF7]);
      }
    },
    close() {},
  };
}

export async function listMidiPorts() {
  if (!navigator.requestMIDIAccess) {
    throw Error('お使いのブラウザは Web MIDI に非対応です。Chrome または Edge をご使用ください。');
  }
  const access = await navigator.requestMIDIAccess({ sysex: true });
  const inputs = [...access.inputs.values()].filter((p) => p.state !== 'disconnected');
  const outputs = [...access.outputs.values()].filter((p) => p.state !== 'disconnected');
  return { access, inputs, outputs };
}

export async function openDevice(target, onMessage, onDisconnect, { inputId, outputId } = {}) {
  if (new URLSearchParams(location.search).get('demo') === '1') {
    return createDemoTransport(onMessage);
  }
  const { access, inputs, outputs } = await listMidiPorts();
  const matchIn = inputs.filter((p) => (inputId ? p.id === inputId : /resona\s*box/i.test(p.name)));
  const matchOut = outputs.filter((p) => (outputId ? p.id === outputId : /resona\s*box/i.test(p.name)));
  if (!matchIn.length || !matchOut.length) {
    throw Error('Resona Box の MIDI ポートが見つかりません。USB接続とブラウザの MIDI/SysEx 許可を確認してください。');
  }
  const input = matchIn[0];
  const output = matchOut[0];

  // Verify ITG Harmonizer via ResonaBridge if available, or fallback cleanly on custom SysEx ping
  const client = new ResonaBridge.Client((bytes) => output.send(bytes));
  let activeHandler = (event) => {
    client.handleMessage(event.data);
  };
  input.onmidimessage = (event) => activeHandler(event);
  try {
    const identity = await client.identify();
    if (identity.mode !== 'app' || identity.appId !== target.appId) {
      throw Error(`実機で ${target.appId} が起動していません（現在: ${identity.appName || identity.mode}）。`);
    }
  } finally {
    client.close();
  }

  activeHandler = (event) => onMessage(event.data);
  access.onstatechange = () => {
    if (input.state === 'disconnected' || output.state === 'disconnected') onDisconnect();
  };
  return {
    transport: window.CreatorHost ? 'native' : 'web-midi',
    portName: output.name,
    send: (bytes) => output.send(bytes),
    close() {
      input.onmidimessage = null;
      access.onstatechange = null;
    },
  };
}

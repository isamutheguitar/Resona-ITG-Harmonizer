import {
  KEYS, SCALES, INTERVALS, ENC2_MODES,
  sanitizeName, clampInt,
} from '../shared/protocol.js';
import { openDevice } from '../shared/device.js';
import { target } from '../shared/target.js';
import { HarmonizerEditorState } from '../shared/state.js';

const I18N = {
  en: {
    btnConnect: 'Connect Resona Box',
    btnDemo: 'Demo',
    btnRead: 'Read 32 Presets from Box',
    btnWriteAll: 'Write All 32 to Box',
    lblFilename: 'Filename:',
    btnRefreshName: 'Timestamp',
    btnSaveJson: 'Save As (JSON)',
    btnLoadJson: 'Load JSON',
    lblActiveSlot: 'Active Slot:',
    hintBackup: 'Back up as JSON before updating or reinstalling the Box App, then write presets back anytime.',
    listHeading: 'Presets (01 - 32)',
    listSubhint: '★ = Active on Box · Click to edit · Double-click to switch on Box',
    btnAudition: 'Select on Box',
    btnWriteOne: 'Save This Slot to Box',
    lblPresetName: 'Preset Name (max 15 chars: A-Z 0-9 - _ /)',
    lblKey1: 'Key 1 (Cyan)',
    lblKey2: 'Key 2 (Amber)',
    lblScale: 'Scale',
    lblInterval: 'Harmony Interval',
    lblEnc2: 'ENC2 Switch Mode',
    lblMix: 'Mix:',
    lblDetune: 'Detune:',
    statusNotConnected: 'Not Connected',
    statusConnecting: 'Connecting...',
    statusDemo: 'Demo Mode',
    statusConnected: (p) => `Connected (${p || 'USB MIDI'})`,
    statusDisconnected: 'Disconnected',
    statusError: 'Connection Error',
    editHeading: (slotStr) => `Edit Slot ${slotStr}`,
    starTitle: 'Currently active slot on Resona Box',
    confirmWriteAll: 'Write all 32 presets and MIDI settings to Resona Box and save to flash?',
    logConnecting: (s) => `${s} — Reading 32 presets from device...`,
    logReadDoneMeta: (ver, slotStr) => `Loaded: ITG Harmonizer v${ver} (Active Slot ${slotStr})`,
    logReadingAll: 'Reading all 32 presets from device...',
    logReadDone: 'Loaded all 32 presets.',
    logReadErr: (m) => `Read error: ${m}`,
    logWritingAll: 'Writing all 32 presets to device...',
    logWriteDone: 'Wrote and saved all 32 presets to Resona Box.',
    logWriteErr: (m) => `Write error: ${m}`,
    logWriteOneDone: (slotStr, name) => `Saved Slot ${slotStr} (${name}) to Resona Box.`,
    logSaveErr: (m) => `Save error: ${m}`,
    logSwitchDone: (slotStr, name) => `Switched active slot on device to ${slotStr}${name ? ` (${name})` : ''}.`,
    logSwitchErr: (m) => `Switch error: ${m}`,
    logDisconnected: 'Resona Box was disconnected.',
    logErr: (m) => `Error: ${m}`,
    logSavedFile: (n) => `Saved to PC: ${n}`,
    logDownloadedFile: (n) => `Downloaded JSON: ${n}`,
    logLoadedJson: (n) => `Loaded JSON (${n}). Click "Write All 32 to Box" to restore to device.`,
    logLoadJsonErr: (m) => `JSON load error: ${m}`,
  },
  jp: {
    btnConnect: 'Resona Box に接続',
    btnDemo: 'デモ起動',
    btnRead: '実機から32プリセット読込',
    btnWriteAll: '全32プリセットを実機へ書き戻す',
    lblFilename: '保存ファイル名:',
    btnRefreshName: '日時更新',
    btnSaveJson: '名前を付けて保存 (JSON)',
    btnLoadJson: 'PCからJSON読込',
    lblActiveSlot: '実機選択中:',
    hintBackup: '※JSON保存後にBox Appを更新・再インストールしても「PCからJSON読込 → 全32プリセットを実機へ書き戻す」で復元できます。',
    listHeading: 'プリセット一覧 (01 - 32)',
    listSubhint: '★ = 実機で選択中 · クリックで編集 · ダブルクリックで実機切替',
    btnAudition: '実機でこのスロットを選択',
    btnWriteOne: 'この1スロットだけ実機保存',
    lblPresetName: 'プリセット名 (最大15文字・半角英数 / - _ /)',
    lblKey1: 'Key 1 (シアン)',
    lblKey2: 'Key 2 (アンバー)',
    lblScale: 'スケール (Scale)',
    lblInterval: 'ハモリ度数 (Interval)',
    lblEnc2: 'ENC2 スイッチ動作',
    lblMix: 'ミックス (Mix):',
    lblDetune: 'デチューン (Detune):',
    statusNotConnected: '未接続',
    statusConnecting: '接続中...',
    statusDemo: 'デモ接続中',
    statusConnected: (p) => `接続済み (${p || 'USB MIDI'})`,
    statusDisconnected: '切断されました',
    statusError: '接続エラー',
    editHeading: (slotStr) => `Slot ${slotStr} 編集`,
    starTitle: 'Resona Box 実機で現在選択中のスロット',
    confirmWriteAll: '現在の32プリセットとMIDI設定を Resona Box 実機へ書き戻してフラッシュ保存しますか？',
    logConnecting: (s) => `${s} — 実機から32プリセットを読み込みます...`,
    logReadDoneMeta: (ver, slotStr) => `読込完了: ITG Harmonizer v${ver} (Active Slot ${slotStr})`,
    logReadingAll: '実機から全32プリセットを読み込み中...',
    logReadDone: '全32プリセットを読み込みました。',
    logReadErr: (m) => `読込エラー: ${m}`,
    logWritingAll: '全32プリセットを実機へ書き込み中...',
    logWriteDone: '全32プリセットの実機書き戻しと保存が完了しました。',
    logWriteErr: (m) => `書き戻しエラー: ${m}`,
    logWriteOneDone: (slotStr, name) => `Slot ${slotStr} (${name}) を実機に保存しました。`,
    logSaveErr: (m) => `保存エラー: ${m}`,
    logSwitchDone: (slotStr, name) => `実機のスロットを ${slotStr}${name ? ` (${name})` : ''} に切り替えました。`,
    logSwitchErr: (m) => `切替エラー: ${m}`,
    logDisconnected: 'Resona Box が切断されました。',
    logErr: (m) => `エラー: ${m}`,
    logSavedFile: (n) => `PC に保存しました: ${n}`,
    logDownloadedFile: (n) => `PC にダウンロード保存しました: ${n}`,
    logLoadedJson: (n) => `JSON を読み込みました (${n})。「全32プリセットを実機へ書き戻す」で実機へ反映できます。`,
    logLoadJsonErr: (m) => `JSON 読込エラー: ${m}`,
  },
};

let lang = 'en';
try {
  const savedLang = localStorage.getItem('itg_harmonizer_lang');
  if (savedLang === 'jp' || savedLang === 'en') lang = savedLang;
} catch {}

const t = (key, ...args) => {
  const entry = I18N[lang]?.[key] ?? I18N.en[key];
  return typeof entry === 'function' ? entry(...args) : entry;
};

const state = new HarmonizerEditorState();
let device = null;
let opening = false;
let connState = 'disconnected'; // 'disconnected' | 'connecting' | 'connected' | 'error'

const el = {
  btnLangEn: document.querySelector('#btn-lang-en'),
  btnLangJp: document.querySelector('#btn-lang-jp'),
  status: document.querySelector('#status'),
  btnConnect: document.querySelector('#btn-connect'),
  btnDemo: document.querySelector('#btn-demo'),
  btnRead: document.querySelector('#btn-read'),
  btnWriteAll: document.querySelector('#btn-write-all'),
  saveFilename: document.querySelector('#save-filename'),
  btnRefreshName: document.querySelector('#btn-refresh-name'),
  btnSaveJson: document.querySelector('#btn-save-json'),
  btnLoadJson: document.querySelector('#btn-load-json'),
  fileInput: document.querySelector('#file-input'),
  progressWrap: document.querySelector('#progress-wrap'),
  progressFill: document.querySelector('#progress-fill'),
  progressText: document.querySelector('#progress-text'),
  globalMidiCh: document.querySelector('#global-midi-ch'),
  metaActiveSlot: document.querySelector('#meta-active-slot'),
  tbody: document.querySelector('#preset-tbody'),
  editorHeading: document.querySelector('#editor-heading'),
  btnAudition: document.querySelector('#btn-audition'),
  btnWriteOne: document.querySelector('#btn-write-one'),
  edName: document.querySelector('#ed-name'),
  edKey1: document.querySelector('#ed-key1'),
  edKey2: document.querySelector('#ed-key2'),
  edScale: document.querySelector('#ed-scale'),
  edInterval: document.querySelector('#ed-interval'),
  edEnc2: document.querySelector('#ed-enc2'),
  edMix: document.querySelector('#ed-mix'),
  edMixVal: document.querySelector('#ed-mix-val'),
  edDetune: document.querySelector('#ed-detune'),
  edDetuneVal: document.querySelector('#ed-detune-val'),
  logBox: document.querySelector('#log-box'),
};

function makeDefaultFilename() {
  const d = new Date();
  const pad = (n) => String(n).padStart(2, '0');
  return `ITG_Harmonizer_${d.getFullYear()}${pad(d.getMonth() + 1)}${pad(d.getDate())}_${pad(d.getHours())}${pad(d.getMinutes())}${pad(d.getSeconds())}.json`;
}

function log(msg) {
  const time = new Date().toLocaleTimeString(lang === 'jp' ? 'ja-JP' : 'en-US', { hour12: false });
  el.logBox.textContent = `[${time}] ${msg}\n` + el.logBox.textContent;
}

function setProgress(cur, total) {
  el.progressWrap.hidden = cur == null;
  if (cur != null) {
    el.progressFill.style.width = `${Math.round((cur / total) * 100)}%`;
    el.progressText.textContent = `${cur} / ${total}`;
  }
}

function applyLanguage() {
  document.documentElement.lang = lang === 'jp' ? 'ja' : 'en';
  el.btnLangEn.classList.toggle('active', lang === 'en');
  el.btnLangJp.classList.toggle('active', lang === 'jp');
  document.querySelectorAll('[data-i18n]').forEach((node) => {
    const key = node.getAttribute('data-i18n');
    if (key && I18N[lang][key] != null) node.textContent = I18N[lang][key];
  });
  updateStatusBadge();
  render();
}

function updateStatusBadge() {
  if (connState === 'connecting') {
    el.status.className = 'status-badge';
    el.status.textContent = t('statusConnecting');
  } else if (connState === 'connected' && device) {
    el.status.className = 'status-badge ok';
    el.status.textContent = device.transport === 'demo' ? t('statusDemo') : t('statusConnected', device.portName);
  } else if (connState === 'error') {
    el.status.className = 'status-badge err';
    el.status.textContent = t('statusError');
  } else {
    el.status.className = 'status-badge';
    el.status.textContent = t('statusNotConnected');
  }
}

function setLang(nextLang) {
  lang = nextLang === 'jp' ? 'jp' : 'en';
  try { localStorage.setItem('itg_harmonizer_lang', lang); } catch {}
  applyLanguage();
}

el.btnLangEn.addEventListener('click', () => setLang('en'));
el.btnLangJp.addEventListener('click', () => setLang('jp'));

function fillSelect(select, items, labelFn = (x) => x) {
  select.innerHTML = '';
  items.forEach((item, idx) => {
    const opt = document.createElement('option');
    opt.value = String(idx);
    opt.textContent = labelFn(item, idx);
    select.appendChild(opt);
  });
}

fillSelect(el.edKey1, KEYS);
fillSelect(el.edKey2, KEYS);
fillSelect(el.edScale, SCALES);
fillSelect(el.edInterval, INTERVALS);
fillSelect(el.edEnc2, ENC2_MODES);

el.globalMidiCh.innerHTML = '<option value="0">OMNI (All)</option>';
for (let ch = 1; ch <= 16; ch++) {
  const opt = document.createElement('option');
  opt.value = String(ch);
  opt.textContent = `CH ${ch}`;
  el.globalMidiCh.appendChild(opt);
}

el.saveFilename.value = makeDefaultFilename();

function render() {
  const canAct = state.connected && !state.busy;
  el.btnConnect.disabled = opening || state.connected || state.busy;
  el.btnDemo.disabled = opening || state.connected || state.busy;
  el.btnRead.disabled = !canAct;
  el.btnWriteAll.disabled = !canAct;
  el.btnAudition.disabled = !canAct;
  el.btnWriteOne.disabled = !canAct;

  el.globalMidiCh.value = String(state.midiChannel);
  el.metaActiveSlot.textContent = String(state.activeSlot + 1).padStart(2, '0');

  el.tbody.innerHTML = '';
  state.presets.forEach((p, idx) => {
    const tr = document.createElement('tr');
    if (idx === state.selectedSlot) tr.classList.add('selected');
    if (idx === state.activeSlot) tr.classList.add('active-slot');

    const slotStr = String(idx + 1).padStart(2, '0') + (idx === state.activeSlot ? ' ★' : '');
    const cells = [
      slotStr,
      p.name,
      `${KEYS[p.key1]} / ${KEYS[p.key2]}`,
      SCALES[p.scale],
      INTERVALS[p.interval],
      `${p.mix}%`,
      ENC2_MODES[p.enc2_mode],
    ];
    cells.forEach((txt, colIdx) => {
      const td = document.createElement('td');
      td.textContent = txt;
      if (colIdx === 0 && idx === state.activeSlot) td.title = t('starTitle');
      tr.appendChild(td);
    });
    tr.addEventListener('click', () => {
      state.selectedSlot = idx;
      render();
    });
    tr.addEventListener('dblclick', async () => {
      if (!canAct) return;
      try {
        await state.selectSlotOnDevice(idx);
        log(t('logSwitchDone', String(idx + 1).padStart(2, '0'), p.name));
      } catch (e) {
        log(t('logSwitchErr', e.message));
      }
    });
    el.tbody.appendChild(tr);
  });

  const cur = state.presets[state.selectedSlot];
  el.editorHeading.textContent = t('editHeading', String(state.selectedSlot + 1).padStart(2, '0'));
  el.edName.value = cur.name;
  el.edKey1.value = String(cur.key1);
  el.edKey2.value = String(cur.key2);
  el.edScale.value = String(cur.scale);
  el.edInterval.value = String(cur.interval);
  el.edEnc2.value = String(cur.enc2_mode);
  el.edMix.value = String(cur.mix);
  el.edMixVal.textContent = `${cur.mix}%`;
  el.edDetune.value = String(cur.detune);
  el.edDetuneVal.textContent = `${cur.detune > 0 ? '+' : ''}${cur.detune} ct`;
}

function updateSelectedPreset(patch) {
  Object.assign(state.presets[state.selectedSlot], patch);
  render();
}

el.edName.addEventListener('change', () => updateSelectedPreset({ name: sanitizeName(el.edName.value) }));
el.edKey1.addEventListener('change', () => updateSelectedPreset({ key1: Number(el.edKey1.value) }));
el.edKey2.addEventListener('change', () => updateSelectedPreset({ key2: Number(el.edKey2.value) }));
el.edScale.addEventListener('change', () => updateSelectedPreset({ scale: Number(el.edScale.value) }));
el.edInterval.addEventListener('change', () => updateSelectedPreset({ interval: Number(el.edInterval.value) }));
el.edEnc2.addEventListener('change', () => updateSelectedPreset({ enc2_mode: Number(el.edEnc2.value) }));
el.edMix.addEventListener('input', () => {
  const v = clampInt(el.edMix.value, 0, 100, 50);
  state.presets[state.selectedSlot].mix = v;
  el.edMixVal.textContent = `${v}%`;
});
el.edMix.addEventListener('change', render);
el.edDetune.addEventListener('input', () => {
  const v = clampInt(el.edDetune.value, -20, 20, 0);
  state.presets[state.selectedSlot].detune = v;
  el.edDetuneVal.textContent = `${v > 0 ? '+' : ''}${v} ct`;
});
el.edDetune.addEventListener('change', render);
el.globalMidiCh.addEventListener('change', () => {
  state.midiChannel = clampInt(el.globalMidiCh.value, 0, 16, 0);
  render();
});

async function connect(demo = false) {
  if (opening || state.connected) return;
  opening = true;
  connState = 'connecting';
  updateStatusBadge();
  render();
  try {
    if (demo) {
      history.replaceState(null, '', '?demo=1');
    }
    device = await openDevice(target, (b) => state.receive(b), () => {
      state.disconnect();
      connState = 'error';
      updateStatusBadge();
      log(t('logDisconnected'));
    });
    state.transport = device;
    state.connected = true;
    connState = 'connected';
    updateStatusBadge();
    log(t('logConnecting', el.status.textContent));
    await state.readAllFromDevice((c, total) => setProgress(c, total));
    setProgress(null);
    log(t('logReadDoneMeta', state.appVersion, String(state.activeSlot + 1).padStart(2, '0')));
  } catch (e) {
    state.disconnect();
    connState = 'error';
    updateStatusBadge();
    log(t('logErr', e.message));
  } finally {
    opening = false;
    setProgress(null);
    render();
  }
}

el.btnConnect.addEventListener('click', () => connect(false));
el.btnDemo.addEventListener('click', () => connect(true));

el.btnRead.addEventListener('click', async () => {
  try {
    log(t('logReadingAll'));
    await state.readAllFromDevice((c, total) => setProgress(c, total));
    log(t('logReadDone'));
  } catch (e) {
    log(t('logReadErr', e.message));
  } finally {
    setProgress(null);
  }
});

el.btnWriteAll.addEventListener('click', async () => {
  if (!confirm(t('confirmWriteAll'))) return;
  try {
    log(t('logWritingAll'));
    await state.writeAllToDevice((c, total) => setProgress(c, total));
    log(t('logWriteDone'));
  } catch (e) {
    log(t('logWriteErr', e.message));
  } finally {
    setProgress(null);
  }
});

el.btnWriteOne.addEventListener('click', async () => {
  const slot = state.selectedSlot;
  try {
    await state.writeSinglePreset(slot);
    log(t('logWriteOneDone', String(slot + 1).padStart(2, '0'), state.presets[slot].name));
  } catch (e) {
    log(t('logSaveErr', e.message));
  }
});

el.btnAudition.addEventListener('click', async () => {
  const slot = state.selectedSlot;
  try {
    await state.selectSlotOnDevice(slot);
    log(t('logSwitchDone', String(slot + 1).padStart(2, '0'), state.presets[slot].name));
  } catch (e) {
    log(t('logSwitchErr', e.message));
  }
});

el.btnRefreshName.addEventListener('click', () => {
  el.saveFilename.value = makeDefaultFilename();
});

el.btnSaveJson.addEventListener('click', async () => {
  let filename = (el.saveFilename.value || '').trim() || makeDefaultFilename();
  if (!filename.toLowerCase().endsWith('.json')) filename += '.json';
  el.saveFilename.value = filename;

  const jsonText = JSON.stringify(state.toExportObject(), null, 2);

  if (window.showSaveFilePicker) {
    try {
      const handle = await window.showSaveFilePicker({
        suggestedName: filename,
        types: [{ description: 'ITG Harmonizer Preset JSON', accept: { 'application/json': ['.json'] } }],
      });
      const writable = await handle.createWritable();
      await writable.write(jsonText);
      await writable.close();
      log(t('logSavedFile', handle.name));
      return;
    } catch (e) {
      if (e.name === 'AbortError') return;
    }
  }

  const blob = new Blob([jsonText], { type: 'application/json' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
  URL.revokeObjectURL(url);
  log(t('logDownloadedFile', filename));
});

el.btnLoadJson.addEventListener('click', () => {
  el.fileInput.value = '';
  el.fileInput.click();
});

el.fileInput.addEventListener('change', async () => {
  const file = el.fileInput.files?.[0];
  if (!file) return;
  try {
    const text = await file.text();
    const obj = JSON.parse(text);
    state.loadFromExportObject(obj);
    log(t('logLoadedJson', file.name));
  } catch (e) {
    log(t('logLoadJsonErr', e.message));
  }
});

state.addEventListener('change', render);
state.addEventListener('busy', render);

if (window.CreatorHost) {
  el.btnDemo.hidden = true;
  window.addEventListener('creatorstatechange', (e) => {
    if (e.detail.connected) connect(false);
    else { device?.close(); state.disconnect(); connState = 'disconnected'; updateStatusBadge(); }
  });
  window.creator.connection().then((s) => { if (s.connected) connect(false); });
}
if (new URLSearchParams(location.search).get('demo') === '1') {
  connect(true);
}

applyLanguage();

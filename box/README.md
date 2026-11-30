# ITG Harmonizer

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

![ITG Harmonizer screen](images/screen.png)

An intelligent diatonic pitch harmonizer app (`v2.0.0`) for Resona Box. Tracks single-note guitar playing and adds harmony voices locked to your chosen root key (`C`–`B`) and scale (`MAJOR`, `NAT MINOR`, `HARM MIN`, `MEL MINOR`, `DORIAN`, `MIXOLYDIAN`), with dual switchable keys (`K1` / `K2`), 32 user presets, Wet Tone EQ, Pre-Delay, Formant preservation, fine detune, and programmable lower-encoder switch modes.

## Included audio algorithm

- **ITG Harmonizer DSP** `2.0.0` (`org.itg.harmonizer-dsp`) — **must be installed** on your Resona Box alongside this Box App.

> **Important:** Install **ITG Harmonizer DSP (`2.0.0`)** before running ITG Harmonizer (otherwise the footer displays `INSTALL ITG HARMONIZER DSP`). Pitch detection is monophonic, so single-note melodies and riffs track most accurately. Unsaved edits to a preset slot are lost if you switch to another slot before saving via **MENU → SAVE**.

## Encoder controls

On Resona Box, **upper** refers to Encoder 1 (`SELECTOR`) and **lower** refers to Encoder 2 (`CUSTOMIZE`) / external footswitch.

| Mode | Turn upper | Press upper | Hold upper | Turn lower | Press lower | Hold lower |
| --- | --- | --- | --- | --- | --- | --- |
| **PLAY** | Move focus (`PRESET`, `K1`, `K2`, `SCALE`, `HARM`, `SW`) | Enter **EDIT** mode for focused item | Open **RENAME PRESET** (if `PRESET` focused) or **MENU** | Adjust wet/dry **MIX** (`0–100%`, 2% steps) | Execute `SW` action (`TOGGLE` bypass, `MOM-ON`, or `KEY1/2` switch) | In `MOM-ON`, keep harmony active while held and bypass on release* |
| **EDIT** | Change focused value (`PRESET 01–32`, `K1`/`K2`, `SCALE`, `HARM`, `SW`) | Exit **EDIT** mode | Open **RENAME PRESET** (if `PRESET` focused) or **MENU** | Adjust wet/dry **MIX** (`0–100%`, 2% steps) | Execute `SW` action | Same as **PLAY** |
| **MENU (3×3)** | Move tile (`RENAME`, `SAVE`, `RELOAD`, `TONE EQ`, `PRE-DELAY`, `FORMANT`, `DETUNE`, `MIDI CH`, `BACK`) or edit selected value | Run selected action or toggle edit on numeric/MIDI tiles | Return to **PLAY** | Adjust wet/dry **MIX** (`0–100%`, 2% steps) | Execute `SW` action | Same as **PLAY** |
| **RENAME** | Move cursor (1–15) or select character when editing | Toggle character edit at cursor | Save new name to current slot and return to **PLAY** | Adjust wet/dry **MIX** (`0–100%`, 2% steps) | Execute `SW` action | Same as **PLAY** |

*\*`MOM-ON` requires firmware key-release (`EV_KEY`) support; if key-release events are unavailable, pressing lower behaves as a bypass toggle.*

## Lower switch modes (`SW`)

| Mode | Behavior |
| --- | --- |
| **TOGGLE** | Each press toggles harmonizer bypass ON/OFF. |
| **MOM-ON** | Keeps the harmony active only while held down and returns to bypass when released. |
| **KEY1/2** | Switches the active root key between **K1** (cyan) and **K2** (amber) on the fly (useful for key changes or verse/chorus modulations). |

## Parameters, Scales & Harmony Intervals

- **PRESET**: 32 slots (`01`–`32`), each storing `K1`, `K2`, `SCALE`, `HARM`, `MIX`, `SW`, `TONE`, `PRE-DELAY`, `FORMANT`, and `DETUNE`. Save edits via **Hold upper → SAVE**.
- **K1 / K2**: `C`, `C#`, `D`, `Eb`, `E`, `F`, `F#`, `G`, `Ab`, `A`, `Bb`, `B`
- **SCALE**: `MAJOR`, `NAT MINOR` (Natural Minor), `HARM MIN` (Harmonic Minor), `MEL MINOR` (Melodic Minor), `DORIAN`, `MIXOLYDIAN`
- **HARM (Interval)**: `-1 OCT`, `-6TH`, `-5TH`, `-4TH`, `-3RD` *(default)*, `+3RD`, `+4TH`, `+5TH`, `+6TH`, `+1 OCT`
- **MIX**: `0%` – `100%` (2% steps)
- **TONE EQ** *(in MENU)*: `-100%` to `+100%` (5% steps, default `0%`)
- **PRE-DELAY** *(in MENU)*: `0 ms` to `60 ms` (1 ms steps, default `12 ms`)
- **FORMANT** *(in MENU)*: `0%` to `100%` (10% steps, default `100%`)
- **DETUNE** *(in MENU)*: `-20 ct` to `+20 ct` (1 ct steps, default `0 ct`)
- **MIDI CHANNEL** *(in MENU)*: `OMNI` or `CH 1` – `CH 16` (saved automatically on change)

## MIDI control

| Message | Target | Values |
| --- | --- | --- |
| **Program Change** | Load Preset Slot | `0`–`31` → Slot `01`–`32` |
| **CC #80** | Bypass | `0–63` = Bypass ON, `64–127` = Active |
| **CC #81** | Active Key (`K1` / `K2`) | `0–63` = `K1`, `64–127` = `K2` |
| **CC #82** | Key 1 (`K1`) | `0–11` (`0=C` .. `11=B`) |
| **CC #83** | Harmony Interval (`HARM`) | `0–9` (`0=-1 OCT` .. `9=+1 OCT`) |
| **CC #84** | Mix | `0–127` scaled to `0–100%` |

## Web Preset Editor (Backup & Restore)

Because the official Resona Box Web Editor only accesses the standard 50-slot preset bank and cannot read ITG Harmonizer's internal 32 presets, **ITG Harmonizer v1.1.0+** includes a built-in USB/BLE MIDI SysEx protocol and a dedicated online Web Preset Editor:

- **URL**: [https://isamutheguitar.com/Resona/ITG_Harmonizer/](https://isamutheguitar.com/Resona/ITG_Harmonizer/) *(requires Google Chrome or Microsoft Edge with Web MIDI / SysEx permission)*
- **Language**: `EN` / `JP` switcher in the top-right header (`EN` by default).
- **Read & Inspect**: Connect your Resona Box over USB and click **Connect Resona Box** to automatically load all 32 presets (`01`–`32`), MIDI channel settings, and the currently active slot (`★` next to the slot number).
- **Backup to PC (Save As JSON)**: Click **Save As (JSON)** to save all 32 presets to your PC. You can customize the filename (default: `ITG_Harmonizer_YYYYMMDD_hhmmss.json`).
- **Edit & Audition**: Edit preset names (up to 15 chars: `A-Z`, `0-9`, `-`, `_`, space, `/`), `K1` / `K2`, `Scale`, `Harmony Interval`, `Mix`, `ENC2 Switch Mode`, and `Detune`, or double-click a row to switch the active slot on the Box.
- **Restore to Box**: Click **Load JSON** to open a saved backup file from your PC, then click **Write All 32 to Box** (or **Save This Slot to Box** for a single slot) to restore your presets—even after updating or reinstalling the Box App.

## Changes

- 2.0.0: Paired with ITG Harmonizer DSP `2.0.0`; added 3×3 Settings tiles (`TONE EQ`, `PRE-DELAY`, `FORMANT`, `DETUNE`, `MIDI CH`) and `DORIAN`/`MIXOLYDIAN` scales; enlarged `K1`/`K2` display and MIX arc/needle with `2%` step control; changed default harmony interval to `-3RD`.
- 1.1.1: Added custom ITG hardware boot splash logo (`itg_splash.h`).
- 1.1.0: Support for saving presets in the web editor ([https://isamutheguitar.com/Resona/ITG_Harmonizer/](https://isamutheguitar.com/Resona/ITG_Harmonizer/)), PC JSON backup/restore (`ITG_Harmonizer_YYYYMMDD_hhmmss.json`), live 32-slot editing/auditioning, and `EN`/`JP` UI toggle.
- 1.0.0: Initial release synced with ITG Harmonizer DSP (`0..11` keys, `1..4` scales).

# ITG Harmonizer DSP

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

![ITG Harmonizer DSP screen](images/screen.png)

An intelligent monophonic diatonic harmonizer DSP engine (`v2.0.0`) for Resona Box. Runs a 48 kHz native 3-stage STFT (`N=2048`, `M=576`, `H=192`) with SIPL peak-locked phase propagation, 8-pt Blackman-Sinc scatter LUT, 32-band formant preservation, 16 kHz / 48 kHz refined YIN pitch tracking, Wet Tone EQ, and Pre-Delay. Generates scale-locked harmony voices across 6 scales (`Major`, `Natural Minor`, `Harmonic Minor`, `Melodic Minor`, `Dorian`, `Mixolydian`). Works standalone in the factory chain screen or paired with the **ITG Harmonizer** app.

## Companion Box App

- **ITG Harmonizer** `2.0.0` (`org.itg.harmonizer-box`) — optional dedicated UI with 32 presets, named keys/scales, dual `K1/K2` switching, 3×3 Settings tiles (`TONE EQ`, `PRE-DELAY`, `FORMANT`, `DETUNE`, `MIDI CH`), `ENC2` switch modes, MIDI control, and Web Preset Editor backup/restore (`https://isamutheguitar.com/Resona/ITG_Harmonizer/`).

> **Important:** Pitch detection is monophonic; play clean single-note lines for accurate diatonic tracking. When using this module **standalone** without ITG Harmonizer, refer to the parameter table below.

## Encoder controls (standalone module UI)

When opened directly in the factory chain / standalone sound module screen (9 parameters across 3 pages: Page 1 shows `BYPASS`, `KEY`, `SCALE`, `INTERVAL`; Page 2 shows `MIX`, `DETUNE`, `TONE`, `PRE-DELAY`; Page 3 shows `FORMANT`):

| Mode | Turn upper | Press upper | Hold upper | Turn lower | Press lower | Hold lower |
| --- | --- | --- | --- | --- | --- | --- |
| **MODULE** | Select knob on current page | Switch page (Page 1 → Page 2 → Page 3) | — | Adjust selected parameter | Activate/toggle control | Reset selected parameter to default |

## Standalone parameter mapping

| Index | Label | Range | Default | Unit | Value mapping |
| --- | --- | --- | --- | --- | --- |
| `0` | **BYPASS** | `0` – `1` | `0` | — | `0` = Active, `1` = Bypass |
| `1` | **KEY** | `0` – `11` | `0` | — | `C`, `C#`, `D`, `Eb`, `E`, `F`, `F#`, `G`, `Ab`, `A`, `Bb`, `B` |
| `2` | **SCALE** | `1` – `6` | `1` | — | `1=MAJOR`, `2=NAT MINOR`, `3=HARM MIN`, `4=MEL MINOR`, `5=DORIAN`, `6=MIXOLYDIAN` |
| `3` | **INTERVAL** | `0` – `9` | `4` (`-3RD`) | — | `-1 OCT`, `-6TH`, `-5TH`, `-4TH`, `-3RD`, `+3RD`, `+4TH`, `+5TH`, `+6TH`, `+1 OCT` |
| `4` | **MIX** | `0` – `100` | `50` | `%` | `0%` = Dry only, `50%` = Equal Dry/Wet, `100%` = Wet only (2% steps) |
| `5` | **DETUNE** | `-20` – `+20` | `0` | `ct` | Fine detune in cents |
| `6` | **TONE** | `-100` – `+100` | `0` | `%` | Wet harmony tone shaping (`5%` steps) |
| `7` | **PRE-DELAY** | `0` – `60` | `12` | `ms` | Wet harmony pre-delay (`1 ms` steps) |
| `8` | **FORMANT** | `0` – `100` | `100` | `%` | 32-band formant preservation (`10%` steps) |

## Changes

- 2.0.0: 48 kHz native 3-stage STFT (`N=2048`, `M=576`, `H=192`) + SIPL + 8-pt Blackman-Sinc + 32-band formant preservation + 48 kHz refined YIN; added `DORIAN`/`MIXOLYDIAN` scales, `TONE`, `PRE-DELAY`, `FORMANT`; changed default `INTERVAL` to `-3RD` and `MIX` step to `2%`.
- 1.0.0: Intuitive standalone numeric mapping (`KEY (0=C)` `0..11 st`, `SCALE 1M/2m` `1..4`).

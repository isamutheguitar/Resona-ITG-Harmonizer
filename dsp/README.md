# ITG Harmonizer DSP

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

![ITG Harmonizer DSP screen](images/screen.png)

An intelligent monophonic diatonic harmonizer DSP engine for Resona Box. Detects incoming single-note pitch and generates scale-locked harmony voices with adjustable key (`C`–`B`), scale (`Major`, `Natural Minor`, `Harmonic Minor`, `Melodic Minor`), diatonic interval, dry/wet mix, and fine detune. Works standalone in the factory chain screen or paired with the **ITG Harmonizer** app.

## Companion Box App

- **ITG Harmonizer** `1.1.0` (`org.itg.harmonizer-box`) — optional dedicated UI with 32 presets, named keys/scales, dual `K1/K2` switching, `ENC2` switch modes, MIDI control, and Web Preset Editor backup/restore (`https://isamutheguitar.com/Resona/ITG_Harmonizer/`).

> **Important:** Pitch detection is monophonic; play clean single-note lines for accurate diatonic tracking. When using this module **standalone** without ITG Harmonizer, refer to the numeric mappings below for **KEY (`0=C`)**, **SCALE (`1M/2m`)**, and **INTERVAL**.

## Encoder controls (standalone module UI)

When opened directly in the factory chain / standalone sound module screen (6 parameters across 2 pages: Page 1 shows `BYPASS`, `KEY (0=C)`, `SCALE 1M/2m`, `INTERVAL`; Page 2 shows `MIX`, `DETUNE`):

| Mode | Turn upper | Press upper | Hold upper | Turn lower | Press lower | Hold lower |
| --- | --- | --- | --- | --- | --- | --- |
| **MODULE** | Select knob on current page | Switch page (Page 1 ↔ Page 2) | — | Adjust selected parameter | Activate/toggle control | Reset selected parameter to default |

## Standalone parameter mapping

| Index | Label | Range | Default | Unit | Value mapping |
| --- | --- | --- | --- | --- | --- |
| `0` | **BYPASS** | `0` – `1` | `0` | — | `0` = Active, `1` = Bypass |
| `1` | **KEY (0=C)** | `0` – `11` | `0` | `st` | `0=C`, `1=C#`, `2=D`, `3=D#`, `4=E`, `5=F`, `6=F#`, `7=G`, `8=G#`, `9=A`, `10=A#`, `11=B` |
| `2` | **SCALE 1M/2m** | `1` – `4` | `1` | — | `1` = Major (Ionian), `2` = Natural Minor (Aeolian), `3` = Harmonic Minor, `4` = Melodic Minor |
| `3` | **INTERVAL** | `0` – `9` | `5` | — | `0=-1 OCT`, `1=-6TH`, `2=-5TH`, `3=-4TH`, `4=-3RD`, `5=+3RD`, `6=+4TH`, `7=+5TH`, `8=+6TH`, `9=+1 OCT` |
| `4` | **MIX** | `0` – `100` | `50` | `%` | `0%` = Dry only, `50%` = Equal Dry/Wet, `100%` = Wet only |
| `5` | **DETUNE** | `-20` – `+20` | `0` | `ct` | Fine detune in cents |

## Changes

- 1.0.0: Intuitive standalone numeric mapping (`KEY (0=C)` `0..11 st`, `SCALE 1M/2m` `1..4`).

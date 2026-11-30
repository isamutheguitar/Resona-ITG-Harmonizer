# Resona-ITG-Harmonizer

<p align="left">
  <img src="box/images/cover.jpg" alt="ITG Harmonizer Cover" width="220" />
  <img src="box/images/screen.png" alt="ITG Harmonizer Box App" width="409" />
</p>

Intelligent monophonic diatonic harmonizer **DSP Sound Module** and **Resona Box App** (+ Web Preset Editor) for the **LIVTRA Resona Box** (`v2.0.0`).

Combines a 48 kHz native 3-stage STFT (`N=2048`, `M=576`, `H=192`) with SIPL peak-locked phase propagation, 8-pt Blackman-Sinc scatter LUT, 32-band formant preservation, 16 kHz / 48 kHz refined YIN pitch tracking, Wet Tone EQ, and Pre-Delay. Supports `Major`, `Natural Minor`, `Harmonic Minor`, `Melodic Minor`, `Dorian`, and `Mixolydian` scales with 32 preset slots, dual switchable keys (`K1` / `K2`), 3×3 Settings tiles, programmable lower-encoder switch modes (`TOGGLE`, `MOM-ON`, `KEY1/2`), MIDI control, and Web Preset Editor backup/restore.

---

## Repository Structure

```text
Resona-ITG-Harmonizer/
├── dsp/       # Sound Module (org.itg.harmonizer-dsp v2.0.0)
├── box/       # Companion Box App (org.itg.harmonizer-box v2.0.0) & Web Editor
└── LICENSE    # GNU General Public License v3.0
```

- **DSP Sound Module (`dsp/`)**: See [`dsp/README.md`](dsp/README.md) for the v2.0.0 DSP pipeline and standalone parameter mappings (`BYPASS`, `KEY`, `SCALE`, `INTERVAL`, `MIX`, `DETUNE`, `TONE`, `PRE-DELAY`, `FORMANT`).
- **Box App (`box/`)**: See [`box/README.md`](box/README.md) for full UI controls, 3×3 Settings tiles, 32-slot preset workflow, `K1`/`K2` switching, and MIDI mappings.

---

## Building from Source

Requires **LIVTRA Creator Lab (`resona-lab`)** with SDK Platform API 1 (`RBX1` target):

```powershell
# 1. Build DSP Sound Module (.rpk)
cd dsp
resona-lab build .
resona-lab pack build .

# 2. Build Companion Box App (.rpk)
cd ../box
resona-lab app build .
```

Install the built `org-itg-harmonizer-dsp.rpk` sound module first, then install `org-itg-harmonizer-box.rpk` onto your Resona Box.

---

## License

This project is licensed under the **GNU General Public License v3.0 (GPL-3.0)** — see [`LICENSE`](LICENSE) for the complete license text.
Built against the [Resona SDK](https://github.com/LIVTRA-Audio/resona-sdk) (GPL-3.0).

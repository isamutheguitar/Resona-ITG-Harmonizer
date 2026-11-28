# Resona-ITG-Harmonizer

![ITG Harmonizer Box App](box/images/screen.png)

Intelligent monophonic diatonic harmonizer **DSP Sound Module** and **Resona Box App** (+ Web Preset Editor) for the **LIVTRA Resona Box**.

Detects single-note pitch with a 3x-downsampled incremental YIN tracker and generates scale-locked harmony voices across `Major`, `Natural Minor`, `Harmonic Minor`, and `Melodic Minor` scales with 32 preset slots, dual switchable keys (`K1` / `K2`), programmable lower-encoder switch modes (`TOGGLE`, `MOM-ON`, `KEY1/2`), MIDI control, and Web Preset Editor backup/restore.

---

## Repository Structure

```text
Resona-ITG-Harmonizer/
├── dsp/       # Sound Module (org.itg.harmonizer-dsp v1.0.0)
├── box/       # Companion Box App (org.itg.harmonizer-box v1.1.1) & Web Editor
└── LICENSE    # GNU General Public License v3.0
```

- **DSP Sound Module (`dsp/`)**: See [`dsp/README.md`](dsp/README.md) for standalone parameter mappings (`BYPASS`, `KEY`, `SCALE`, `INTERVAL`, `MIX`, `DETUNE`).
- **Box App (`box/`)**: See [`box/README.md`](box/README.md) for full UI controls, 32-slot preset workflow, `K1`/`K2` switching, and MIDI mappings.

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

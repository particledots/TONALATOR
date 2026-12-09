# TONALATOR

An original AU instrument (also built as VST3) for Logic Pro: one analog-style sawtooth-core oscillator with square,
saw, triangle and sine outputs and a wavefolder that folds the sine, with linear FM, hard sync and a patch bay.
Inspired by the Instruō tòna. It is not a copy, contains no Instruō code or artwork, and is not affiliated with
Instruō. The module's manual was used only to understand what the controls do.

Status: **finished (version 0.1.0).** Tested in Logic on both Macs and works.

## The panel

The panel is in the "gold sections" look of Anamnesis 0.3.1: black, gold hairline frames grouping the controls, cream
knob caps inside gold range arcs, and blue lamps as the only colour (they mean "on" or "chosen"). From the top:

- **Preset / Quality**. The factory presets (below) and the Quality menu.
- **Side chain** (Gain and a lamp that lights while sound arrives), **Source osc** and **LFO**: the three outside
  sources. Their lines run down into the patch bay.
- **Patch**: three rows (**To FM, To Sync, To Fold**) and a column for every source. Click a lamp to patch that
  source; click the lit lamp to unplug. Each row takes one source at a time. Sync takes only the Source oscillator or
  the side chain.
- **Oscillator**: Coarse, Fine, linear FM depth, Pitch Snap, Scale and Key.
- **Square, Saw, Tri, Sine, Wavefolder**: the module's five outputs, each with a live scope. The wavefolder has the
  **Wavefold** slider and its **Mod** knob; the little marker under the slider shows where modulation has pushed it.
- **Mixer**: a level for each of the five, and a scope of the mix.
- **Voices** (and Glide) and **Envelope / Amp** (with Velocity, Env / Drone, output lamps and Volume).

The panel is 680 x 727 units and opens at 100%. The **Zoom** menu (top right) offers 75% to 200% and is saved with the
project. The fixed artwork is drawn once into a stored picture; 30 times a second only the scopes, the lamps and any
value that has changed are redrawn, and nothing is drawn while the window is closed.

A control that does nothing at the moment is dimmed but still works (so it can be set up in advance): the side chain
Gain, the Source oscillator or the LFO when nothing is patched from it; FM depth with nothing patched to FM; Mod with
nothing patched to Wavefold; Voices and Velocity (and the envelope, unless it is moving the wavefolder or the FM) in
Drone.

## What it does

**The oscillator.** One sawtooth core per voice; every other wave is made from that sawtooth, so they stay locked to it.

- **Coarse** (±48 semitones) and **Fine** (±1 semitone). The notes played are the module's 1V/Oct input. Pitch bend ±2.
- **Square** (always half and half, as on the module), **Sawtooth**, **Triangle** and **Sine**.
- **Wavefolder**: the **Wavefold** slider folds the sine, from the plain sine to densely folded. Whatever is patched
  to Fold moves the slider by the amount set with **Mod** (±100%).
- **Linear FM** with its depth knob (the frequency stops at 0 Hz; it does not go through zero).
- **Hard sync**: the oscillator restarts each time the source starts a new cycle.

**Sources for the patch bay.**

- **Source oscillator**: a small second oscillator that is never heard by itself. **Ratio** (0.25 to 16 times the
  note), **Fine**, four waves, and **Keys** (off: it stays at MIDI note 48 times the ratio). It follows the note, not
  the Coarse knob, so turning Coarse against it sweeps a hard sync tone.
- **Side chain**: Logic's Side Chain menu (top of the plugin window), with **Gain** up to +24 dB.
- **LFO**: one for all voices, 0.02 to 30 Hz, six shapes.
- Each voice's **envelope** and **velocity**, the **mod wheel**, **aftertouch**, and the voice's **own five outputs**
  (as in the manual's self-patch).

**Added because a plugin needs them.** The mixer, **Voices** (Mono or 2 to 8; 4 on first load), **Glide**, an ADSR
**envelope**, **Velocity**, **Env / Drone** (Drone: always sounding at the last note, one voice, like the module),
**Volume**, **Pitch Snap** (Off / Semitones / Steps), **Scale** (Off + 28) and **Key** (all Off on first load), and
**Quality**.

**First load**: Saw 70% and Fold 50%, Wavefold at 30%, FM patched from the Source oscillator (depth at 0), Wavefold
patched from the envelope (Mod at 0). One note at velocity 100 plays at about -23 dB RMS. All five levels full on eight
notes goes well over full scale (turn Volume down for that).

## Presets

Choose them from the Preset menu on the panel.

| Preset | What it is |
|---|---|
| Init | Every control at its default |
| East Coast Voice | Manual, page 11: Square, Saw and Triangle |
| FM Voice | Manual, page 13: the Sine, with a second sine (the Source oscillator) on linear FM |
| Audio Rate Wavefolder | Manual, page 14: the oscillator's own saw patched into Wavefold |
| Sync Sweep Lead | Hard sync; the envelope sweeps the tone on every note. Mono with glide |
| Wheel Sync Lead | Hard sync; the **mod wheel** opens up the tone. Mono with glide |
| Fold Pluck | The envelope patched into Wavefold |
| Velocity Brass | Harder notes fold more |
| Slow Fold Pad | The LFO slowly folding, over a triangle, soft attack |
| Glide Fold Bass | Low, Mono with glide; the **mod wheel** folds harder |
| Glass Bell | Inharmonic FM, struck |
| Reed Organ | Sine, square and a little fold, full sustain |
| Folding Drone | **Drone**: sounds at once and keeps sounding; very slow folding |

A preset sets every control that makes the sound. It **never changes Pitch Snap, Scale, Key or Quality**, and none of
them needs the side chain. They are level matched: one note (C4, velocity 100) is within 1.5 dB of Init. The manual's
three patches also run through a filter, which TONALATOR does not have. The chosen preset is saved with the project.

### How the module maps to the plugin

| tòna | TONALATOR |
|---|---|
| Coarse, Fine | the same |
| 1V/Oct input | the notes played |
| Square, Sawtooth, Triangle, Sine, Wavefold outputs | the five mixer levels |
| Linear FM input and attenuator | To FM row, FM depth |
| Hard sync input | To Sync row |
| Wavefold slider | Wavefold slider |
| Wavefold CV input and attenuator | To Fold row and Mod |

Decisions where the manual says nothing: the FM range; the amount of folding; Mod goes both ways (±); the sine lines up
with the triangle. One addition made while testing the engine: what arrives at the Wavefold input is limited to 15 kHz,
which keeps folding at audio rates much cleaner.

## CPU and the Quality menu

**Quality** (2x / **4x** on first load / 8x heavy): everything runs at that multiple of the project's sample rate, with
band-limited waveforms, and is brought back down with one steep filter for all voices together. Changing it while
playing fades out and in.

The engine test measures the heaviest set-up on the GitHub machine (48 kHz, % of one core) and **fails the build** if
4 voices at 4x go over 10%, 8 voices at 4x over 18%, or 8 voices at 8x over 38%. A voice whose release has finished
costs nothing. The measured numbers are written on each Actions run (ENGINE-CPU).

## How it is built and checked

Every push runs the **Build TONALATOR** workflow (GitHub Actions). Nothing is compiled on a Mac at home.

1. **Engine self-test** (Linux): pitch; every wave; every patch source into every input; linear FM, hard sync, the
   wavefolder; aliasing per wave and per Quality; voices, stealing, Mono, Drone, Glide; the first-load sound; switching
   patch lamps and Quality while playing does not click; heavy random automation; CPU limits; the presets (levels,
   peaks, tuning, never touching Pitch Snap, Scale, Key or Quality).
2. **Plugin-layer check** (`TonalatorCheck`, Linux, no host): the control list against `check/golden/layout-0.1.0.txt`;
   saved projects; the presets and the Preset menu; Quality; MIDI timing, bend, wheel, aftertouch and the side chain;
   the panel at every zoom (the title between its ornaments, measured in the drawn pixels), every text fits and touches
   nothing, no controls overlap, the dimming, the patch lamps and menus; the stored artwork is used and the live update
   costs much less than drawing the whole panel; heavy automation. The run uploads **panel-pictures**.
3. **macOS build**: AU and VST3, universal (Apple Silicon and Intel), ad-hoc signed, Apple's **auval** and
   **pluginval** (strictness 5, AU and VST3). Either one failing makes the build red. Then the package with the shared
   installer (checked byte-identical) and INSTALL.txt.

## Reused code (all from particledots repos)

- From **TESALATOR**: the repo layout, the workflow, the check program, the panel's drawing method and layout style,
  knobs, switches, lamps and menus, the patch bay, LFO, side chain, voices, envelope, Pitch Snap / Scale / Key, the
  preset system, the down-filter and its click-free Quality switch, the installer (unchanged).
- From **COMPLICATOR**: the sawtooth core with hard sync, and the triangle wavefolder with its anti-aliasing.
- From **Anamnesis 0.3.1** (through TESALATOR): `Style.h` (colours, fonts, lamp), unchanged except names and panel size.
- **New**: how the five outputs are made from the core, the Wavefold slider with its marker, the panel layout.

## Folders

| Folder | What it is |
|---|---|
| `engine/` | The audio engine and the presets. Plain C++, no plugin code. Reusable for later plugins. |
| `plugin/` | The plugin wrapper: what Logic sees, the list of controls (`Parameters`), and the panel. |
| `check/` | `TonalatorCheck`: tests the plugin layer without a host, and its stored references (`golden/`). |
| `tools/install/` | The same installer as the other particledots plugins (unchanged). |
| `.github/workflows/` | The automatic build. |

## Getting the plugin

1. Open the **Actions** tab of this repo and click the latest **Build TONALATOR** run.
2. At the bottom, under **Artifacts**, download **TONALATOR-macOS** and unzip it (twice: the download is a zip
   containing `TONALATOR-macOS.zip`).
3. In Terminal, once, clear the download block: `xattr -dr com.apple.quarantine ~/Downloads/TONALATOR-macOS/*`
4. Double-click `Install-Unofficial-Plugin.command`. It asks for your Mac password once and installs the AU.
5. Restart Logic. It is an instrument: **AU Instruments > particledots > TONALATOR**.

## Notes

- Universal binary (Apple Silicon and Intel), macOS 11 or newer, signed ad-hoc. Test machines: M4 Mac mini (macOS
  Tahoe, Logic Pro 11.2.2) and an Intel Mac (macOS 12.7.8, Logic Pro 10.7.8).
- Fixed identifiers (never to be changed): name TONALATOR, bundle id `com.particledots.tonalator`, manufacturer code
  `Pdot`, plugin code `Tnal`, AU type instrument (`aumu`). Internal name `Tonalator`.
- The 33 controls are fixed from 0.1.0; new ones could only be added at the end.
- Double-click a knob to return it to its default; hold Shift while dragging for finer moves.

## Plan

One milestone (0.1.0) with everything above, including the factory presets. Tested on both Macs.

## Later (ideas, not built unless asked)

- An LFO switch for the oscillator (the module has no button for it).
- Through-zero FM.
- A filter.
- A second envelope.
- LFO tempo sync.
- Separate outputs for each of the five waves.
- Drift (slow random pitch wander).

## Test results

**0.1.0, 2026-12-08: works.** Tested in Logic on both Macs (M4 Mac mini and the Intel Mac), build of commit eb42850
(Actions run 48194193750). Reported working:

1. Install.
2. Opening the plugin and playing.
3. The Wavefold slider.
4. Linear FM.
5. Hard sync.
6. The presets: all of them.
7. Side chain.
8. Switching Quality with a chord held: no issues detected.
9. Resizing; save and reopen.

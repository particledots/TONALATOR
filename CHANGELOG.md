# Changelog

## 0.1.0 — the one milestone (tested in Logic on both Macs 2026-12-08: works)

- One sawtooth-core oscillator per voice: Square, Sawtooth, Triangle, Sine and the wavefolder (the sine folded by the
  Wavefold slider, with its Mod knob).
- Coarse, Fine, linear FM, hard sync.
- Patch bay: To FM, To Sync, To Fold, fed by a built-in Source oscillator, Logic's side chain, one LFO, the envelope,
  velocity, mod wheel, aftertouch or the voice's own outputs.
- Mixer for the five outputs, Volume, ADSR envelope, Velocity, Env / Drone, Voices (Mono or 2-8), Glide.
- Pitch Snap, Scale (28) and Key; Quality 2x / 4x / 8x heavy (4x on first load).
- Factory presets: Init, the manual's three patch examples and 9 more, level matched.
- The panel in the gold sections look, 680 x 727 units, Zoom 75-200% (saved with the project), live scopes and lamps.
- The complete control list (33 controls) is fixed from this version: `check/golden/layout-0.1.0.txt`. A project saved
  by 0.1.0 is stored in `check/golden/state-0.1.0.xml` and restored by every later version's check.
- Engine self-test, plugin-layer check (`TonalatorCheck`), auval and pluginval (both can fail the build).
- Tested in Logic on the M4 Mac mini and the Intel Mac: everything in the test list works. Details in the README's
  Test results.

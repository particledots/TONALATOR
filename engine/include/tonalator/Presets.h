// Tonalator engine: the factory presets (the Preset menu). Plain C++, no plugin code. Header only.
//
// Entry 0 is Init (every control at its default). Entries 1..3 remake the three patch examples of the module's manual
// (pages 11 to 14) with what TONALATOR has: there is no filter, the envelope plays the part of the envelope generator
// and VCA, the keys are the keyboard, and the Source oscillator is the "separate oscillator". The rest are my own
// designs. Entries are only ever added at the END of the list: the Preset menu's choice is saved with a project, so the
// order of existing entries must never change.
//
// A preset sets every control that makes the sound (each one it does not mention goes back to its default, except the
// mixer, which starts empty). It never changes Pitch Snap, Scale, Key or Quality: those are the player's own set-up
// and stay as they are. No preset needs the side chain or any other setting in Logic.
//
// Level matched: each preset's Volume is chosen so one note (C4, velocity 100) plays about as loud as Init (the engine
// test checks it at several notes, sample rates and qualities). Struck sounds are matched on the start of the note.

#pragma once
#include "Params.h"

namespace tonalator
{
namespace presets
{
    constexpr int kNumPresets = 13;      // Init + 3 from the manual + 9 of my own
    constexpr int kNumManual = 3;        // entries 1..3

    inline const char* name (int i)
    {
        static const char* const names[kNumPresets] = {
            "Init",
            "East Coast Voice", "FM Voice", "Audio Rate Wavefolder",
            "Sync Sweep Lead", "Wheel Sync Lead", "Fold Pluck", "Velocity Brass", "Slow Fold Pad",
            "Glide Fold Bass", "Glass Bell", "Reed Organ", "Folding Drone" };
        return (i >= 0 && i < kNumPresets) ? names[i] : "";
    }

    // Init: exactly the defaults (Params() is the first-load sound, the same values as the plugin's control defaults).
    inline Params init() { return Params(); }

    inline Params get (int i)
    {
        Params p = init();
        if (i <= 0 || i >= kNumPresets) return p;
        for (float& m : p.mix) m = 0.0f;       // every preset below sets its own levels
        float* mix = p.mix;

        switch (i)
        {
            case 1:   // East Coast Voice (manual, page 11): Square, Sawtooth and Triangle into the mixer; the envelope
                      // opens the amp. (The module's patch also runs through a filter, which TONALATOR has not.)
                mix[OutSquare] = 0.45f; mix[OutSaw] = 0.65f; mix[OutTri] = 0.65f;
                p.envAttack = 0.20f; p.envDecay = 0.62f; p.envSustain = 0.60f; p.envRelease = 0.52f;
                p.volume = 0.7109f;
                break;

            case 2:   // FM Voice (manual, page 13): the Sine, its frequency modulated by a separate sine (the Source
                      // oscillator at the same pitch) through the linear FM input.
                p.fmDepth = 0.43f;
                mix[OutSine] = 0.90f;
                p.envAttack = 0.15f; p.envDecay = 0.65f; p.envSustain = 0.60f; p.envRelease = 0.55f;
                p.volume = 0.4936f;
                break;

            case 3:   // Audio Rate Wavefolder (manual, page 14): the Wavefold output, with the oscillator's own sawtooth
                      // patched into the Wavefold CV input.
                p.fold = 0.40f; p.foldFrom = PatSaw; p.foldMod = 0.35f;
                mix[OutFold] = 0.85f;
                p.envAttack = 0.15f; p.envDecay = 0.62f; p.envSustain = 0.65f; p.envRelease = 0.52f;
                p.volume = 0.5884f;
                break;

            case 4:   // Sync Sweep Lead: hard-synced to the Source oscillator at the note; the envelope pushes the
                      // oscillator's frequency up through linear FM, so every note sweeps the sync tone.
                p.coarse = 7.0f;
                p.syncFrom = SyncSource;
                p.fmFrom = PatEnvelope; p.fmDepth = 0.62f;
                mix[OutSaw] = 0.80f;
                p.voices = 0; p.glide = 0.50f;
                p.envAttack = 0.08f; p.envDecay = 0.70f; p.envSustain = 0.45f; p.envRelease = 0.45f;
                p.volume = 0.7226f;
                break;

            case 5:   // Wheel Sync Lead: hard-synced; the mod wheel raises the oscillator against the sync, which opens
                      // up the tone without changing the pitch.
                p.coarse = 5.0f;
                p.syncFrom = SyncSource;
                p.fmFrom = PatModWheel; p.fmDepth = 0.75f;
                mix[OutSaw] = 0.65f; mix[OutSquare] = 0.45f;
                p.voices = 0; p.glide = 0.55f;
                p.envAttack = 0.10f; p.envDecay = 0.55f; p.envSustain = 0.80f; p.envRelease = 0.45f;
                p.volume = 0.9383f;
                break;

            case 6:   // Fold Pluck: the envelope opens the wavefolder, so each note starts bright and closes down.
                p.fold = 0.0f; p.foldMod = 0.75f;
                mix[OutFold] = 0.90f;
                p.voices = 5; p.velocity = 0.70f;
                p.envAttack = 0.0f; p.envDecay = 0.66f; p.envSustain = 0.12f; p.envRelease = 0.55f;
                p.volume = 0.6436f;
                break;

            case 7:   // Velocity Brass: harder notes fold more; a sawtooth under it; a slightly slow start.
                p.fold = 0.02f; p.foldFrom = PatVelocity; p.foldMod = 0.40f;
                mix[OutFold] = 0.60f; mix[OutSaw] = 0.60f;
                p.voices = 5; p.velocity = 0.70f;
                p.envAttack = 0.36f; p.envDecay = 0.60f; p.envSustain = 0.75f; p.envRelease = 0.45f;
                p.volume = 0.6081f;
                break;

            case 8:   // Slow Fold Pad: the LFO very slowly opens and closes the fold, over a triangle; soft attack.
                p.fold = 0.28f; p.foldFrom = PatLfo; p.foldMod = 0.24f;
                p.lfoWave = LfoTri; p.lfoRate = 0.18f;
                mix[OutFold] = 0.55f; mix[OutTri] = 0.60f;
                p.voices = 5; p.velocity = 0.30f;
                p.envAttack = 0.70f; p.envDecay = 0.65f; p.envSustain = 0.85f; p.envRelease = 0.75f;
                p.volume = 0.5777f;
                break;

            case 9:   // Glide Fold Bass: an octave down, sine, square and a little fold. Mono with glide; the mod wheel
                      // folds it harder.
                p.coarse = -12.0f;
                p.fold = 0.12f; p.foldFrom = PatModWheel; p.foldMod = 0.60f;
                mix[OutSine] = 0.80f; mix[OutFold] = 0.55f; mix[OutSquare] = 0.30f;
                p.voices = 0; p.glide = 0.62f; p.velocity = 0.60f;
                p.envAttack = 0.05f; p.envDecay = 0.55f; p.envSustain = 0.70f; p.envRelease = 0.40f;
                p.volume = 0.4518f;
                break;

            case 10:  // Glass Bell: the sine, modulated by the Source oscillator at 3.5 times the note (not a whole
                      // number, so it clangs like metal); struck, with a long decay.
                p.srcRatio = 8;                                        // 3.5
                p.fmDepth = 0.44f;
                mix[OutSine] = 0.90f;
                p.voices = 7; p.velocity = 0.70f;
                p.envAttack = 0.0f; p.envDecay = 0.80f; p.envSustain = 0.0f; p.envRelease = 0.75f;
                p.volume = 0.4726f;
                break;

            case 11:  // Reed Organ: sine, square and a lightly folded sine; full sustain, no velocity.
                p.fold = 0.14f;
                mix[OutSine] = 0.60f; mix[OutSquare] = 0.30f; mix[OutFold] = 0.50f;
                p.voices = 7; p.velocity = 0.0f;
                p.envAttack = 0.15f; p.envDecay = 0.30f; p.envSustain = 1.00f; p.envRelease = 0.35f;
                p.volume = 0.4526f;
                break;

            case 12:  // Folding Drone: always sounding at the last note (Env / Drone at Drone). The LFO, very slowly,
                      // folds and unfolds the sine; an octave down.
                p.coarse = -12.0f;
                p.fold = 0.40f; p.foldFrom = PatLfo; p.foldMod = 0.35f;
                p.lfoWave = LfoTri; p.lfoRate = 0.08f;
                mix[OutFold] = 0.70f; mix[OutSaw] = 0.25f; mix[OutSine] = 0.40f;
                p.ampMode = AmpDrone;
                p.volume = 0.4836f;
                break;

            default:
                break;
        }
        return p;
    }
} // namespace presets
} // namespace tonalator

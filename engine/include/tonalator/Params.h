// Tonalator engine: every setting the engine reads. Plain values, no plugin code.
//
// The list matches the plugin's full control list, which is fixed from the first build (0.1.0) so that saved projects
// never change. The order of every menu below is part of that list.

#pragma once

namespace tonalator
{
    constexpr int kMaxVoices = 8;

    // Waves of the Source oscillator (the built-in oscillator that is only ever used as a source).
    enum SourceWave { SourceSine = 0, SourceTri = 1, SourceSaw = 2, SourceSquare = 3 };

    // The patch list: what can feed the FM and Fold inputs (one source each).
    enum Patch
    {
        PatOff = 0, PatSource, PatSidechain, PatLfo, PatEnvelope, PatVelocity, PatModWheel, PatAftertouch,
        PatSquare, PatSaw, PatTri, PatSine, PatFold,
        kNumPatch
    };

    // What can feed the hard sync input.
    enum SyncFrom { SyncOff = 0, SyncSource = 1, SyncSidechain = 2 };

    enum LfoWave { LfoSine = 0, LfoTri = 1, LfoRampUp = 2, LfoRampDown = 3, LfoSquare = 4, LfoRandom = 5 };
    enum AmpMode { AmpEnv = 0, AmpDrone = 1 };

    // The five outputs, in the order of the module's jacks and of the mixer.
    enum Output { OutSquare = 0, OutSaw = 1, OutTri = 2, OutSine = 3, OutFold = 4, kNumOutputs = 5 };

    // The Source oscillator's frequency as a multiple of the note.
    constexpr int kNumRatios = 16;
    constexpr float kRatios[kNumRatios] = { 0.25f, 0.5f, 1.0f, 1.41f, 1.5f, 2.0f, 2.5f, 3.0f, 3.5f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 11.0f, 16.0f };
    constexpr int kRatioOne = 2;      // the entry "1"

    struct Params
    {
        // Oscillator
        float coarse = 0.0f;          // semitones, -48..+48 (Pitch Snap / Scale applied by the engine)
        float fine = 0.0f;            // semitones, -1..+1
        // Source oscillator
        int srcRatio = kRatioOne;     // index into kRatios
        float srcFine = 0.0f;         // semitones, -1..+1
        int srcWave = SourceSine;
        bool srcKeys = true;          // follows the notes (off: ratio x MIDI note 48)
        // FM and sync
        int fmFrom = PatSource;
        float fmDepth = 0.0f;         // 0..1 (linear FM)
        int syncFrom = SyncOff;       // hard sync
        // Wavefolder
        float fold = 0.3f;            // 0..1, the Wavefold slider: 0 = plain sine
        int foldFrom = PatEnvelope;
        float foldMod = 0.0f;         // -1..+1: how far the patched source moves the slider
        // LFO (one, shared by all voices)
        float lfoRate = 1.0f;         // Hz
        int lfoWave = LfoSine;
        // Side chain
        float scGain = 0.0f;          // dB, 0..+24
        // Mixer: square, saw, triangle, sine, fold
        float mix[kNumOutputs] = { 0.0f, 0.7f, 0.0f, 0.0f, 0.5f };
        float volume = 0.6f;          // 0..1
        // Amp
        float envAttack = 0.15f, envDecay = 0.55f, envSustain = 0.7f, envRelease = 0.5f;   // 0..1 each
        float velocity = 0.5f;        // 0..1: how much the velocity changes the loudness
        int ampMode = AmpEnv;
        // Playing
        int voices = 3;               // menu index: 0 = Mono, 1..7 = 2..8 voices
        float glide = 0.0f;           // 0 = off, up to about 2 s
        int snap = 0;                 // 0 Off, 1 Semitones, 2 Steps
        int scale = 0;                // 0 Off, 1..28
        int key = 0;                  // 0 = C .. 11 = B
        int quality = 1;              // 0 = 2x, 1 = 4x, 2 = 8x oversampling
    };

    // True if anything is patched from this source (the panel dims a section nothing is patched from).
    inline bool isPatched (const Params& p, int source)
    {
        if (p.fmFrom == source || p.foldFrom == source) return true;
        if (source == PatSource) return p.syncFrom == SyncSource;
        if (source == PatSidechain) return p.syncFrom == SyncSidechain;
        return false;
    }
} // namespace tonalator

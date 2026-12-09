// Tonalator engine: up to eight voices of the module's one oscillator. Plain C++17, no plugin code.
//
// The plugin wrapper hands it the settings (Params), the notes, pitch bend, mod wheel, aftertouch and the side chain,
// and asks for audio. Everything runs at 2x, 4x (default) or 8x the project's sample rate (Params::quality). All
// voices are added together at that rate and brought back down once, with one steep filter (the mixer, the amp and the
// sum are all linear, so this is the same as filtering each voice, at a fraction of the cost).
//
// Shared by all voices: the LFO, the side chain, and every knob (each one smoothed).
//
// One voice, per oversampled sample:
//   1. The Source oscillator (Core.h), if anything is patched from it.
//   2. The FM input (whatever the patch bay says), and the hard sync reset.
//   3. The main oscillator (Core.h): square, sawtooth, triangle, sine.
//   4. The wavefolder: the sine, driven into a folder by the Wavefold slider plus its modulation (Nonlinear.h).
//   5. The mixer: each of the five outputs times its level, times the voice's amp (envelope and velocity).
// A voice's own outputs can be patched back into its inputs; they arrive one oversampled sample later, as through a
// cable. A voice whose envelope has finished costs nothing (it is not run), and outputs nobody listens to are skipped.

#pragma once
#include "Core.h"
#include "Decimator.h"
#include "Nonlinear.h"
#include "Params.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <cmath>

namespace tonalator
{
    // The Wavefold amount (0..1) as the gain in front of the folder: 1 = the sine passes unchanged, 8 = driven hard.
    inline float foldGain (float amount) { return 1.0f + 7.0f * amount; }

    class Engine
    {
    public:
        static constexpr int kMaxFactor = 8;
        static constexpr int kScopeSize = 4096;     // samples kept for each scope (at the project's sample rate)
        // The scopes: the five outputs (0..4, as enum Output), the Source oscillator, the mix.
        static constexpr int kScopeSource = kNumOutputs;
        static constexpr int kScopeMix = kNumOutputs + 1;
        static constexpr int kNumScopes = kNumOutputs + 2;
        static constexpr int kSlowScopeSize = 1024; // the slow scopes (for very low pitches): this many points ...
        static constexpr double kSlowScopeSeconds = 2.0;   // ... covering about this long

        Engine();

        void prepare (double sampleRate, int maxBlockSize);
        void reset();

        // Audio thread only (the wrapper calls these from its processBlock, in time order).
        void setParams (const Params& p) { params = p; }
        void noteOn (int note, float velocity);
        void noteOff (int note);
        void allNotesOff();
        void pitchBend (float semitones) { bendTarget = semitones; }   // already scaled: -2..+2
        void modWheel (float v) { wheel = v; }                         // 0..1
        void aftertouch (float v) { touch = v; }                       // 0..1

        // The same signal goes to every output channel. sidechain: mono, numSamples long, or nullptr for none.
        void process (float* const* out, int numChannels, int numSamples, const float* sidechain = nullptr);

        // For the panel, for the voice shown on the scopes: the Coarse offset really played (after Pitch Snap / Scale)
        // in semitones, its frequency in Hz (before FM), and the Wavefold amount really applied (slider plus
        // modulation, averaged over the last block).
        float playedCoarse() const { return shownCoarse.load (std::memory_order_relaxed); }
        float playedHz() const { return shownHz.load (std::memory_order_relaxed); }
        float playedFold() const { return shownFold.load (std::memory_order_relaxed); }
        // Where the LFO is in its cycle (0..1) and its value (-1..+1).
        float lfoPhase() const { return shownLfoPhase.load (std::memory_order_relaxed); }
        float lfoValue() const { return shownLfoValue.load (std::memory_order_relaxed); }
        // The largest sample of the output / of the side chain (after Gain) since the last call, for the lamps.
        float takeOutputPeak() { return outPeak.exchange (0.0f, std::memory_order_relaxed); }
        float takeSidechainPeak() { return scPeak.exchange (0.0f, std::memory_order_relaxed); }

        int oversamplingFactor() const { return factor; }
        double latencySamples() const { return decim[decimIdx].latency(); }
        static int factorFor (int quality) { return quality == 0 ? 2 : (quality == 2 ? 8 : 4); }
        // How many voices the current settings allow (Mono and Drone: 1).
        int voiceLimit() const;
        // How many voices are running now (sounding, releasing, or kept running for the scopes).
        int runningVoices() const { return running; }

        // Scopes. While the panel is open (setScopeActive (true)) the engine records the five outputs and the Source
        // oscillator of the newest voice (that voice keeps running, silently, when no note is held, so the panel always
        // shows the waves) and the mix. scopeCopy runs on the panel's thread: it copies 'n' samples (n <= kScopeSize),
        // oldest first, ending at position 'end' (scopePosition(); -1 = the newest). Copies with the same 'end' are
        // sample-aligned, so one wave can be used to trigger the picture of another.
        void setScopeActive (bool on) { scopeActive.store (on, std::memory_order_relaxed); }
        int scopePosition() const { return scopeWrite.load (std::memory_order_acquire); }
        void scopeCopy (int which, float* dst, int n, int end = -1) const;
        // The slow scopes: the five outputs recorded once every few samples, so the newest kSlowScopeSize points cover
        // about kSlowScopeSeconds (a very low note would look flat otherwise).
        void scopeCopySlow (int which, float* dst, int n) const;

        // For the self-test only: compute every output even when nobody listens (to prove skipping changes nothing).
        void setTrim (bool on) { trim = on; }

    private:
        struct Smooth
        {
            float v = 0.0f, coef = 0.0f;
            // (lands exactly on the target once it is close, so a fader at an end really is at that end)
            float next (float target) { v += coef * (target - v); if (std::fabs (target - v) < 1.0e-6f) v = target; return v; }
        };

        // ADSR, copied from COMPLICATOR (one per voice).
        struct Envelope
        {
            enum Stage { Idle, Attack, Decay, Sustain, Release };
            Stage stage = Idle;
            float level = 0.0f;
            void gateOn()  { stage = Attack; }
            void gateOff() { if (stage != Idle) stage = Release; }
            float next (float attackStep, float decayCoef, float sustain, float releaseCoef);
        };

        // Cache for the Snap / Scale search (it only reruns when its inputs change).
        struct QCache { float coarse = 1.0e9f; int base = -1, snap = -1, scale = -1, key = -1; float result = 0.0f; };

        // One patched input: when its choice changes, it cross-fades from the old source to the new one.
        struct Route { int now = 0, before = 0; float fade = 1.0f; };

        struct Voice
        {
            Core osc;                        // the main oscillator
            Core source;
            nl::Adaa1<nl::TriFold> folder;
            bool foldPrimed = false;
            float foldCv = 0.0f;             // the Wavefold CV input, as it arrives (see Engine.cpp)
            float last[kNumOutputs] = {};    // each output as of the previous oversampled sample (own-output patches)
            QCache q;
            Envelope env;
            float envPrev = 0.0f;            // the envelope one project-rate sample ago (as a patch source it is smooth)
            int note = 48;
            float vel = 1.0f, velNow = 1.0f; // velocity, and the same gently reaching it (as a patch source)
            float amp = 0.0f;                // the voice's loudness, gently following the envelope (no clicks)
            bool gate = false;
            unsigned age = 0;                // when it was last started (higher = newer)
            // Stealing: the voice fades out over a few milliseconds, then starts the waiting note.
            bool stealing = false;
            float fade = 1.0f;
            int pendingNote = -1;
            float pendingVel = 1.0f;
            // Glide: the pitch the voice is at (in notes; slides towards 'note'), and whether it has played a note yet.
            double pitch = 48.0;           // (double: a slow glide's last tiny steps must not get lost in rounding)
            bool played = false;
        };

        float quantizedCoarse (QCache& q, float coarse, int baseNote) const;
        void startVoice (int v, int note, float vel);
        static void assignNote (Voice& V, int note);   // sets the note; a voice's first note starts without glide
        void setFactor (int f);
        float lfoRaw() const;

        Params params;
        double sr = 48000.0, osRate = 192000.0;
        int factor = 4, decimIdx = 1;
        float qGain = 1.0f, qStep = 0.01f;           // fade out / in around a change of quality
        int qHold = 0;                               // stay silent while the new filter fills (no click)
        float stealStep = 0.01f;                     // fade out of a stolen voice (about 3 ms)
        float routeStep = 0.01f;                     // cross-fade of a changed patch (about 6 ms)

        Voice voices[kMaxVoices];
        unsigned ageCounter = 0;
        int scopeVoice = 0;                          // the newest voice: shown on the scopes
        int running = 0;
        int lastLimit = 4;
        int noteStack[128] = {};                     // Mono / Drone: held notes, newest last
        int stackSize = 0;
        float wheel = 0.0f, touch = 0.0f, bendTarget = 0.0f;

        Route rFm, rFold;

        // The LFO (shared by all voices, free running)
        double lfoPos = 0.0;
        float lfoSmoothed = 0.0f, lfoLast = 0.0f, lfoCoef = 1.0f, lfoHeld = 0.0f;
        uint32_t lfoRng = 0x2545F491u;
        // The side chain
        float scHist[4] = {};
        bool scArmed = false;
        float scPrev = 0.0f;

        Decimator decim[3];                          // for 2x, 4x and 8x (all ready, so a change allocates nothing)
        float dcX = 0.0f, dcY = 0.0f, dcCoef = 0.9995f;
        int silentFor = 0;                           // project-rate samples with no voice running (the filter is then skipped)
        bool trim = true;

        Smooth sCoarse, sFine, sSrcFine, sFmDepth, sFold, sFoldMod, sScGain, sMix[kNumOutputs];
        Smooth sBend, sVolume, sWheel, sTouch;
        float velCoef = 0.01f, ampCoef = 0.02f;
        int slowEvery = 94, slowCount = 0;

        std::atomic<float> shownCoarse { 0.0f }, shownHz { 0.0f }, shownFold { 0.3f };
        std::atomic<float> shownLfoPhase { 0.0f }, shownLfoValue { 0.0f };
        std::atomic<float> outPeak { 0.0f }, scPeak { 0.0f };
        std::array<std::atomic<float>, kSlowScopeSize> slowBuf[kNumOutputs];
        std::atomic<int> slowWrite { 0 };
        std::atomic<bool> scopeActive { false };
        std::array<std::atomic<float>, kScopeSize> scopeBuf[kNumScopes];
        std::atomic<int> scopeWrite { 0 };
    };
} // namespace tonalator

#include "tonalator/Engine.h"
#include "tonalator/Pitch.h"

#include <algorithm>
#include <cmath>

// Voices, notes, envelope, smoothing, Quality switching, the patch bay, the LFO, the side chain and the scopes are copied
// from TESALATOR's engine (which has them from Triune and COMPLICATOR). The sound path of a voice is Tonalator's: a
// sawtooth core with hard sync, linear FM and a wavefolder on the sine.

namespace tonalator
{
namespace
{
    // Linear FM at full: a full-size input moves the frequency by +-5 times the note's frequency (it stops at 0 Hz).
    constexpr float kFmRange = 5.0f;
    // The Wavefold CV input follows signals up to about this frequency, as a control input does. Without it an audio-rate
    // source with a sharp edge (the module's own sawtooth, say) would alias badly through the folder.
    constexpr double kFoldCvHz = 15000.0;
    // Each output into the mixer is scaled by this, so the five levels leave headroom.
    constexpr float kMixScale = 0.45f;
    // The note of the Source oscillator when it does not follow the keys (MIDI 48, about 130.8 Hz).
    constexpr int kFreeNote = 48;
    // The side chain after Gain is kept within this, and hard sync from it re-arms below -kSyncHysteresis.
    constexpr float kBoundSidechain = 4.0f;
    constexpr float kSyncHysteresis = 0.02f;

    inline float noteToHz (float note) { return 440.0f * std::exp2 ((note - 69.0f) * (1.0f / 12.0f)); }
    inline float envTime (float knob) { return 0.001f * std::pow (10000.0f, std::clamp (knob, 0.0f, 1.0f)); }   // 1 ms .. 10 s
    inline float smoothCoef (double seconds, double rate) { return (float) (1.0 - std::exp (-1.0 / (seconds * rate))); }
    // Glide knob to time: 0 = off, then 2 ms .. 2 s (exponential, so the short times get most of the knob).
    inline float glideSeconds (float knob) { return 0.002f * std::pow (1000.0f, std::clamp (knob, 0.0f, 1.0f)); }
    // A small, fast random number generator (xorshift32).
    inline float rand01 (uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (s >> 8) * (1.0f / 16777216.0f); }
    inline int clampInt (int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
}

float Engine::Envelope::next (float attackStep, float decayCoef, float sustain, float releaseCoef)
{
    switch (stage)
    {
        case Attack:
            level += attackStep;
            if (level >= 1.0f) { level = 1.0f; stage = Decay; }
            break;
        case Decay:
        case Sustain:
            level = sustain + (level - sustain) * decayCoef;
            if (stage == Decay && std::fabs (level - sustain) < 1.0e-4f) stage = Sustain;
            break;
        case Release:
            level *= releaseCoef;
            if (level < 1.0e-5f) { level = 0.0f; stage = Idle; }
            break;
        case Idle:
        default:
            level = 0.0f;
            break;
    }
    return level;
}

Engine::Engine()
{
    for (auto& buf : scopeBuf)
        for (auto& v : buf)
            v.store (0.0f, std::memory_order_relaxed);
    for (auto& buf : slowBuf)
        for (auto& v : buf)
            v.store (0.0f, std::memory_order_relaxed);
}

int Engine::voiceLimit() const
{
    if (params.ampMode == AmpDrone) return 1;
    return clampInt (params.voices + 1, 1, kMaxVoices);
}

void Engine::prepare (double sampleRate, int /*maxBlockSize*/)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    for (int k = 0; k < 3; ++k) decim[k].prepare (sr, 1 << (k + 1));    // 2x, 4x, 8x
    factor = factorFor (params.quality);
    decimIdx = factor == 2 ? 0 : (factor == 4 ? 1 : 2);
    osRate = sr * factor;
    qGain = 1.0f;
    qStep = (float) (1.0 / (0.004 * sr));            // 4 ms fade when the quality changes
    stealStep = (float) (1.0 / (0.003 * sr));        // 3 ms fade of a stolen voice
    routeStep = (float) (1.0 / (0.006 * sr));        // 6 ms cross-fade of a changed patch

    const float knob = smoothCoef (0.015, sr);
    auto start = [knob] (Smooth& s, float v) { s.coef = knob; s.v = v; };
    start (sCoarse, params.coarse);
    start (sFine, params.fine);
    start (sSrcFine, params.srcFine);
    start (sFmDepth, params.fmDepth);
    start (sFold, params.fold);
    start (sFoldMod, params.foldMod);
    start (sScGain, params.scGain);
    for (int o = 0; o < kNumOutputs; ++o) start (sMix[o], params.mix[o]);
    start (sVolume, params.volume);
    sBend.coef = smoothCoef (0.005, sr); sBend.v = bendTarget;
    sWheel.coef = smoothCoef (0.01, sr); sWheel.v = wheel;
    sTouch.coef = smoothCoef (0.01, sr); sTouch.v = touch;
    velCoef = smoothCoef (0.002, sr);
    ampCoef = smoothCoef (0.001, sr);
    lfoCoef = smoothCoef (0.0004, sr);               // rounds the corners of the square, ramp and random waves
    dcCoef = (float) (1.0 - 2.0 * 3.14159265358979 * 5.0 / sr);   // removes DC (below about 5 Hz)
    slowEvery = std::max (1, (int) std::lround (kSlowScopeSeconds * sr / kSlowScopeSize));

    rFm   = { clampInt (params.fmFrom, 0, kNumPatch - 1), clampInt (params.fmFrom, 0, kNumPatch - 1), 1.0f };
    rFold = { clampInt (params.foldFrom, 0, kNumPatch - 1), clampInt (params.foldFrom, 0, kNumPatch - 1), 1.0f };
    lastLimit = voiceLimit();
    reset();
}

void Engine::setFactor (int f)
{
    factor = f;
    decimIdx = f == 2 ? 0 : (f == 4 ? 1 : 2);
    osRate = sr * factor;
    decim[decimIdx].reset();
    silentFor = 0;
    qHold = decim[decimIdx].numTaps() / factor + 8;
}

void Engine::reset()
{
    for (auto& v : voices)
    {
        v.osc.reset();
        v.source.reset();
        v.foldPrimed = false;
        v.foldCv = 0.0f;
        for (float& l : v.last) l = 0.0f;
        v.q = QCache();
        v.env = Envelope();
        v.envPrev = 0.0f;
        v.amp = 0.0f;
        v.gate = false; v.stealing = false; v.fade = 1.0f; v.pendingNote = -1;
        v.played = false; v.pitch = (double) v.note;
    }
    for (auto& d : decim) d.reset();
    dcX = dcY = 0.0f;
    silentFor = 0;
    qHold = 0;
    stackSize = 0;
    lfoPos = 0.0;
    lfoSmoothed = lfoLast = 0.0f;
    lfoRng = 0x2545F491u;
    lfoHeld = 2.0f * rand01 (lfoRng) - 1.0f;
    for (float& h : scHist) h = 0.0f;
    scArmed = false;
    scPrev = 0.0f;
    shownFold.store (std::clamp (params.fold, 0.0f, 1.0f), std::memory_order_relaxed);
}

float Engine::quantizedCoarse (QCache& q, float coarse, int baseNote) const
{
    if (params.snap == pitch::SnapOff && params.scale == 0)
        return std::clamp (coarse, -pitch::kCoarseRange, pitch::kCoarseRange);
    if (std::fabs (q.coarse - coarse) > 1.0e-4f || q.base != baseNote || q.snap != params.snap
        || q.scale != params.scale || q.key != params.key)
    {
        q.coarse = coarse; q.base = baseNote; q.snap = params.snap; q.scale = params.scale; q.key = params.key;
        q.result = pitch::quantize (coarse, params.snap, params.scale, params.key, baseNote);
    }
    return q.result;
}

float Engine::lfoRaw() const
{
    const float p = (float) lfoPos;
    switch (params.lfoWave)
    {
        case LfoTri:      return p < 0.25f ? 4.0f * p : (p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f);
        case LfoRampUp:   return 2.0f * p - 1.0f;
        case LfoRampDown: return 1.0f - 2.0f * p;
        case LfoSquare:   return p < 0.5f ? 1.0f : -1.0f;
        case LfoRandom:   return lfoHeld;
        case LfoSine:
        default:          return std::sin (6.28318530717958647692f * p);
    }
}

// ------------------------------------------------------------------------------------------------ notes

void Engine::assignNote (Voice& V, int note)
{
    V.note = note;
    if (! V.played) V.pitch = (double) note;     // nothing to glide from yet
    V.played = true;
}

void Engine::startVoice (int v, int note, float vel)
{
    Voice& V = voices[v];
    V.age = ++ageCounter;
    scopeVoice = v;
    // A voice that is still sounding with another note fades out first (no click), then starts the new note.
    if (V.env.level > 1.0e-3f && V.note != note)
    {
        V.stealing = true;
        V.pendingNote = note;
        V.pendingVel = vel;
        V.gate = true;
        return;
    }
    V.stealing = false;
    V.pendingNote = -1;
    V.fade = 1.0f;
    assignNote (V, note);
    V.vel = vel;
    if (V.env.stage == Envelope::Idle) V.velNow = vel;
    V.gate = true;
    V.env.gateOn();
}

void Engine::noteOn (int note, float vel)
{
    note = clampInt (note, 0, 127);
    vel = std::clamp (vel, 0.0f, 1.0f);
    const int limit = voiceLimit();

    if (limit == 1)
    {
        // Mono (and Drone): one voice, last note wins; a new note restarts the envelope from where it is (no click).
        int w = 0;
        for (int i = 0; i < stackSize; ++i)
            if (noteStack[i] != note) noteStack[w++] = noteStack[i];
        stackSize = w;
        if (stackSize < 128) noteStack[stackSize++] = note;
        Voice& V = voices[0];
        assignNote (V, note);
        V.vel = vel;
        if (V.env.stage == Envelope::Idle) V.velNow = vel;
        V.gate = true;
        V.stealing = false;
        V.fade = 1.0f;
        V.env.gateOn();
        V.age = ++ageCounter;
        scopeVoice = 0;
        return;
    }

    // Poly. 1. The same note still sounding (held or releasing): play it again on that voice.
    for (int v = 0; v < limit; ++v)
    {
        Voice& V = voices[v];
        const int n = V.stealing ? V.pendingNote : V.note;
        if (n == note && (V.gate || V.env.stage != Envelope::Idle))
        {
            if (V.stealing) { V.pendingVel = vel; V.gate = true; V.age = ++ageCounter; scopeVoice = v; }
            else startVoice (v, note, vel);
            return;
        }
    }
    // 2. A silent voice (the one silent longest); 3. the oldest released voice; 4. the oldest held voice.
    int best = -1;
    for (int pass = 0; pass < 3 && best < 0; ++pass)
    {
        unsigned bestAge = ~0u;
        for (int v = 0; v < limit; ++v)
        {
            const Voice& V = voices[v];
            const bool ok = pass == 0 ? (V.env.stage == Envelope::Idle && ! V.stealing)
                          : pass == 1 ? ! V.gate
                          : true;
            if (ok && V.age < bestAge) { bestAge = V.age; best = v; }
        }
    }
    startVoice (std::max (0, best), note, vel);
}

void Engine::noteOff (int note)
{
    if (voiceLimit() == 1)
    {
        int w = 0;
        bool found = false;
        for (int i = 0; i < stackSize; ++i)
        {
            if (noteStack[i] == note) { found = true; continue; }
            noteStack[w++] = noteStack[i];
        }
        stackSize = w;
        if (! found) return;
        Voice& V = voices[0];
        if (stackSize > 0) assignNote (V, noteStack[stackSize - 1]);   // back to the previous held note (no new attack)
        else { V.gate = false; V.env.gateOff(); }
        return;
    }
    for (auto& V : voices)
    {
        if (V.stealing && V.pendingNote == note && V.gate)
        {
            // released before it started: let the old note finish fading and do not start this one
            V.pendingNote = -1;
            V.gate = false;
        }
        else if (! V.stealing && V.gate && V.note == note)
        {
            V.gate = false;
            V.env.gateOff();
        }
    }
}

void Engine::allNotesOff()
{
    stackSize = 0;
    for (auto& V : voices)
    {
        V.gate = false;
        V.pendingNote = -1;
        V.env.gateOff();
    }
}

// ------------------------------------------------------------------------------------------------ audio

void Engine::scopeCopy (int which, float* dst, int n, int end) const
{
    n = clampInt (n, 0, kScopeSize);
    const int w = end >= 0 ? end : scopeWrite.load (std::memory_order_acquire);
    const auto& buf = scopeBuf[clampInt (which, 0, kNumScopes - 1)];
    for (int i = 0; i < n; ++i)
        dst[i] = buf[(size_t) ((w - n + i) & (kScopeSize - 1))].load (std::memory_order_relaxed);
}

void Engine::scopeCopySlow (int which, float* dst, int n) const
{
    n = clampInt (n, 0, kSlowScopeSize);
    const int w = slowWrite.load (std::memory_order_acquire);
    const auto& buf = slowBuf[clampInt (which, 0, kNumOutputs - 1)];
    for (int i = 0; i < n; ++i)
        dst[i] = buf[(size_t) ((w - n + i) & (kSlowScopeSize - 1))].load (std::memory_order_relaxed);
}

void Engine::process (float* const* out, int numChannels, int numSamples, const float* sidechain)
{
    const Params& P = params;
    const float attackStep = 1.0f / (envTime (P.envAttack) * (float) sr);
    const float decayCoef = std::exp (-4.0f / (envTime (P.envDecay) * (float) sr));
    const float releaseCoef = std::exp (-4.0f / (envTime (P.envRelease) * (float) sr));
    const float sustain = std::clamp (P.envSustain, 0.0f, 1.0f);
    const bool drone = P.ampMode == AmpDrone;
    const float velAmt = std::clamp (P.velocity, 0.0f, 1.0f);
    const int wantedFactor = factorFor (P.quality);
    const bool scope = scopeActive.load (std::memory_order_relaxed);

    // A change of voice count (or Mono / Drone): voices beyond the new limit are released and fade out.
    const int limit = voiceLimit();
    if (limit != lastLimit)
    {
        for (int v = limit; v < kMaxVoices; ++v) { voices[v].gate = false; voices[v].pendingNote = -1; voices[v].env.gateOff(); }
        if (limit == 1)
        {
            stackSize = 0;
            if (voices[0].gate && ! voices[0].stealing) noteStack[stackSize++] = voices[0].note;
            if (voices[0].stealing) { voices[0].stealing = false; voices[0].fade = 1.0f; voices[0].pendingNote = -1; }
        }
        if (scopeVoice >= limit) scopeVoice = 0;
        lastLimit = limit;
    }

    // The patch bay: a changed choice starts a short cross-fade.
    auto patch = [] (Route& r, int wanted)
    {
        wanted = clampInt (wanted, 0, kNumPatch - 1);
        if (wanted != r.now && r.fade >= 1.0f) { r.before = r.now; r.now = wanted; r.fade = 0.0f; }
    };
    const int syncFrom = clampInt (P.syncFrom, SyncOff, SyncSidechain);
    const int srcWave = clampInt (P.srcWave, SourceSine, SourceSquare);
    const int srcBit = srcWave == SourceTri ? UseTri : (srcWave == SourceSaw ? UseSaw : (srcWave == SourceSquare ? UsePulse : UseSine));
    const float ratio = kRatios[clampInt (P.srcRatio, 0, kNumRatios - 1)];
    const bool glideOn = P.glide > 0.0f;
    const double glideCoef = glideOn ? 1.0 - std::exp (-3.0 / (glideSeconds (P.glide) * sr)) : 1.0;   // about there after the glide time
    const double lfoInc = std::clamp ((double) P.lfoRate, 0.0, 100.0) / sr;

    float osr = (float) osRate;
    auto cvCoefFor = [] (float rate) { return (float) (1.0 - std::exp (-6.283185307179586 * kFoldCvHz / (double) rate)); };
    float foldCvCoef = cvCoefFor (osr);
    float os[kMaxFactor], scOs[kMaxFactor], scEdge[kMaxFactor], lfoOs[kMaxFactor];
    float scopeNow[kNumScopes] = {};
    float peakOut = 0.0f, peakSc = 0.0f;
    double foldSum = 0.0;                 // the Wavefold amount of the voice on the scopes, averaged for the panel
    int foldCount = 0;

    for (int i = 0; i < numSamples; ++i)
    {
        // ---- a changed Quality: fade out, switch the oversampling while silent, fade in again
        if (wantedFactor != factor)
        {
            qGain -= qStep;
            if (qGain <= 0.0f) { qGain = 0.0f; setFactor (wantedFactor); osr = (float) osRate; foldCvCoef = cvCoefFor (osr); }
        }
        else if (qHold > 0)
            --qHold;
        else if (qGain < 1.0f)
            qGain = std::min (1.0f, qGain + qStep);
        const float invFactor = 1.0f / (float) factor;

        // ---- controls, once per project-rate sample (every continuous control is smoothed; shared by all voices)
        patch (rFm, P.fmFrom);
        patch (rFold, P.foldFrom);
        for (Route* r : { &rFm, &rFold })
            if (r->fade < 1.0f) r->fade = std::min (1.0f, r->fade + routeStep);

        const float bend = sBend.next (bendTarget);
        const float coarse = sCoarse.next (P.coarse);
        const float fine = sFine.next (P.fine);
        const float srcFine = sSrcFine.next (P.srcFine);
        const float fmKnob = sFmDepth.next (P.fmDepth);
        const float fmDepth = fmKnob * fmKnob * kFmRange;                 // squared: fine control near zero
        const float foldKnob = std::clamp (sFold.next (P.fold), 0.0f, 1.0f);
        const float foldMod = std::clamp (sFoldMod.next (P.foldMod), -1.0f, 1.0f);
        const float scGain = std::pow (10.0f, 0.05f * sScGain.next (P.scGain));
        const float wheelV = sWheel.next (wheel);
        const float touchV = sTouch.next (touch);
        float level[kNumOutputs];
        for (int o = 0; o < kNumOutputs; ++o) { const float l = sMix[o].next (P.mix[o]); level[o] = l * l * kMixScale; }

        // ---- the LFO
        lfoPos += lfoInc;
        if (lfoPos >= 1.0)
        {
            lfoPos -= std::floor (lfoPos);
            lfoHeld = 2.0f * rand01 (lfoRng) - 1.0f;
        }
        lfoLast = lfoSmoothed;
        lfoSmoothed += lfoCoef * (lfoRaw() - lfoSmoothed);
        for (int j = 0; j < factor; ++j) lfoOs[j] = lfoLast + (lfoSmoothed - lfoLast) * (float) (j + 1) * invFactor;

        // ---- the side chain: keep the last four samples (cubic interpolation, one sample of delay)
        float scNow = sidechain != nullptr ? sidechain[i] * scGain : 0.0f;
        if (! (std::fabs (scNow) < 1.0e6f)) scNow = 0.0f;
        scNow = std::clamp (scNow, -kBoundSidechain, kBoundSidechain);
        peakSc = std::max (peakSc, std::fabs (scNow));
        scHist[0] = scHist[1]; scHist[1] = scHist[2]; scHist[2] = scHist[3]; scHist[3] = scNow;
        {
            const float s0 = scHist[0], s1 = scHist[1], s2 = scHist[2], s3 = scHist[3];
            const float a = -0.5f * s0 + 1.5f * s1 - 1.5f * s2 + 0.5f * s3;
            const float b = s0 - 2.5f * s1 + 2.0f * s2 - 0.5f * s3;
            const float c = -0.5f * s0 + 0.5f * s2;
            for (int j = 0; j < factor; ++j)
            {
                const float t = (float) j * invFactor;
                const float x = ((a * t + b) * t + c) * t + s1;
                scOs[j] = x;
                // hard sync from the side chain: each time it rises through zero
                scEdge[j] = -1.0f;
                if (scArmed && scPrev < 0.0f && x >= 0.0f)
                {
                    scEdge[j] = std::clamp (1.0f - (0.0f - scPrev) / (x - scPrev), 0.0f, 0.99999f);
                    scArmed = false;
                }
                else if (x < -kSyncHysteresis)
                    scArmed = true;
                scPrev = x;
            }
        }

        // ---- which outputs anybody listens to (the others are not computed)
        auto fromRoutes = [this] (int code)
        {
            for (const Route* r : { &rFm, &rFold })
                if (r->now == code || (r->fade < 1.0f && r->before == code)) return true;
            return false;
        };
        const bool sourcePatched = fromRoutes (PatSource) || syncFrom == SyncSource;
        bool listened[kNumOutputs];
        for (int o = 0; o < kNumOutputs; ++o)
            listened[o] = ! trim || level[o] > 1.0e-7f || fromRoutes (PatSquare + o);

        for (int j = 0; j < factor; ++j) os[j] = 0.0f;
        int nRunning = 0;

        for (int v = 0; v < kMaxVoices; ++v)
        {
            Voice& V = voices[v];
            const bool isScope = scope && v == scopeVoice;
            const bool droneVoice = drone && v == 0;
            if (V.env.stage == Envelope::Idle && ! V.stealing && ! droneVoice && ! isScope && V.amp < 1.0e-5f)
            {
                V.amp = 0.0f;
                continue;
            }
            ++nRunning;

            // envelope, steal fade and velocity
            const float ePrev = V.envPrev;
            float e = V.env.next (attackStep, decayCoef, sustain, releaseCoef);
            if (V.stealing)
            {
                V.fade -= stealStep;
                if (V.fade <= 0.0f)
                {
                    V.fade = 1.0f;
                    V.stealing = false;
                    V.env = Envelope();
                    e = 0.0f;
                    V.amp = 0.0f;
                    if (V.pendingNote >= 0)
                    {
                        assignNote (V, V.pendingNote);
                        V.vel = V.pendingVel;
                        V.velNow = V.vel;
                        V.pendingNote = -1;
                        V.env.gateOn();
                    }
                }
            }
            V.envPrev = e;
            V.velNow += velCoef * (V.vel - V.velNow);
            const float velGain = 1.0f - velAmt * (1.0f - V.velNow);
            const float ampTarget = droneVoice ? 1.0f : e * velGain;
            V.amp += ampCoef * (ampTarget - V.amp);
            const float amp = V.amp * (V.stealing ? V.fade : 1.0f);

            // Glide: the voice's pitch slides towards its note
            if (glideOn)
            {
                V.pitch += glideCoef * ((double) V.note - V.pitch);
                if (std::fabs ((double) V.note - V.pitch) < 1.0e-4) V.pitch = (double) V.note;
            }
            else
                V.pitch = (double) V.note;

            // the two oscillators' frequencies. The Source follows the notes (not Coarse or Fine, so those change its
            // ratio to the oscillator, as turning one of two real oscillators would).
            const float q = quantizedCoarse (V.q, coarse, V.note);
            const float at = (float) V.pitch;
            const float f = noteToHz (at + q + fine + bend);
            const float srcHz = ratio * noteToHz ((P.srcKeys ? at + bend : (float) kFreeNote) + srcFine);
            if (v == scopeVoice) { shownCoarse.store (q, std::memory_order_relaxed); shownHz.store (f, std::memory_order_relaxed); }

            const bool runSource = sourcePatched || isScope || ! trim;
            const double srcInc = std::clamp ((double) (srcHz / osr), 0.0, 0.25);

            // outputs needed for this voice
            bool need[kNumOutputs];
            for (int o = 0; o < kNumOutputs; ++o) need[o] = listened[o] || isScope;
            const int use = (need[OutSquare] ? UsePulse : 0) | (need[OutSaw] ? UseSaw : 0) | (need[OutTri] ? UseTri : 0)
                          | ((need[OutSine] || need[OutFold]) ? UseSine : 0);

            for (int j = 0; j < factor; ++j)
            {
                float src = 0.0f, wrap = -1.0f;
                if (runSource)
                {
                    CoreOut c;
                    wrap = V.source.process (srcInc, 0.5f, -1.0f, c, srcBit);
                    src = srcWave == SourceTri ? c.tri : (srcWave == SourceSaw ? c.saw : (srcWave == SourceSquare ? c.pulse : c.sine));
                }

                // what a patch lead from 'code' carries right now
                auto signal = [&] (int code) -> float
                {
                    switch (code)
                    {
                        case PatSource:     return src;
                        case PatSidechain:  return scOs[j];
                        case PatLfo:        return lfoOs[j];
                        case PatEnvelope:   return ePrev + (e - ePrev) * (float) (j + 1) * invFactor;
                        case PatVelocity:   return V.velNow;
                        case PatModWheel:   return wheelV;
                        case PatAftertouch: return touchV;
                        case PatSquare:     return V.last[OutSquare];
                        case PatSaw:        return V.last[OutSaw];
                        case PatTri:        return V.last[OutTri];
                        case PatSine:       return V.last[OutSine];
                        case PatFold:       return V.last[OutFold];
                        case PatOff:
                        default:            return 0.0f;
                    }
                };
                auto input = [&] (const Route& r) -> float
                {
                    const float now = signal (r.now);
                    if (r.fade >= 1.0f) return now;
                    const float was = signal (r.before);
                    return was + r.fade * (now - was);
                };

                // linear FM
                float fi = f;
                if (fmDepth > 0.0f)
                    fi = std::max (0.0f, f * (1.0f + fmDepth * input (rFm)));
                const double inc = std::clamp ((double) (fi / osr), 0.0, 0.25);

                // hard sync: the oscillator's cycle starts again
                const float syncAt = syncFrom == SyncSource ? wrap : (syncFrom == SyncSidechain ? scEdge[j] : -1.0f);

                CoreOut m;
                V.osc.process (inc, 0.5f, syncAt, m, use);

                // the wavefolder: the slider plus the patched source times Mod, kept within the slider's travel
                float amount = foldKnob;
                if (foldMod != 0.0f)
                {
                    V.foldCv += foldCvCoef * (input (rFold) - V.foldCv);
                    amount = std::clamp (foldKnob + foldMod * V.foldCv, 0.0f, 1.0f);
                }
                if (v == scopeVoice) { foldSum += amount; ++foldCount; }
                float folded = 0.0f;
                if (need[OutFold])
                {
                    const double pre = (double) (foldGain (amount) * m.sine);
                    if (! V.foldPrimed) { V.folder.reset (pre); V.foldPrimed = true; }
                    folded = (float) V.folder.next (pre);
                }
                else
                    V.foldPrimed = false;

                const float y[kNumOutputs] = { m.pulse, m.saw, m.tri, m.sine, folded };
                float sum = 0.0f;
                for (int o = 0; o < kNumOutputs; ++o) { V.last[o] = y[o]; sum += level[o] * y[o]; }
                os[j] += amp * sum;

                if (j == 0 && isScope)
                {
                    for (int o = 0; o < kNumOutputs; ++o) scopeNow[o] = y[o];
                    scopeNow[kScopeSource] = src;
                }
            }
        }
        running = nRunning;

        // Nothing running for longer than the filter is long: its memory is all zeros, so its output is 0 (CPU).
        silentFor = nRunning > 0 ? 0 : silentFor + 1;
        float y = silentFor > decim[decimIdx].numTaps() / factor + 4 ? 0.0f : decim[decimIdx].process (os);
        if (! std::isfinite (y))                     // should never happen; if it does, start clean rather than howl
        {
            reset();
            y = 0.0f;
        }
        if (qHold > 0) { dcX = y; dcY = y; }         // (just after a change of quality: no thump from the DC filter)
        const float hp = y - dcX + dcCoef * dcY;     // DC filter (an off-centre wave carries DC)
        dcX = y; dcY = hp;

        const float vol = sVolume.next (P.volume);
        const float sample = hp * (vol * vol * 2.0f) * qGain;   // Volume: 0 = silent, 0.71 = 0 dB, 1 = +6 dB
        for (int c = 0; c < numChannels; ++c)
            out[c][i] = sample;
        peakOut = std::max (peakOut, std::fabs (sample));

        if (scope)
        {
            scopeNow[kScopeMix] = hp;
            const int w = scopeWrite.load (std::memory_order_relaxed);
            for (int o = 0; o < kNumScopes; ++o) scopeBuf[o][(size_t) w].store (scopeNow[o], std::memory_order_relaxed);
            scopeWrite.store ((w + 1) & (kScopeSize - 1), std::memory_order_release);
            if (++slowCount >= slowEvery)
            {
                slowCount = 0;
                const int sw = slowWrite.load (std::memory_order_relaxed);
                for (int o = 0; o < kNumOutputs; ++o) slowBuf[o][(size_t) sw].store (scopeNow[o], std::memory_order_relaxed);
                slowWrite.store ((sw + 1) & (kSlowScopeSize - 1), std::memory_order_release);
            }
        }
    }

    shownLfoPhase.store ((float) lfoPos, std::memory_order_relaxed);
    shownLfoValue.store (lfoSmoothed, std::memory_order_relaxed);
    // (with no voice running, the panel shows the slider itself)
    shownFold.store (foldCount > 0 ? (float) (foldSum / (double) foldCount) : std::clamp (params.fold, 0.0f, 1.0f),
                     std::memory_order_relaxed);
    if (peakOut > outPeak.load (std::memory_order_relaxed)) outPeak.store (peakOut, std::memory_order_relaxed);
    if (peakSc > scPeak.load (std::memory_order_relaxed)) scPeak.store (peakSc, std::memory_order_relaxed);
}

} // namespace tonalator

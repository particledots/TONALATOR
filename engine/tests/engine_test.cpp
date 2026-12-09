// Self-test for the Tonalator engine. Run automatically by the build; the build fails if any check fails.
// (The measuring helpers, and the pitch-rule, voice, level, automation and CPU checks, follow TESALATOR's, Triune's and
// COMPLICATOR's self-tests.)

#include "tonalator/Engine.h"
#include "tonalator/Presets.h"
#include "tonalator/Pitch.h"
#include "tonalator/Scales.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <functional>
#include <random>
#include <string>
#include <vector>

using namespace tonalator;

static int failures = 0;
static int checks = 0;

#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (! (cond)) {                                                    \
            std::printf ("FAIL line %d: %s   ", __LINE__, #cond);          \
            std::printf (__VA_ARGS__);                                     \
            std::printf ("\n");                                            \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

static const double kSr = 48000.0;
static const int kBlock = 256;
static const char* kOutName[kNumOutputs] = { "square", "saw", "triangle", "sine", "fold" };

// ------------------------------------------------------------------------------------------------ helpers

// Only output 'o' in the mixer at full, nothing patched, Drone (always sounding at the last note), gain 1 after Volume.
static Params solo (int o)
{
    Params p;
    for (float& m : p.mix) m = 0.0f;
    p.mix[o] = 1.0f;
    p.fmFrom = PatOff;
    p.foldFrom = PatOff;
    p.fold = 0.0f;
    p.ampMode = AmpDrone;
    p.volume = std::sqrt (0.5f);
    return p;
}

// Renders 'seconds'. sc: the side chain (a function of time), or empty for none.
static std::vector<float> render (Engine& e, const Params& p, double seconds, const std::function<float (double)>& sc = {})
{
    std::vector<float> out ((size_t) (seconds * kSr)), side ((size_t) kBlock);
    static double scTime = 0.0;
    for (size_t pos = 0; pos < out.size(); pos += kBlock)
    {
        const int n = (int) std::min<size_t> (kBlock, out.size() - pos);
        float* ch[1] = { out.data() + pos };
        if (sc) for (int i = 0; i < n; ++i) { side[(size_t) i] = sc (scTime); scTime += 1.0 / kSr; }
        e.setParams (p);
        e.process (ch, 1, n, sc ? side.data() : nullptr);
    }
    return out;
}

static std::vector<float> renderNote (const Params& p, int note, double seconds, double skip = 0.25, float vel = 1.0f,
                                      const std::function<float (double)>& sc = {})
{
    Engine e;
    e.setParams (p);
    e.prepare (kSr, kBlock);
    e.noteOn (note, vel);
    auto v = render (e, p, seconds + skip, sc);
    return std::vector<float> (v.begin() + (long) (skip * kSr), v.end());
}

// The raw waves of one voice before the mixer, as the panel's scopes see them (which: 0..4 outputs, 5 the Source).
static std::vector<std::vector<float>> rawWaves (const Params& p, int note, double skip = 0.3, int length = 4096)
{
    Engine e;
    e.setParams (p);
    e.prepare (kSr, kBlock);
    e.setScopeActive (true);
    e.noteOn (note, 1.0f);
    render (e, p, skip + (double) length / kSr);
    std::vector<std::vector<float>> v ((size_t) Engine::kNumScopes, std::vector<float> ((size_t) length));
    for (int k = 0; k < Engine::kNumScopes; ++k) e.scopeCopy (k, v[(size_t) k].data(), length);
    return v;
}

static double risingCrossingsHz (const std::vector<float>& v)
{
    double mean = 0.0;
    for (float x : v) mean += x;
    mean /= (double) std::max<size_t> (1, v.size());
    int count = 0;
    double first = -1.0, last = -1.0;
    bool armed = false;
    for (size_t i = 1; i < v.size(); ++i)
    {
        if (v[i] < mean - 0.05) armed = true;
        if (armed && v[i - 1] < mean && v[i] >= mean)
        {
            const double t = (double) (i - 1) + (mean - v[i - 1]) / std::max (1.0e-12, (double) v[i] - v[i - 1]);
            if (first < 0.0) first = t;
            last = t;
            ++count;
            armed = false;
        }
    }
    if (count < 2) return 0.0;
    return (count - 1) * kSr / (last - first);
}

static void fft (std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * 3.14159265358979323846 / (double) len;
        const std::complex<double> wl (std::cos (ang), std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0);
            for (size_t k = 0; k < len / 2; ++k)
            {
                auto u = a[i + k], t = a[i + k + len / 2] * w;
                a[i + k] = u + t;
                a[i + k + len / 2] = u - t;
                w *= wl;
            }
        }
    }
}

// Power NOT near a harmonic of f0 (aliasing and noise), relative to the power near the harmonics, in dB (20 Hz..20 kHz).
// (COMPLICATOR's measurement.)
static double aliasDb (const std::vector<float>& v, double f0)
{
    const size_t n = 32768;
    std::vector<std::complex<double>> a (n);
    for (size_t i = 0; i < n; ++i)
    {
        const double x = 2.0 * 3.14159265358979323846 * (double) i / (double) n;
        const double w = 0.35875 - 0.48829 * std::cos (x) + 0.14128 * std::cos (2.0 * x) - 0.01168 * std::cos (3.0 * x);
        a[i] = v[i] * w;
    }
    fft (a);
    double harm = 0.0, rest = 0.0;
    const double binHz = kSr / (double) n;
    for (size_t k = 1; k < n / 2; ++k)
    {
        const double f = (double) k * binHz;
        if (f < 20.0 || f > 20000.0) continue;
        const double pw = std::norm (a[k]);
        const double h = f / f0;
        const double dist = std::fabs (h - std::round (h)) * f0 / binHz;
        if (std::round (h) >= 1.0 && dist <= 6.0) harm += pw; else rest += pw;
    }
    return 10.0 * std::log10 ((rest + 1.0e-30) / (harm + 1.0e-30));
}

static double peak (const std::vector<float>& v)
{
    double m = 0.0;
    for (float s : v) m = std::max (m, (double) std::fabs (s));
    return m;
}
static double rms (const std::vector<float>& v, size_t from = 0, size_t to = ~(size_t) 0)
{
    to = std::min (to, v.size());
    double s = 0.0;
    for (size_t i = from; i < to; ++i) s += (double) v[i] * v[i];
    return std::sqrt (s / (double) std::max<size_t> (1, to - from));
}
static double mean (const std::vector<float>& v)
{
    double s = 0.0;
    for (float x : v) s += x;
    return s / (double) std::max<size_t> (1, v.size());
}
static double maxStep (const std::vector<float>& v, size_t from = 1, size_t to = ~(size_t) 0)
{
    to = std::min (to, v.size());
    double m = 0.0;
    for (size_t i = std::max<size_t> (from, 1); i < to; ++i) m = std::max (m, (double) std::fabs (v[i] - v[i - 1]));
    return m;
}
static bool finite (const std::vector<float>& v)
{
    for (float x : v) if (! std::isfinite (x)) return false;
    return true;
}
// The repetition rate, from the autocorrelation peak with parabolic interpolation (accurate to a fraction of a sample).
static double fundamentalHz (const std::vector<float>& v, double lo, double hi)
{
    const size_t n = std::min<size_t> (v.size(), 24000);
    const int minLag = (int) (kSr / hi), maxLag = (int) (kSr / lo) + 1;
    std::vector<double> ac ((size_t) maxLag + 2, 0.0);
    double best = -1.0e30;
    for (int lag = minLag - 1; lag <= maxLag + 1; ++lag)
    {
        double sum = 0.0;
        for (size_t i = 0; i + (size_t) lag < n; ++i) sum += (double) v[i] * v[i + (size_t) lag];
        ac[(size_t) lag] = sum / (double) (n - (size_t) lag);
    }
    int bestLag = minLag;
    for (int lag = minLag; lag <= maxLag; ++lag) if (ac[(size_t) lag] > best) { best = ac[(size_t) lag]; bestLag = lag; }
    const double a = ac[(size_t) bestLag - 1], b = ac[(size_t) bestLag], c = ac[(size_t) bestLag + 1];
    const double denom = a - 2.0 * b + c;
    const double off = std::fabs (denom) > 1.0e-30 ? 0.5 * (a - c) / denom : 0.0;
    return kSr / ((double) bestLag + off);
}

static double hz (double note) { return 440.0 * std::pow (2.0, (note - 69.0) / 12.0); }
static double dB (double ratio) { return 20.0 * std::log10 (std::max (ratio, 1.0e-12)); }

// How strong the component at 'f' is (amplitude), by correlating with a sine and a cosine under a Hann window.
static double component (const std::vector<float>& v, double f)
{
    double a = 0.0, b = 0.0, w = 0.0;
    const size_t n = v.size();
    for (size_t i = 0; i < n; ++i)
    {
        const double h = 0.5 - 0.5 * std::cos (6.283185307179586 * (double) i / (double) n);
        const double x = 6.283185307179586 * f * (double) i / kSr;
        a += h * v[i] * std::cos (x);
        b += h * v[i] * std::sin (x);
        w += h;
    }
    return 2.0 * std::sqrt (a * a + b * b) / w;
}

static double difference (const std::vector<float>& a, const std::vector<float>& b)
{
    double s = 0.0, t = 0.0;
    for (size_t i = 0; i < std::min (a.size(), b.size()); ++i)
    {
        s += ((double) a[i] - b[i]) * ((double) a[i] - b[i]);
        t += (double) b[i] * b[i];
    }
    return std::sqrt (s / std::max (t, 1.0e-20));
}

// ------------------------------------------------------------------------------------------------ pitch rules (as COMPLICATOR)

static void testPitchRules()
{
    using namespace pitch;
    CHECK (quantize (5.3f, SnapOff, 0, 0, 60) == 5.3f, "snap off keeps the value");
    CHECK (quantize (5.3f, SnapSemitones, 0, 0, 60) == 5.0f, "semitones");
    CHECK (quantize (-5.6f, SnapSemitones, 0, 0, 60) == -6.0f, "semitones negative");
    CHECK (quantize (9.0f, SnapSteps, 0, 0, 60) == 7.0f, "steps: 9 -> 7");
    CHECK (quantize (10.0f, SnapSteps, 0, 0, 60) == 12.0f, "steps: 10 -> 12");
    CHECK (quantize (47.0f, SnapSteps, 0, 0, 60) == 48.0f, "steps: 47 -> 48");
    CHECK (quantize (99.0f, SnapOff, 0, 0, 60) == 48.0f, "clamped to +48");
    CHECK (quantize (1.0f, SnapOff, 1, 0, 60) == 0.0f, "major C, +1 -> 0 (got %g)", quantize (1.0f, SnapOff, 1, 0, 60));
    CHECK (quantize (1.2f, SnapOff, 1, 0, 60) == 2.0f, "major C, +1.2 -> 2");
    CHECK (quantize (6.0f, SnapSemitones, 1, 0, 60) == 5.0f, "major C, F# -> F (tie toward 0)");
    CHECK (quantize (0.2f, SnapSemitones, 1, 0, 61) == 0.0f, "played note itself always allowed");
    CHECK (quantize (12.0f, SnapSemitones, 1, 0, 61) == 12.0f, "octave of the played note allowed");
    CHECK (quantize (3.4f, SnapSemitones, 1, 2, 62) == 4.0f, "D major: +3.4 -> +4 (F#)");
    CHECK (scales::kNumScales == 28, "28 scales");

    // Snap / Scale through the engine: Coarse +5.4, Snap Semitones, plays note + 5
    Params p = solo (OutTri);
    p.coarse = 5.4f;
    p.snap = pitch::SnapSemitones;
    auto v = renderNote (p, 57, 1.0);
    CHECK (std::fabs (risingCrossingsHz (v) - hz (62)) < 0.3, "Snap Semitones: %.2f Hz, expected %.2f", risingCrossingsHz (v), hz (62));
    p.snap = 0; p.scale = 1; p.coarse = 6.0f;      // A + 6 = D#: not in C major; nearest allowed: +5 (D)
    v = renderNote (p, 57, 1.0);
    CHECK (std::fabs (risingCrossingsHz (v) - hz (62)) < 0.3, "Scale: %.2f Hz, expected %.2f", risingCrossingsHz (v), hz (62));
    p.scale = 0; p.snap = pitch::SnapSemitones; p.coarse = 0.0f; p.fine = 0.5f;
    v = renderNote (p, 57, 1.0);
    CHECK (std::fabs (risingCrossingsHz (v) - hz (57.5)) < 0.3, "Fine untouched by Snap: %.2f Hz, expected %.2f", risingCrossingsHz (v), hz (57.5));
}

// ------------------------------------------------------------------------------------------------ pitch

static void testFrequencies()
{
    // All five outputs play the note
    for (int o = 0; o < kNumOutputs; ++o)
        for (int note : { 33, 57, 81, 93 })
        {
            Params p = solo (o);
            const double got = fundamentalHz (renderNote (p, note, 0.6), hz (note) * 0.75, hz (note) * 1.4);
            CHECK (std::fabs (got / hz (note) - 1.0) < 0.004, "%s, note %d: %.2f Hz, expected %.2f", kOutName[o], note, got, hz (note));
        }
    // Coarse and Fine; pitch bend
    {
        Params p = solo (OutSine);
        p.coarse = -12.0f; p.fine = 0.25f;
        const double got = risingCrossingsHz (renderNote (p, 69, 1.0));
        CHECK (std::fabs (got - hz (57.25)) < 0.3, "Coarse -12, Fine +0.25: %.2f Hz", got);
        p = solo (OutSine);
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        e.noteOn (57, 1.0f);
        e.pitchBend (2.0f);
        render (e, p, 0.2);
        auto v = render (e, p, 0.6);
        CHECK (std::fabs (risingCrossingsHz (v) - hz (59)) < 0.3, "bend +2: %.2f Hz", risingCrossingsHz (v));
    }
    // The module has no LFO switch: Coarse all the way down on a low key gives LFO speeds
    {
        Params p = solo (OutSine);
        p.coarse = -48.0f;
        const double got = risingCrossingsHz (renderNote (p, 36, 6.0));     // Logic's C1
        CHECK (std::fabs (got - hz (-12)) < 0.02, "Coarse -48 on C1: %.3f Hz, expected %.3f", got, hz (-12));
        // and the panel's slow scopes see that slow wave
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        e.setScopeActive (true);
        e.noteOn (36, 1.0f);
        render (e, p, 3.0);
        std::vector<float> slow ((size_t) Engine::kSlowScopeSize);
        e.scopeCopySlow (OutSine, slow.data(), Engine::kSlowScopeSize);
        const double hi = *std::max_element (slow.begin(), slow.end()), lo = *std::min_element (slow.begin(), slow.end());
        CHECK (hi > 0.9 && lo < -0.9, "slow scope: %.2f .. %.2f", lo, hi);
        CHECK (std::fabs (e.playedHz() - hz (-12)) < 0.01, "the panel is told the frequency: %.2f Hz", e.playedHz());
        CHECK (e.playedCoarse() == -48.0f, "and the Coarse offset: %.1f", e.playedCoarse());
    }
    // The Source oscillator: ratio x the note; Fine; off the keys it is ratio x MIDI note 48
    {
        auto sourceHz = [] (const Params& p, int note) { return risingCrossingsHz (rawWaves (p, note, 0.3, 4096)[Engine::kScopeSource]); };
        Params p = solo (OutTri);
        for (int w = 0; w < 4; ++w)
        {
            p.srcWave = w;
            CHECK (std::fabs (sourceHz (p, 69) - 440.0) < 0.6, "Source wave %d at ratio 1: %.2f Hz", w, sourceHz (p, 69));
        }
        p.srcWave = SourceSine;
        p.srcRatio = 7;                       // 3
        CHECK (std::fabs (sourceHz (p, 69) - 1320.0) < 1.5, "Source ratio 3: %.2f Hz", sourceHz (p, 69));
        p.srcRatio = kRatioOne; p.coarse = 7.0f;
        CHECK (std::fabs (sourceHz (p, 69) - 440.0) < 0.6, "Coarse does not move the Source: %.2f Hz", sourceHz (p, 69));
        p.coarse = 0.0f; p.srcFine = 1.0f;
        CHECK (std::fabs (sourceHz (p, 69) - hz (70)) < 0.6, "Source Fine +1: %.2f Hz", sourceHz (p, 69));
        p.srcFine = 0.0f; p.srcKeys = false;
        CHECK (std::fabs (sourceHz (p, 81) - hz (48)) < 0.6, "Source off the keys: %.2f Hz, expected %.2f", sourceHz (p, 81), hz (48));
    }
    // Other sample rates play the same pitch
    for (double rate : { 44100.0, 88200.0, 96000.0, 192000.0 })
    {
        Params p = solo (OutSine);
        Engine e;
        e.setParams (p);
        e.prepare (rate, 512);
        e.noteOn (69, 1.0f);
        std::vector<float> v ((size_t) rate);
        float* ch[1] = { v.data() };
        e.process (ch, 1, (int) v.size());
        const double got = risingCrossingsHz (v) * rate / kSr;
        CHECK (std::fabs (got - 440.0) < 0.3, "%.0f Hz project: %.2f Hz", rate, got);
    }
    // Glide: part of the way after half the glide time, there afterwards
    {
        Params p = solo (OutSine);
        p.glide = 0.8f;                       // about 0.5 s
        p.voices = 0; p.ampMode = AmpEnv;
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        e.noteOn (45, 1.0f);
        render (e, p, 0.3);
        e.noteOn (69, 1.0f);
        auto early = render (e, p, 0.08);
        render (e, p, 1.5);
        auto late = render (e, p, 0.5);
        const double a = risingCrossingsHz (early), b = risingCrossingsHz (late);
        CHECK (a > 120.0 && a < 350.0, "gliding: %.1f Hz soon after the new note", a);
        CHECK (std::fabs (b - 440.0) < 0.5, "glide arrived: %.2f Hz", b);
    }
}

// ------------------------------------------------------------------------------------------------ the five waves

static int turnsOf (const std::vector<float>& v)
{
    int turns = 0;
    for (size_t i = 2; i < v.size(); ++i) if ((v[i] - v[i - 1]) * (v[i - 1] - v[i - 2]) < 0.0f) ++turns;
    return turns;
}

static void testWaves()
{
    // Levels of the plain waves
    {
        const double sq = rms (renderNote (solo (OutSquare), 45, 0.5));
        const double sw = rms (renderNote (solo (OutSaw), 45, 0.5));
        const double tr = rms (renderNote (solo (OutTri), 45, 0.5));
        const double si = rms (renderNote (solo (OutSine), 45, 0.5));
        CHECK (std::fabs (sw / sq - 0.577) < 0.02 && std::fabs (tr / sq - 0.577) < 0.02 && std::fabs (si / sq - 0.707) < 0.02,
               "saw / square %.3f (0.577), triangle %.3f (0.577), sine %.3f (0.707)", sw / sq, tr / sq, si / sq);
    }
    // One sawtooth core: the five outputs are in step. The square is high while the triangle rises and takes half of
    // each cycle (there is no pulse-width control), the sine is lined up with the triangle, the sawtooth only rises.
    {
        const auto w = rawWaves (solo (OutTri), 33);
        const auto& sq = w[OutSquare];
        const auto& sw = w[OutSaw];
        const auto& tr = w[OutTri];
        const auto& si = w[OutSine];
        const double period = kSr / hz (33);
        const size_t whole = (size_t) std::lround (std::floor ((double) tr.size() / period) * period);   // whole cycles only
        double worst = 0.0;
        int high = 0, wrong = 0, falls = 0;
        for (size_t i = 1; i < whole; ++i)
        {
            worst = std::max (worst, (double) std::fabs (si[i] - tr[i]));
            if (sq[i] > 0.0f) ++high;
            const float slope = tr[i] - tr[i - 1];
            if (std::fabs (sq[i]) > 0.9f && std::fabs (slope) > 0.003f && (slope > 0.0f) != (sq[i] > 0.0f)) ++wrong;
            if (sw[i] - sw[i - 1] < -0.5f) ++falls;
        }
        const int cycles = (int) std::lround ((double) whole / period);
        CHECK (worst < 0.23, "sine and triangle in step: largest difference %.3f", worst);
        CHECK (std::fabs ((double) high / (double) whole - 0.5) < 0.01, "square: high for %.1f%% of the time", 100.0 * high / (double) whole);
        CHECK (wrong < (int) tr.size() / 100, "square high while the triangle rises (%d samples disagree)", wrong);
        CHECK (falls >= cycles - 1 && falls <= cycles + 1, "sawtooth: falls once a cycle (%d, %d cycles)", falls, cycles);
        for (int o = 0; o < kNumOutputs; ++o)
        {
            const double dc = mean (renderNote (solo (o), 45, 0.5));
            CHECK (std::fabs (dc) < 0.002, "%s: no DC (%.4f)", kOutName[o], dc);
        }
    }
}

// ------------------------------------------------------------------------------------------------ the wavefolder

static void testFolder()
{
    const double f = hz (45);
    auto upper = [f] (const std::vector<float>& v) { double s = 0.0; for (int h = 3; h <= 21; h += 2) s += component (v, f * h); return s; };
    // Wavefold at the left is the plain sine; further right, more folds
    {
        Params p = solo (OutFold);
        auto w = rawWaves (p, 45);
        CHECK (difference (w[OutFold], w[OutSine]) < 0.02, "Wavefold 0 = sine (difference %.4f)", difference (w[OutFold], w[OutSine]));
        const auto plain = renderNote (p, 45, 0.5);
        CHECK (upper (plain) / component (plain, f) < 0.01, "Wavefold 0: no upper harmonics (%.4f)", upper (plain) / component (plain, f));
        int previous = turnsOf (w[OutFold]);
        std::printf ("wavefolder on a 110 Hz note (turns in 4096 samples, level against the sine):");
        for (float fold : { 0.25f, 0.5f, 0.75f, 1.0f })
        {
            p.fold = fold;
            const auto v = rawWaves (p, 45)[OutFold];
            const int turns = turnsOf (v);
            const double level = dB (rms (renderNote (p, 45, 0.5)) / rms (plain));
            std::printf (" %.2f: %d turns %+.1f dB;", fold, turns, level);
            CHECK (turns > previous, "Wavefold %.2f: more folds (%d turns, before %d)", fold, turns, previous);
            CHECK (peak (v) < 1.1 && level > -6.0 && level < 3.0, "Wavefold %.2f: stays at a similar level (%+.1f dB, peak %.2f)", fold, level, peak (v));
            previous = turns;
        }
        std::printf ("\n");
    }
    // The Wavefold CV input: the slider plus Mod times the patched source, within the slider's travel
    {
        auto at = [] (float fold, float mod)
        {
            Params p = solo (OutFold);
            p.fold = fold; p.foldMod = mod; p.foldFrom = PatVelocity;
            return renderNote (p, 45, 0.4);
        };
        auto knob = [] (float fold) { Params p = solo (OutFold); p.fold = fold; return renderNote (p, 45, 0.4); };
        CHECK (difference (at (0.0f, 1.0f), knob (1.0f)) < 0.002, "Mod 100%% of a full source covers the whole slider (%.5f)", difference (at (0.0f, 1.0f), knob (1.0f)));
        CHECK (difference (at (0.2f, 0.5f), knob (0.7f)) < 0.002, "0.2 + 50%% = 0.7");
        CHECK (difference (at (0.8f, 1.0f), knob (1.0f)) < 0.002, "never past the right end");
        CHECK (difference (at (0.7f, -0.5f), knob (0.2f)) < 0.002, "Mod to the left takes fold away");
        CHECK (difference (at (0.2f, -1.0f), knob (0.0f)) < 0.002, "never past the left end");
        CHECK (difference (at (0.4f, 0.0f), knob (0.4f)) < 1.0e-6, "Mod 0: the patch does nothing");
        // the panel is told the amount really applied
        Params p = solo (OutFold);
        p.fold = 0.2f; p.foldMod = 0.5f; p.foldFrom = PatVelocity;
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        e.noteOn (45, 0.8f);
        render (e, p, 0.2);
        CHECK (std::fabs (e.playedFold() - 0.6f) < 0.002f, "the panel's Wavefold marker: %.3f, expected 0.600", e.playedFold());
    }
}

// ------------------------------------------------------------------------------------------------ aliasing

static void testAliasing()
{
    struct Case { const char* name; Params p; double limit; };
    std::vector<Case> cases;
    for (int o = 0; o < kNumOutputs; ++o) cases.push_back ({ kOutName[o], solo (o), -50.0 });
    { Params p = solo (OutFold); p.fold = 1.0f; cases.push_back ({ "fold at full", p, -40.0 }); }
    { Params p = solo (OutFold); p.fold = 0.4f; p.foldFrom = PatSaw; p.foldMod = 0.35f; cases.push_back ({ "saw into Wavefold", p, -40.0 }); }
    // hard sync from the Source (at the note), the oscillator 7.3 semitones above: it repeats with the note
    {
        static const char* names[4] = { "synced square", "synced saw", "synced triangle", "synced sine" };
        for (int o = 0; o < 4; ++o)
        {
            Params p = solo (o);
            p.syncFrom = SyncSource; p.coarse = 7.3f;
            cases.push_back ({ names[o], p, -40.0 });
        }
    }
    std::printf ("aliasing and noise below the harmonics, notes C6 and C7 (dB):\n  %-18s %8s %8s %8s\n", "", "2x", "4x", "8x");
    for (auto& c : cases)
    {
        double worst[3] = { -200.0, -200.0, -200.0 };
        for (int q = 0; q < 3; ++q)
            for (int note : { 84, 96 })
            {
                Params p = c.p;
                p.quality = q;
                auto v = renderNote (p, note, 32768.0 / kSr + 0.01);
                worst[q] = std::max (worst[q], aliasDb (v, hz (note)));
            }
        std::printf ("  %-18s %8.1f %8.1f %8.1f\n", c.name, worst[0], worst[1], worst[2]);
        CHECK (worst[1] < c.limit, "%s at 4x: aliasing %.1f dB (limit %.0f)", c.name, worst[1], c.limit);
    }
}

// ------------------------------------------------------------------------------------------------ hard sync

static void testSync()
{
    // From the Source: the oscillator starts a new cycle with every cycle of the Source, so whatever its own pitch it
    // repeats at the Source's
    for (int o : { OutSquare, OutSaw, OutTri, OutSine })
        for (float coarse : { -0.4f, 7.3f, 17.5f })
        {
            Params p = solo (o);
            p.coarse = coarse;
            p.syncFrom = SyncSource;
            const auto v = renderNote (p, 45, 0.75);
            const double off = aliasDb (v, hz (45));
            CHECK (off < -40.0 && component (v, hz (45)) > 0.005,
                   "hard sync (%s, Coarse %+.1f): repeats at the Source's pitch (%.1f dB away from it, fundamental %.4f)",
                   kOutName[o], coarse, off, component (v, hz (45)));
        }
    // It really is a reset: just after each Source cycle begins the sawtooth is back at the bottom
    {
        Params p = solo (OutSaw);
        p.coarse = 7.3f; p.syncFrom = SyncSource; p.srcWave = SourceSaw;
        const auto w = rawWaves (p, 33);
        const auto& src = w[Engine::kScopeSource];
        const auto& saw = w[OutSaw];
        int resets = 0, wrong = 0;
        for (size_t i = 1; i + 4 < src.size(); ++i)
            if (src[i] - src[i - 1] < -0.5f)
            {
                ++resets;
                if (saw[i + 2] > -0.8f) ++wrong;
                i += 3;
            }
        CHECK (resets >= 3 && wrong == 0, "the sawtooth restarts with the Source (%d of %d did not)", wrong, resets);
    }
    // From the side chain: each rising zero crossing of a 220 Hz sine
    {
        Params p = solo (OutSaw);
        p.coarse = 7.3f;
        p.syncFrom = SyncSidechain;
        auto sc = [] (double time) { return (float) (0.5 * std::sin (6.283185307179586 * 220.0 * time)); };
        const double locked = aliasDb (renderNote (p, 45, 0.75, 0.25, 1.0f, sc), 220.0);
        CHECK (locked < -35.0, "hard sync from the side chain: repeats at 220 Hz (%.1f dB away from it)", locked);
        // and silence on the side chain leaves it free
        const double free = fundamentalHz (renderNote (p, 45, 0.6), 130.0, 210.0);
        CHECK (std::fabs (free - hz (52.3)) < 0.5, "no side chain signal: free %.2f Hz", free);
    }
    // Sync changes the sound
    {
        Params p = solo (OutSaw);
        p.coarse = 9.5f;
        const auto a = renderNote (p, 45, 0.5);
        p.syncFrom = SyncSource;
        CHECK (difference (renderNote (p, 45, 0.5), a) > 0.2, "sync with Coarse +9.5 changes the sound");
    }
}

// ------------------------------------------------------------------------------------------------ linear FM

static void testFm()
{
    Params p = solo (OutSine);
    const auto plain = renderNote (p, 57, 0.5);
    p.fmFrom = PatSource;
    CHECK (difference (renderNote (p, 57, 0.5), plain) == 0.0, "FM depth 0 changes nothing");
    p.fmDepth = 0.4f;
    CHECK (difference (renderNote (p, 57, 0.5), plain) > 0.3, "linear FM changes the sine");
    // From a source at the same frequency it keeps the pitch
    p.fmDepth = 0.3f;
    const double kept = fundamentalHz (renderNote (p, 57, 0.6), 150.0, 300.0);
    CHECK (std::fabs (kept - 220.0) < 0.6, "linear FM keeps the pitch (%.2f Hz)", kept);
    // It follows the note: the same colour on a low note and two octaves up
    {
        auto colour = [&p] (int note) { auto v = renderNote (p, note, 0.6); return component (v, 2.0 * hz (note)) / component (v, hz (note)); };
        const double low = colour (45), high = colour (69);
        CHECK (low > 0.05 && std::fabs (high / low - 1.0) < 0.05, "linear FM sounds the same up the keyboard (%.3f, %.3f)", low, high);
    }
    // At full depth from a square wave LFO: up to 6 times the frequency; downwards it stops (no through-zero)
    {
        Params q = solo (OutSquare);
        q.fmFrom = PatLfo; q.lfoWave = LfoSquare; q.lfoRate = 0.5f; q.fmDepth = 1.0f;
        Engine e;
        e.setParams (q);
        e.prepare (kSr, kBlock);
        e.noteOn (45, 1.0f);
        auto first = render (e, q, 1.0);
        auto second = render (e, q, 1.0);
        const std::vector<float> up (first.begin() + 4800, first.end() - 4800);
        CHECK (std::fabs (risingCrossingsHz (up) - 660.0) < 3.0, "linear FM up: %.1f Hz (6 x 110)", risingCrossingsHz (up));
        const std::vector<float> down (second.begin() + 14400, second.end() - 4800);
        int crossings = 0;
        for (size_t i = 1; i < down.size(); ++i) if (down[i - 1] < -0.1f && down[i] > 0.1f) ++crossings;
        CHECK (crossings == 0, "linear FM down: stopped (%d cycles)", crossings);
    }
}

// ------------------------------------------------------------------------------------------------ the patch bay

static void testRoutes()
{
    const char* names[kNumPatch] = { "Off", "Source", "Side chain", "LFO", "Envelope", "Velocity", "Mod wheel", "Aftertouch",
                                     "Square", "Saw", "Triangle", "Sine", "Fold" };
    auto sc = [] (double time) { return (float) (0.6 * std::sin (6.283185307179586 * 331.0 * time)); };
    auto play = [&] (const Params& p)
    {
        Engine e;
        e.setParams (p);
        e.modWheel (0.6f);
        e.aftertouch (0.6f);
        e.prepare (kSr, kBlock);
        e.noteOn (45, 0.6f);
        return render (e, p, 1.2, sc);
    };
    std::printf ("patch bay: how much each lead changes the sound (0 = not at all)\n  %-11s %8s %8s\n", "from", "to FM", "to Fold");
    for (int s = 1; s < kNumPatch; ++s)
    {
        double d[2];
        for (int dest = 0; dest < 2; ++dest)
        {
            Params p = solo (dest == 0 ? OutSine : OutFold);
            p.ampMode = AmpEnv;
            p.lfoRate = 3.0f;
            p.velocity = 0.0f;
            if (dest == 0) p.fmDepth = 0.5f;
            if (dest == 1) { p.fold = 0.2f; p.foldMod = 0.6f; }
            const auto off = play (p);
            if (dest == 0) p.fmFrom = s; else p.foldFrom = s;
            const auto on = play (p);
            d[dest] = difference (on, off);
            CHECK (finite (on) && peak (on) < 1.0, "%s to %d: finite and bounded (peak %.2f)", names[s], dest, peak (on));
            CHECK (d[dest] > 0.03, "%s to %s changes the sound (%.3f)", names[s], dest == 0 ? "FM" : "Fold", d[dest]);
        }
        std::printf ("  %-11s %8.2f %8.2f\n", names[s], d[0], d[1]);
    }
    // Every output patched back into both inputs at full, with hard sync, high and low: stays bounded
    double worst = 0.0;
    bool ok = true;
    for (int s = PatSquare; s <= PatFold; ++s)
        for (float sign : { 1.0f, -1.0f })
            for (int note : { 24, 72, 120 })
            {
                Params p;
                for (float& m : p.mix) m = 1.0f;
                p.fmFrom = s; p.foldFrom = s;
                p.fmDepth = 1.0f; p.foldMod = sign; p.fold = 0.5f;
                p.syncFrom = SyncSource;
                auto v = renderNote (p, note, 0.15, 0.0);
                ok = ok && finite (v);
                worst = std::max (worst, peak (v));
            }
    CHECK (ok && worst < 3.0, "own outputs patched back at full: finite, loudest %.2f", worst);
}

// ------------------------------------------------------------------------------------------------ LFO

static void testLfo()
{
    // Rate: the position after t seconds is rate x t
    for (float rate : { 0.02f, 1.0f, 7.3f, 30.0f })
    {
        Params p;
        p.lfoRate = rate;
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        render (e, p, 2.5);
        const double want = std::fmod ((double) rate * 2.5, 1.0);
        double err = std::fabs ((double) e.lfoPhase() - want);
        err = std::min (err, 1.0 - err);
        CHECK (err < 0.01, "LFO %.2f Hz: position %.3f, expected %.3f", rate, e.lfoPhase(), want);
    }
    // The waves, read every 10 ms over 4 s at 1 Hz
    for (int w = 0; w <= LfoRandom; ++w)
    {
        Params p;
        p.lfoWave = w; p.lfoRate = 1.0f;
        Engine e;
        e.setParams (p);
        e.prepare (kSr, 480);
        std::vector<float> v, buf (480);
        float* ch[1] = { buf.data() };
        for (int k = 0; k < 400; ++k) { e.setParams (p); e.process (ch, 1, 480); v.push_back (e.lfoValue()); }
        const double hi = *std::max_element (v.begin(), v.end()), lo = *std::min_element (v.begin(), v.end());
        CHECK (finite (v) && hi <= 1.001 && lo >= -1.001 && hi - lo > 0.5, "LFO wave %d: range %.2f .. %.2f", w, lo, hi);
        int jumps = 0;
        for (size_t i = 1; i < v.size(); ++i) if (std::fabs (v[i] - v[i - 1]) > 0.3f) ++jumps;
        if (w == LfoRandom) CHECK (jumps >= 1 && jumps <= 5, "random: a new value once a cycle (%d jumps in 4 s)", jumps);
        if (w == LfoSine || w == LfoTri) CHECK (jumps == 0, "LFO wave %d is smooth (%d jumps)", w, jumps);
    }
}

// ------------------------------------------------------------------------------------------------ voices

static void testVoices()
{
    for (int menu : { 0, 3, 7 })
    {
        Params p;
        p.voices = menu;
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        for (int k = 0; k < 9; ++k) e.noteOn (48 + 3 * k, 0.8f);
        auto v = render (e, p, 0.3);
        const int want = std::min (9, menu + 1);
        CHECK (e.runningVoices() == want, "voices menu %d: %d running, expected %d", menu, e.runningVoices(), want);
        CHECK (finite (v) && peak (v) < 4.0, "voices menu %d: bounded (peak %.2f)", menu, peak (v));
        e.allNotesOff();
        render (e, p, 6.0);
        CHECK (e.runningVoices() == 0, "voices menu %d: after release %d voices still run", menu, e.runningVoices());
    }
    // stealing: a fifth note on 4 voices fades the oldest out: no click
    {
        Params p;
        p.envAttack = 0.0f;
        for (float& m : p.mix) m = 0.0f;
        p.mix[OutSine] = 1.0f;
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        for (int k = 0; k < 4; ++k) e.noteOn (48 + 5 * k, 1.0f);
        auto steady = render (e, p, 0.5);
        e.noteOn (80, 1.0f);
        auto after = render (e, p, 0.1);
        auto settled = render (e, p, 0.4);          // the new chord (the high note has bigger steps of its own)
        const double s0 = maxStep (settled, (size_t) (0.1 * kSr)), s1 = maxStep (after);
        CHECK (s1 < 1.2 * s0 + 0.002, "stealing: biggest step %.4f (steady %.4f)", s1, s0);
        CHECK (e.runningVoices() == 4, "stealing keeps 4 voices (%d)", e.runningVoices());
        std::printf ("voices: stealing a voice: biggest step %.4f (steady %.4f)\n", s1, s0);
    }
    // Mono: last note wins; releasing it goes back to the one still held
    {
        Params p = solo (OutTri);
        p.ampMode = AmpEnv; p.voices = 0;
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        e.noteOn (57, 1.0f);
        e.noteOn (64, 1.0f);
        render (e, p, 0.3);
        auto a = render (e, p, 0.5);
        e.noteOff (64);
        render (e, p, 0.1);
        auto b = render (e, p, 0.5);
        CHECK (std::fabs (risingCrossingsHz (a) - hz (64)) < 0.5 && std::fabs (risingCrossingsHz (b) - hz (57)) < 0.5,
               "mono: %.1f Hz then %.1f Hz", risingCrossingsHz (a), risingCrossingsHz (b));
        CHECK (e.runningVoices() == 1, "mono: one voice (%d)", e.runningVoices());
    }
    // Drone: sounds with no note, at note 48
    {
        Params p = solo (OutTri);
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        render (e, p, 0.3);
        auto v = render (e, p, 0.5);
        CHECK (rms (v) > 0.05 && std::fabs (risingCrossingsHz (v) - hz (48)) < 0.3, "drone with no note: rms %.3f at %.1f Hz", rms (v), risingCrossingsHz (v));
    }
    // Env: silent with no note; velocity changes the loudness by the Velocity amount
    {
        Params p;
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        auto v = render (e, p, 0.3);
        CHECK (peak (v) == 0.0, "env with no note: silent (%g)", peak (v));
        p.velocity = 1.0f;
        const double loud = rms (renderNote (p, 60, 0.5, 0.4, 1.0f)), soft = rms (renderNote (p, 60, 0.5, 0.4, 0.5f));
        CHECK (std::fabs (dB (soft / loud) - dB (0.5)) < 0.3, "velocity 100%%: half velocity is %.1f dB", dB (soft / loud));
        p.velocity = 0.0f;
        const double l2 = rms (renderNote (p, 60, 0.5, 0.4, 1.0f)), s2 = rms (renderNote (p, 60, 0.5, 0.4, 0.2f));
        CHECK (std::fabs (dB (s2 / l2)) < 0.05, "velocity 0%%: same loudness (%.2f dB)", dB (s2 / l2));
    }
}

// ------------------------------------------------------------------------------------------------ first load, levels

static void testDefaults()
{
    Params p;          // exactly the first-load settings
    auto v = renderNote (p, 60, 1.0, 0.0, 100.0f / 127.0f);
    const double r = rms (v, (size_t) (0.3 * kSr), v.size());
    std::printf ("first load, one note C4: %.1f dB RMS, peak %.2f\n", dB (r), peak (v));
    CHECK (r > 0.06 && peak (v) < 0.9, "the first-load sound is clear (rms %.3f, peak %.2f)", r, peak (v));
    CHECK (rms (v, 0, (size_t) (0.1 * kSr)) > 0.05, "and starts at once");
    {
        Engine e;
        e.setParams (p);
        e.prepare (kSr, kBlock);
        e.noteOn (48, 0.8f); e.noteOn (55, 0.8f); e.noteOn (60, 0.8f); e.noteOn (64, 0.8f);
        auto w = render (e, p, 1.0);
        std::printf ("first load, four-note chord: peak %.2f\n", peak (w));
        CHECK (peak (w) < 1.0, "a four-note chord stays below full scale (%.2f)", peak (w));
        const float lamp = e.takeOutputPeak();
        CHECK (std::fabs (lamp - peak (w)) < 0.001, "the output lamps see the peak (%.3f)", lamp);
        CHECK (e.takeOutputPeak() == 0.0f, "and start again from zero");
    }
    for (float& m : p.mix) m = 0.0f;
    CHECK (peak (renderNote (p, 60, 0.3)) < 1.0e-6, "all levels at 0: silent");
    Params q;
    for (float& m : q.mix) m = 1.0f;
    q.voices = 7;
    Engine e;
    e.setParams (q);
    e.prepare (kSr, kBlock);
    for (int k = 0; k < 8; ++k) e.noteOn (40 + 7 * k, 1.0f);
    auto w = render (e, q, 1.0);
    std::printf ("8 notes, all five levels full: peak %.2f\n", peak (w));
    CHECK (peak (w) < 5.0, "8 notes at full levels: peak %.2f", peak (w));
}

// ------------------------------------------------------------------------------------------------ clicks and automation

static void testNoClicks()
{
    // On a smooth sound (the folder with a sine), switch the things that are switches: leads into Fold, Quality, Amp
    // mode, Voices. No step much bigger than the steady sound's own.
    Params p = solo (OutFold);
    p.fold = 0.25f;
    p.foldMod = 0.2f;
    p.ampMode = AmpEnv;
    p.envAttack = 0.0f; p.envSustain = 1.0f;
    Engine e;
    e.setParams (p);
    e.modWheel (0.5f);
    e.prepare (kSr, kBlock);
    e.noteOn (48, 0.7f);
    p.foldFrom = PatEnvelope;                       // the most folded of the leads below: the reference
    auto steady = render (e, p, 0.5);
    std::vector<float> all;
    const int leads[] = { PatOff, PatVelocity, PatModWheel, PatEnvelope, PatAftertouch, PatOff };
    for (int t = 0; t < 36; ++t)
    {
        p.foldFrom = leads[t % 6];
        if (t % 7 == 3) p.quality = (t / 7) % 3;
        if (t == 12) p.ampMode = AmpDrone;
        if (t == 20) p.ampMode = AmpEnv;
        if (t == 24) p.voices = 0;
        if (t == 30) p.voices = 5;
        auto v = render (e, p, 0.05);
        all.insert (all.end(), v.begin(), v.end());
    }
    const double ref = maxStep (steady, 4000), sw = maxStep (all);
    std::printf ("switching patch leads, quality, Env / Drone while playing: biggest step %.4f (steady %.4f)\n", sw, ref);
    CHECK (sw < 1.6 * ref + 0.002, "switching: biggest step %.4f vs %.4f", sw, ref);

    // Knobs jumped from one end to the other while a sine plays: smoothed
    Params k = solo (OutSine);
    Engine ek;
    ek.setParams (k);
    ek.prepare (kSr, kBlock);
    auto base = render (ek, k, 0.4);
    std::vector<float> jumps;
    for (int t = 0; t < 8; ++t)
    {
        k.volume = (t & 1) ? 0.2f : std::sqrt (0.5f);
        k.mix[OutSine] = (t & 2) ? 0.2f : 1.0f;
        auto v = render (ek, k, 0.07);
        jumps.insert (jumps.end(), v.begin(), v.end());
    }
    CHECK (maxStep (jumps) < 1.5 * maxStep (base, 4000) + 0.001, "Volume and level jumps are smoothed (%.4f vs %.4f)", maxStep (jumps), maxStep (base, 4000));

    // Heavy random automation of everything, with a noisy side chain, at several project rates
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        std::mt19937 g (9u + (unsigned) rate);
        std::uniform_real_distribution<float> u (0.0f, 1.0f);
        auto pick = [&] (int n) { return std::min (n - 1, (int) (u (g) * (float) n)); };
        Params a;
        Engine ea;
        ea.setParams (a);
        ea.prepare (rate, 512);
        double worst = 0.0;
        bool ok = true;
        std::vector<float> buf (512), side (512);
        float* ch[1] = { buf.data() };
        const int blocks = rate > 100000.0 ? 250 : 500;
        for (int b = 0; b < blocks; ++b)
        {
            auto often = [&] { return u (g) < 0.15f; };
            if (often()) a.coarse = (u (g) - 0.5f) * 96.0f;
            if (often()) a.fine = u (g) * 2.0f - 1.0f;
            if (often()) a.srcRatio = pick (kNumRatios);
            if (often()) a.srcFine = u (g) * 2.0f - 1.0f;
            if (often()) a.srcWave = pick (4);
            if (often()) a.srcKeys = u (g) < 0.7f;
            if (often()) a.fmFrom = pick (kNumPatch);
            if (often()) a.fmDepth = u (g);
            if (often()) a.syncFrom = pick (3);
            if (often()) a.fold = u (g);
            if (often()) a.foldFrom = pick (kNumPatch);
            if (often()) a.foldMod = u (g) * 2.0f - 1.0f;
            if (often()) a.lfoRate = 0.02f + u (g) * 29.98f;
            if (often()) a.lfoWave = pick (6);
            if (often()) a.scGain = u (g) * 24.0f;
            for (float& m : a.mix) if (often()) m = u (g);
            if (often()) a.volume = u (g) * 0.7f;
            if (often()) a.envAttack = u (g) * 0.5f;
            if (often()) a.envRelease = u (g) * 0.6f;
            if (u (g) < 0.03f) a.ampMode = pick (2);
            if (u (g) < 0.05f) a.voices = pick (8);
            if (often()) a.glide = u (g) < 0.5f ? 0.0f : u (g);
            if (u (g) < 0.05f) a.quality = pick (3);
            if (u (g) < 0.05f) a.snap = pick (3);
            if (u (g) < 0.05f) a.scale = pick (29);
            if (u (g) < 0.05f) a.key = pick (12);
            if (u (g) < 0.2f) ea.noteOn (30 + pick (60), u (g));
            if (u (g) < 0.15f) ea.noteOff (30 + pick (60));
            if (u (g) < 0.02f) ea.allNotesOff();
            if (u (g) < 0.1f) ea.pitchBend (u (g) * 4.0f - 2.0f);
            if (u (g) < 0.1f) ea.modWheel (u (g));
            if (u (g) < 0.1f) ea.aftertouch (u (g));
            for (float& s : side) s = u (g) * 2.0f - 1.0f;
            ea.setParams (a);
            ea.process (ch, 1, 512, side.data());
            if (! finite (buf)) ok = false;
            worst = std::max (worst, peak (buf));
        }
        std::printf ("heavy random automation of every setting at %.0f Hz: finite %s, loudest peak %.2f\n", rate, ok ? "yes" : "NO", worst);
        CHECK (ok && worst < 8.0, "heavy automation: finite and bounded (peak %.2f)", worst);
    }
}

// Quality settings sound the same (level and pitch)
static void testQuality()
{
    Params p;
    double r[3];
    for (int q = 0; q < 3; ++q) { p.quality = q; r[q] = rms (renderNote (p, 57, 0.5)); }
    CHECK (std::fabs (dB (r[0] / r[1])) < 0.5 && std::fabs (dB (r[2] / r[1])) < 0.3,
           "2x, 4x, 8x levels: %.2f, 0, %.2f dB", dB (r[0] / r[1]), dB (r[2] / r[1]));
}

// Skipping the outputs nobody listens to changes nothing that is heard.
static void testTrim()
{
    for (int t = 0; t < 5; ++t)
    {
        Params p;
        if (t == 1) { for (float& m : p.mix) m = 0.0f; p.mix[OutTri] = 0.8f; p.fmFrom = PatSaw; p.fmDepth = 0.3f; }
        if (t == 2) { p.syncFrom = SyncSource; p.mix[OutSquare] = 0.6f; p.foldFrom = PatLfo; p.foldMod = 0.5f; }
        if (t == 3) { for (float& m : p.mix) m = 0.0f; p.mix[OutSquare] = 0.8f; p.fmFrom = PatFold; p.fmDepth = 0.5f; }
        if (t == 4) { p.syncFrom = SyncSource; p.fmDepth = 0.2f; p.mix[OutSine] = 0.4f; p.foldFrom = PatSine; p.foldMod = -0.5f; }
        std::vector<float> v[2];
        for (int k = 0; k < 2; ++k)
        {
            Engine e;
            e.setTrim (k == 0);
            e.setParams (p);
            e.prepare (kSr, kBlock);
            e.noteOn (50, 0.9f);
            e.noteOn (62, 0.9f);
            v[k] = render (e, p, 0.5);
        }
        double d = 0.0;
        for (size_t i = 0; i < v[0].size(); ++i) d = std::max (d, (double) std::fabs (v[0][i] - v[1][i]));
        CHECK (d < 1.0e-6, "set-up %d: skipping unused outputs changes nothing (%g)", t, d);
    }
}

// ------------------------------------------------------------------------------------------------ presets

static std::vector<float> renderAt (const Params& p, double sr, int note, double len, double skip, float wheel = 0.0f,
                                    int chord = 0)
{
    Engine e;
    e.setParams (p);
    e.modWheel (wheel);
    e.prepare (sr, kBlock);
    e.noteOn (note, 100.0f / 127.0f);
    if (chord > 0) { e.noteOn (note + 7, 100.0f / 127.0f); e.noteOn (note + 12, 100.0f / 127.0f); e.noteOn (note + 16, 100.0f / 127.0f); }
    std::vector<float> v ((size_t) ((len + skip) * sr));
    for (size_t pos = 0; pos < v.size(); pos += kBlock)
    {
        const int n = (int) std::min<size_t> (kBlock, v.size() - pos);
        float* ch[1] = { v.data() + pos };
        e.process (ch, 1, n);
    }
    return std::vector<float> (v.begin() + (long) (skip * sr), v.end());
}

static void testPresets()
{
    using namespace presets;
    CHECK (kNumPresets == 13 && kNumManual == 3, "Init, 3 from the manual and 9 more (%d)", kNumPresets);
    for (int i = 0; i < kNumPresets; ++i)
        for (int j = i + 1; j < kNumPresets; ++j)
            CHECK (std::string (name (i)) != name (j), "preset names %d and %d are the same", i, j);
    CHECK (renderAt (get (0), kSr, 60, 0.3, 0.0) == renderAt (Params(), kSr, 60, 0.3, 0.0), "Init is the first-load sound");

    const Params def;
    std::printf ("presets (C4, velocity 100; dB against Init, 48 kHz; peak of a four-note chord):\n");
    for (int i = 0; i < kNumPresets; ++i)
    {
        const Params p = get (i);
        CHECK (p.snap == def.snap && p.scale == def.scale && p.key == def.key && p.quality == def.quality,
               "preset %d (%s) touches Pitch Snap, Scale, Key or Quality", i, name (i));
        CHECK (p.fmFrom != PatSidechain && p.foldFrom != PatSidechain && p.syncFrom != SyncSidechain,
               "preset %d (%s) needs the side chain", i, name (i));
        // every setting inside its range
        auto unit = [] (float v) { return v >= 0.0f && v <= 1.0f; };
        bool ok = std::fabs (p.coarse) <= 48 && std::fabs (p.fine) <= 1 && p.srcRatio >= 0 && p.srcRatio < kNumRatios
               && std::fabs (p.srcFine) <= 1 && p.srcWave >= 0 && p.srcWave <= 3 && p.fmFrom >= 0 && p.fmFrom < kNumPatch
               && p.foldFrom >= 0 && p.foldFrom < kNumPatch && p.syncFrom >= 0 && p.syncFrom <= 2 && unit (p.fmDepth)
               && unit (p.fold) && std::fabs (p.foldMod) <= 1 && p.lfoRate >= 0.02f && p.lfoRate <= 30.0f && p.lfoWave >= 0
               && p.lfoWave <= 5 && unit (p.volume) && unit (p.envAttack) && unit (p.envDecay) && unit (p.envSustain)
               && unit (p.envRelease) && unit (p.velocity) && p.voices >= 0 && p.voices <= 7 && unit (p.glide);
        for (float m : p.mix) ok = ok && unit (m);
        CHECK (ok, "preset %d (%s): a setting is out of range", i, name (i));

        // Struck sounds (little or no sustain) are measured over the start of the note; slow ones over a longer stretch.
        const bool drone = p.ampMode == AmpDrone;
        const bool struck = ! drone && p.envSustain < 0.2f;
        const double skip = struck ? 0.0 : (p.envAttack > 0.6f ? 1.5 : 0.6);
        const double len = struck ? 0.3 : (drone ? 12.5 : (p.envAttack > 0.6f ? 3.0 : 2.0));
        double d60 = 0.0;
        for (double rate : { 44100.0, 48000.0, 96000.0 })
            for (int note : { 36, 60, 84 })
            {
                if (rate != 48000.0 && note != 60) continue;
                const auto v = renderAt (p, rate, note, len, skip);
                const auto r = renderAt (init(), rate, note, len, skip);
                const double d = dB (rms (v) / rms (r));
                const double limit = note == 60 ? 1.5 : 3.0;
                CHECK (finite (v) && peak (v) < 0.6, "preset %d (%s) at %.0f Hz, note %d: peak %.2f", i, name (i), rate, note, peak (v));
                CHECK (std::fabs (d) < limit, "preset %d (%s) at %.0f Hz, note %d: %+.1f dB against Init", i, name (i), rate, note, d);
                if (rate == 48000.0 && note == 60) d60 = d;
            }
        const double chord = peak (renderAt (p, kSr, 48, 3.0, 0.0, 0.0f, 1));
        CHECK (chord < 1.0, "preset %d (%s): a four-note chord peaks at %.2f", i, name (i), chord);
        std::printf ("  %-20s %+5.1f dB, chord peak %.2f\n", name (i), d60, chord);
        // it speaks at once enough to be heard (within the first second of the first note)
        CHECK (rms (renderAt (p, kSr, 60, 1.0, 0.0)) > 0.03, "preset %d (%s): quiet in the first second", i, name (i));
        // the same loudness at the other qualities
        const auto v4 = renderAt (p, kSr, 60, std::min (len, 2.0), skip);
        for (int q : { 0, 2 })
        {
            Params pq = p; pq.quality = q;
            const double d = dB (rms (renderAt (pq, kSr, 60, std::min (len, 2.0), skip)) / rms (v4));
            CHECK (std::fabs (d) < 1.0, "preset %d (%s) at quality %d: %+.2f dB from 4x", i, name (i), q, d);
        }
        CHECK (renderAt (p, kSr, 60, 0.3, 0.2) == renderAt (p, kSr, 60, 0.3, 0.2), "preset %d is not repeatable", i);
    }

    // What the presets are meant to do.
    {   // The manual's three patches use the outputs and leads the manual names
        const Params east = get (1), fm = get (2), folded = get (3);
        CHECK (east.mix[OutSquare] > 0 && east.mix[OutSaw] > 0 && east.mix[OutTri] > 0 && east.mix[OutSine] == 0
               && east.mix[OutFold] == 0 && east.ampMode == AmpEnv, "East Coast Voice: Square, Sawtooth and Triangle");
        CHECK (fm.mix[OutSine] > 0 && fm.mix[OutSquare] + fm.mix[OutSaw] + fm.mix[OutTri] + fm.mix[OutFold] == 0
               && fm.fmFrom == PatSource && fm.srcWave == SourceSine && fm.fmDepth > 0, "FM Voice: the Sine, a sine into FM");
        CHECK (folded.mix[OutFold] > 0 && folded.mix[OutSquare] + folded.mix[OutSaw] + folded.mix[OutTri] + folded.mix[OutSine] == 0
               && folded.foldFrom == PatSaw && folded.foldMod != 0, "Audio Rate Wavefolder: the Wavefold output, the saw into its CV");
    }
    auto find = [] (const char* n) { for (int i = 0; i < kNumPresets; ++i) if (std::string (name (i)) == n) return i; return 0; };
    {   // In tune: these repeat once for each C4
        for (const char* n : { "FM Voice", "Audio Rate Wavefolder", "Sync Sweep Lead", "Wheel Sync Lead" })
        {
            const double off = aliasDb (renderAt (get (find (n)), kSr, 60, 0.75, 1.5), hz (60));
            std::printf ("%s: energy away from the note's harmonics %.1f dB\n", n, off);
            CHECK (off < -35.0, "%s is in tune with the note (%.1f dB)", n, off);
        }
        // Glass Bell: 3.5 x, so it is meant to be inharmonic
        const double bell = aliasDb (renderAt (get (find ("Glass Bell")), kSr, 57, 0.75, 0.05), hz (57));   // (aliasDb reads 32768 samples)
        CHECK (bell > -20.0, "Glass Bell is inharmonic (%.1f dB)", bell);
    }
    {   // The mod wheel is really heard where a preset uses it, and so is every Wavefold lead
        for (const char* n : { "Wheel Sync Lead", "Glide Fold Bass" })
        {
            const Params p = get (find (n));
            const double w = difference (renderAt (p, kSr, 60, 1.0, 0.5, 1.0f), renderAt (p, kSr, 60, 1.0, 0.5));
            CHECK (w > 0.02, "%s: the mod wheel changes the sound (%.3f)", n, w);
        }
        for (int i = 1; i < kNumPresets; ++i)
        {
            const Params p = get (i);
            if (p.foldMod == 0.0f || p.foldFrom == PatOff || p.foldFrom == PatModWheel) continue;
            Params dry = p;
            dry.foldMod = 0.0f;
            const double d = difference (renderAt (p, kSr, 60, 3.0, 0.0), renderAt (dry, kSr, 60, 3.0, 0.0));
            CHECK (d > 0.05, "preset %d (%s): its Wavefold lead is heard (%.3f)", i, name (i), d);
        }
    }
}

// ------------------------------------------------------------------------------------------------ CPU

static double cpuPercent (const Params& p, int notes, bool scopeOn, double seconds = 6.0)
{
    Engine e;
    e.setParams (p);
    e.prepare (48000.0, 512);
    e.setScopeActive (scopeOn);
    for (int k = 0; k < notes; ++k) e.noteOn (40 + 5 * k, 0.9f);
    std::vector<float> buf (512), side (512);
    for (size_t i = 0; i < side.size(); ++i) side[i] = (float) std::sin (6.283185307179586 * (double) i / 109.0);
    float* ch[1] = { buf.data() };
    for (int b = 0; b < 20; ++b) e.process (ch, 1, 512, side.data());
    const int blocks = (int) (seconds * 48000.0 / 512.0);
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < blocks; ++b) { e.setParams (p); e.process (ch, 1, 512, side.data()); }
    const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    return secs / seconds * 100.0;
}

static void testCpu()
{
    // The heaviest set-up: all five outputs mixed, FM and hard sync from the Source, the folder moving.
    Params busy;
    busy.voices = 7;
    for (float& m : busy.mix) m = 0.6f;
    busy.fmFrom = PatSource; busy.fmDepth = 0.4f;
    busy.syncFrom = SyncSource;
    busy.foldFrom = PatTri; busy.fold = 0.5f; busy.foldMod = 0.5f;
    std::printf ("cpu (%% of one core, 48 kHz, 512-sample blocks, heaviest set-up):\n");
    std::printf ("  quality   1 voice   4 voices   8 voices   per voice\n");
    double c4at4 = 0.0, c8at4 = 0.0, c8at8 = 0.0;
    for (int q = 0; q < 3; ++q)
    {
        busy.quality = q;
        const double c1 = cpuPercent (busy, 1, false), c4 = cpuPercent (busy, 4, false), c8 = cpuPercent (busy, 8, false);
        std::printf ("  %dx        %5.2f     %5.2f      %5.2f      %5.2f\n", Engine::factorFor (q), c1, c4, c8, c8 / 8.0);
        if (q == 1) { c4at4 = c4; c8at4 = c8; }
        if (q == 2) c8at8 = c8;
    }
    Params first;
    std::printf ("  first-load sound, 4x, 4 voices: %.2f\n", cpuPercent (first, 4, false));
    CHECK (c4at4 < 10.0, "4 voices at 4x cost %.2f%% (limit 10%%)", c4at4);
    CHECK (c8at4 < 18.0, "8 voices at 4x cost %.2f%% (limit 18%%)", c8at4);
    CHECK (c8at8 < 38.0, "8 voices at 8x cost %.2f%% (limit 38%%)", c8at8);
    const double ci = cpuPercent (first, 0, false);
    std::printf ("  no note playing (Env, panel closed): %.2f\n", ci);
    CHECK (ci < 1.0, "no note playing costs %.2f%% (only the smoothing runs)", ci);
    const double cs = cpuPercent (first, 0, true);
    std::printf ("  no note playing, panel open (one voice runs for the scopes): %.2f\n", cs);
}

int main()
{
    testPitchRules();
    testFrequencies();
    testWaves();
    testFolder();
    testAliasing();
    testSync();
    testFm();
    testRoutes();
    testLfo();
    testVoices();
    testDefaults();
    testNoClicks();
    testQuality();
    testTrim();
    testPresets();
    testCpu();
    std::printf ("engine tests: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

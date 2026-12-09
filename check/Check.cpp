// TonalatorCheck: runs the plugin layer without a host.
//
//   1. The list of controls is exactly the stored one (golden/layout-0.1.0.txt: ids, order, version, ranges, defaults,
//      menu lists). From 0.1.0 on nothing may be renamed, reordered, re-ranged or removed; new controls only at the end.
//   2. Saved projects: this version's state comes back exactly (with the zoom and the chosen preset), and a project
//      saved by every earlier version (golden/state-<version>.xml, written once by that version) loads with every control
//      as it was saved. (From 0.2.0 on this file also plays old projects against a frozen copy of the earlier engine.)
//   3. The programs (Preset menu): Init sets every control to its default, each factory preset sets exactly what the
//      engine's Presets.h says; none touches Pitch Snap, Scale, Key or Quality; the chosen preset is saved with the
//      project.
//   4. Quality 2x / 4x / 8x: every setting is audible at the same loudness; changing it while playing does not click;
//      the first load makes a clear sound on the first note.
//   5. MIDI and side chain through the plugin: notes start where they are in the block; pitch bend, mod wheel and
//      aftertouch arrive; the side chain is read before the output overwrites it; with nothing patched it is ignored.
//   6. The panel: opens at every zoom with the right window size; "TONALATOR" fits between its ornaments at every zoom
//      (measured in the drawn pixels); every text fits, none touches another or a control; no controls overlap; every
//      menu entry and switch label fits; the right things are dimmed; the patch lamps, Zoom and Quality menus work;
//      the Wavefold marker follows the modulation; the panel stops recording when it closes.
//   7. Drawing: the fixed artwork is a stored picture; the live update costs much less than drawing the whole panel.
//   8. Heavy random automation through the plugin stays finite and bounded.
//   9. CPU of the whole plugin layer.
//
// The build workflow runs it on every push and fails if any check fails. "--snapshot <folder>" writes panel pictures.

#include "PluginEditor.h"
#include "PluginProcessor.h"
#include <tonalator/Presets.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

using namespace tonalator;

static int checks = 0, failures = 0;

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

static constexpr int kShippedControls = 33;                   // 0.1.0
static const char* const kVersions[] = { "0.1.0" };           // every version whose saved state is stored in golden/
static constexpr int kGoldenPreset = 6;                       // the preset chosen in the stored states (then every control moved)

static std::vector<juce::RangedAudioParameter*> allParams (TonalatorAudioProcessor& proc)
{
    std::vector<juce::RangedAudioParameter*> v;
    for (auto* base : proc.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (base))
            v.push_back (p);
    return v;
}

static float realValue (juce::RangedAudioParameter* p) { return p->convertFrom0to1 (p->getValue()); }
static void setReal (juce::RangedAudioParameter* p, float v) { p->setValueNotifyingHost (p->convertTo0to1 (v)); }
static juce::RangedAudioParameter* param (TonalatorAudioProcessor& proc, const char* id)
{
    return dynamic_cast<juce::RangedAudioParameter*> (proc.getValueTreeState().getParameter (id));
}
static void set (TonalatorAudioProcessor& proc, const char* id, float v) { setReal (param (proc, id), v); }

// ------------------------------------------------------------------------------------------------ 1. the control list

static juce::StringArray dumpLayout (TonalatorAudioProcessor& proc)
{
    juce::StringArray lines;
    int i = 0;
    for (auto* p : allParams (proc))
    {
        const auto& r = p->getNormalisableRange();
        juce::String line;
        line << i++ << " " << p->paramID << " v" << p->getVersionHint() << " | " << p->getName (100)
             << " | range " << juce::String (r.start, 4) << ".." << juce::String (r.end, 4) << " step " << juce::String (r.interval, 4)
             << " skew " << juce::String (r.skew, 4)
             << " | default " << juce::String (p->convertFrom0to1 (p->getDefaultValue()), 4);
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p)) line << " | choices " << c->choices.joinIntoString (";");
        if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr) line << " | switch";
        lines.add (line);
    }
    return lines;
}

static void testControlList (TonalatorAudioProcessor& proc, const juce::File& goldenDir)
{
    const auto now = dumpLayout (proc);
    juce::StringArray old;
    old.addLines (goldenDir.getChildFile ("layout-0.1.0.txt").loadFileAsString());
    old.removeEmptyStrings();
    CHECK (old.size() == kShippedControls, "reference list has %d controls", old.size());
    CHECK (now.size() >= old.size(), "control count %d is smaller than the shipped %d", now.size(), old.size());
    int same = 0;
    for (int i = 0; i < old.size() && i < now.size(); ++i)
    {
        if (old[i] == now[i]) ++same;
        else std::printf ("control %d differs:\n   shipped: %s\n   now:     %s\n", i, old[i].toRawUTF8(), now[i].toRawUTF8());
    }
    CHECK (same == old.size(), "%d of %d controls identical to 0.1.0 (ids, order, version, range, default, menus)", same, old.size());
    for (int i = old.size(); i < now.size(); ++i)
        CHECK (now[i].contains (" v2 "), "control added after 0.1.0 must be version 2: %s", now[i].toRawUTF8());
    // ids: no hyphens, spaces or accents
    for (auto* p : allParams (proc))
        CHECK (p->paramID.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"), "id %s", p->paramID.toRawUTF8());
    std::printf ("control list: %d controls, first %d identical to 0.1.0\n", now.size(), same);
}

// Written once per version (an existing file is never replaced): the control list of 0.1.0, and a saved state in the
// shape this version writes, a preset chosen and then every control at a random value.
static void writeGolden (const juce::File& goldenDir)
{
    goldenDir.createDirectory();
    const auto list = goldenDir.getChildFile ("layout-0.1.0.txt");
    if (! list.existsAsFile() && juce::String (JucePlugin_VersionString) == "0.1.0")
    {
        TonalatorAudioProcessor proc;
        list.replaceWithText (dumpLayout (proc).joinIntoString ("\n") + "\n", false, false, "\n");
        std::printf ("wrote %s\n", list.getFullPathName().toRawUTF8());
    }
    const auto f = goldenDir.getChildFile (juce::String ("state-") + JucePlugin_VersionString + ".xml");
    if (f.existsAsFile()) { std::printf ("%s exists: not replaced\n", f.getFullPathName().toRawUTF8()); return; }
    TonalatorAudioProcessor proc;
    proc.setCurrentProgram (kGoldenPreset);
    std::mt19937 g (2026u);
    for (auto* p : allParams (proc))
        p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
    proc.setZoom (3);
    juce::MemoryBlock block;
    proc.getStateInformation (block);
    if (auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize()))
    {
        xml->writeTo (f);
        std::printf ("wrote %s\n", f.getFullPathName().toRawUTF8());
    }
}

// ------------------------------------------------------------------------------------------------ 2. saved projects

static void compareAll (TonalatorAudioProcessor& a, TonalatorAudioProcessor& b, const char* what)
{
    auto pa = allParams (a), pb = allParams (b);
    CHECK (pa.size() == pb.size(), "%s: control count", what);
    int different = 0;
    for (size_t i = 0; i < pa.size() && i < pb.size(); ++i)
        if (std::fabs (realValue (pa[i]) - realValue (pb[i])) > 1.0e-4f)
        {
            ++different;
            std::printf ("  %s: %s is %g, expected %g\n", what, pa[i]->paramID.toRawUTF8(), realValue (pb[i]), realValue (pa[i]));
        }
    CHECK (different == 0, "%s: %d controls changed", what, different);
}

static void testSavedProjects (const juce::File& goldenDir)
{
    // This version: every control random, a zoom chosen
    {
        TonalatorAudioProcessor a;
        std::mt19937 g (31u);
        for (auto* p : allParams (a)) p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
        a.setZoom (4);
        juce::MemoryBlock block;
        a.getStateInformation (block);
        TonalatorAudioProcessor b;
        b.setStateInformation (block.getData(), (int) block.getSize());
        compareAll (a, b, "project saved by this version");
        CHECK (b.getZoom() == 4, "zoom saved with the project (%d)", b.getZoom());
    }
    // Every earlier version: its stored state file, loaded control by control
    for (const char* version : kVersions)
    {
        const auto f = goldenDir.getChildFile (juce::String ("state-") + version + ".xml");
        auto xml = juce::XmlDocument::parse (f);
        CHECK (xml != nullptr, "stored state of %s exists (%s)", version, f.getFullPathName().toRawUTF8());
        if (xml == nullptr) continue;
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (*xml, block);
        TonalatorAudioProcessor loaded;
        loaded.setStateInformation (block.getData(), (int) block.getSize());
        int checked = 0, wrong = 0;
        for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
        {
            auto* p = param (loaded, e->getStringAttribute ("id").toRawUTF8());
            if (p == nullptr) { ++wrong; std::printf ("  %s: control %s is gone\n", version, e->getStringAttribute ("id").toRawUTF8()); continue; }
            ++checked;
            const float want = (float) e->getDoubleAttribute ("value");
            if (std::fabs (realValue (p) - want) > 1.0e-4f) { ++wrong; std::printf ("  %s: %s is %g, saved %g\n", version, p->paramID.toRawUTF8(), realValue (p), want); }
        }
        CHECK (checked >= kShippedControls && wrong == 0, "project saved by %s: %d controls restored, %d wrong", version, checked, wrong);
        CHECK (loaded.getZoom() == (xml->hasAttribute ("zoom") ? xml->getIntAttribute ("zoom") : TonalatorAudioProcessor::kDefaultZoom), "%s: zoom", version);
        CHECK (loaded.shownPreset() == kGoldenPreset, "%s: the Preset menu shows %d (%d)", version, kGoldenPreset, loaded.shownPreset());
        // a saved state that does not say which preset was chosen shows "Custom"
        xml->removeAttribute ("preset");
        juce::MemoryBlock bare;
        juce::AudioProcessor::copyXmlToBinary (*xml, bare);
        TonalatorAudioProcessor custom;
        custom.setStateInformation (bare.getData(), (int) bare.getSize());
        std::unique_ptr<juce::AudioProcessorEditor> edBase (custom.createEditor());
        auto* e = dynamic_cast<TonalatorAudioProcessorEditor*> (edBase.get());
        CHECK (e != nullptr && e->getPanel().getPresetMenu().getText() == "Custom", "%s with no preset noted: the Preset menu reads Custom", version);
        std::printf ("saved project of %s: %d controls restored exactly\n", version, checked);
    }
    // A fresh instance plays at 4x and opens at 100 %
    TonalatorAudioProcessor fresh;
    CHECK (fresh.readParams().quality == 1 && Engine::factorFor (fresh.readParams().quality) == 4, "default Quality is 4x");
    CHECK (fresh.getZoom() == TonalatorAudioProcessor::kDefaultZoom && TonalatorAudioProcessor::kZooms[fresh.getZoom()] == 1.0f, "default zoom 100%%");
}

// ------------------------------------------------------------------------------------------------ 3. Init

static bool sameSettings (const Params& a, const Params& b)
{
    auto near = [] (float x, float y) { return std::fabs (x - y) < 1.0e-4f; };    // (stored as 0..1, so a rounding apart)
    bool same = near (a.coarse, b.coarse) && near (a.fine, b.fine) && a.srcRatio == b.srcRatio && near (a.srcFine, b.srcFine)
        && a.srcWave == b.srcWave && a.srcKeys == b.srcKeys && a.fmFrom == b.fmFrom && near (a.fmDepth, b.fmDepth)
        && a.syncFrom == b.syncFrom && near (a.fold, b.fold) && a.foldFrom == b.foldFrom && near (a.foldMod, b.foldMod)
        && near (a.lfoRate, b.lfoRate) && a.lfoWave == b.lfoWave && near (a.scGain, b.scGain) && near (a.volume, b.volume)
        && near (a.envAttack, b.envAttack) && near (a.envDecay, b.envDecay) && near (a.envSustain, b.envSustain)
        && near (a.envRelease, b.envRelease) && near (a.velocity, b.velocity) && a.ampMode == b.ampMode
        && a.voices == b.voices && near (a.glide, b.glide) && a.snap == b.snap && a.scale == b.scale && a.key == b.key
        && a.quality == b.quality;
    for (int o = 0; o < kNumOutputs; ++o) same = same && near (a.mix[o], b.mix[o]);
    return same;
}

static void testInit()
{
    TonalatorAudioProcessor proc;
    CHECK (sameSettings (Params(), proc.readParams()), "the control defaults are the engine's first-load settings");
    CHECK (proc.getProgramName (0) == "Init", "the first program is Init");
    std::mt19937 g (100u);
    for (auto* p : allParams (proc)) p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
    for (auto* p : allParams (proc)) p->setValueNotifyingHost (p->getDefaultValue());
    CHECK (sameSettings (Params(), proc.readParams()), "every control returns to its default (double-click)");
}

// Each factory preset sets exactly the engine's preset values (as stored by the controls) and leaves the player's
// Pitch Snap, Scale, Key and Quality alone, whatever they were.
static void testPresets()
{
    TonalatorAudioProcessor fresh;
    CHECK (fresh.getNumPrograms() == presets::kNumPresets && fresh.getCurrentProgram() == 0 && fresh.shownPreset() == 0,
           "%d programs, Init chosen at first", fresh.getNumPrograms());
    int wrongNames = 0, wrong = 0;
    for (int i = 0; i < presets::kNumPresets; ++i)
    {
        if (fresh.getProgramName (i) != presets::name (i)) ++wrongNames;
        TonalatorAudioProcessor proc;
        std::mt19937 g (200u + (unsigned) i);
        for (auto* p : allParams (proc)) p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
        const Params before = proc.readParams();
        proc.setCurrentProgram (i);
        const Params got = proc.readParams();
        Params want = presets::get (i);
        const bool kept = got.snap == before.snap && got.scale == before.scale && got.key == before.key && got.quality == before.quality;
        want.snap = got.snap; want.scale = got.scale; want.key = got.key; want.quality = got.quality;
        const bool same = sameSettings (want, got);
        if (! same || ! kept || proc.getCurrentProgram() != i || proc.shownPreset() != i)
            if (++wrong < 5) std::printf ("  preset %d (%s): values %s, Snap/Scale/Key/Quality %s\n", i, presets::name (i),
                                          same ? "right" : "WRONG", kept ? "kept" : "CHANGED");
    }
    CHECK (wrongNames == 0, "%d program names differ from the presets", wrongNames);
    CHECK (wrong == 0, "%d presets set the wrong values or touch Snap / Scale / Key / Quality", wrong);

    // the chosen preset, and an edit made afterwards, are saved with the project
    TonalatorAudioProcessor a;
    a.setCurrentProgram (4);
    set (a, "coarse", 5.0f);
    juce::MemoryBlock block;
    a.getStateInformation (block);
    TonalatorAudioProcessor b;
    b.setStateInformation (block.getData(), (int) block.getSize());
    CHECK (b.shownPreset() == 4 && b.getCurrentProgram() == 4, "the chosen preset is saved with the project (%d)", b.shownPreset());
    CHECK (std::fabs (realValue (param (b, "coarse")) - 5.0f) < 1.0e-3f, "an edit after choosing a preset is kept");
    std::printf ("presets: %d programs (Init + %d), each sets its values, none touches Snap / Scale / Key / Quality, saved with the project\n",
                 presets::kNumPresets, presets::kNumPresets - 1);
}

// ------------------------------------------------------------------------------------------------ audio helpers

struct Runner
{
    TonalatorAudioProcessor proc;
    double rate;
    int block;
    int channels = 2;
    bool side = false;
    juce::AudioBuffer<float> buffer { 2, 1 };
    juce::MidiBuffer midi;
    std::vector<float> out;
    std::function<float (long)> sideSignal;
    long clock = 0;

    explicit Runner (double sr = 48000.0, int blockSize = 256, bool withSidechain = false)
        : rate (sr), block (blockSize), side (withSidechain)
    {
        if (side)
        {
            auto layout = proc.getBusesLayout();
            layout.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
            proc.setBusesLayout (layout);
        }
        proc.setRateAndBufferSizeDetails (sr, blockSize);
        proc.prepareToPlay (sr, blockSize);
        channels = std::max (proc.getTotalNumInputChannels(), proc.getTotalNumOutputChannels());
        buffer.setSize (channels, blockSize);
    }
    void noteOn (int note, int sample = 0, int vel = 100) { midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) vel), sample); }
    void noteOff (int note, int sample = 0) { midi.addEvent (juce::MidiMessage::noteOff (1, note), sample); }
    void run (int blocks)
    {
        for (int b = 0; b < blocks; ++b)
        {
            buffer.clear();
            if (side && sideSignal)
                for (int i = 0; i < block; ++i)
                {
                    const float v = sideSignal (clock + i);
                    buffer.setSample (0, i, v);                 // the side chain shares these channels with the output
                    buffer.setSample (1, i, v);
                }
            proc.processBlock (buffer, midi);
            midi.clear();
            clock += block;
            const float* l = buffer.getReadPointer (0);
            out.insert (out.end(), l, l + block);
        }
    }
};

static double rmsOf (const std::vector<float>& v, size_t from, size_t to)
{
    double a = 0.0;
    for (size_t i = from; i < to && i < v.size(); ++i) a += (double) v[i] * v[i];
    return std::sqrt (a / (double) std::max<size_t> (1, to - from));
}
static double maxStepOf (const std::vector<float>& v, size_t from, size_t to)
{
    double m = 0.0;
    for (size_t i = from + 1; i < to && i < v.size(); ++i) m = std::max (m, (double) std::fabs (v[i] - v[i - 1]));
    return m;
}
static double diffOf (const std::vector<float>& a, const std::vector<float>& b, size_t from)
{
    double d = 0.0;
    size_t n = std::min (a.size(), b.size());
    for (size_t i = from; i < n; ++i) d += (double) (a[i] - b[i]) * (a[i] - b[i]);
    return std::sqrt (d / (double) std::max<size_t> (1, n - from));
}
static bool finiteAndBounded (const std::vector<float>& v, double limit, double& maxAbs)
{
    maxAbs = 0.0;
    for (float x : v) { if (! std::isfinite (x)) return false; maxAbs = std::max (maxAbs, (double) std::fabs (x)); }
    return maxAbs < limit;
}

// ------------------------------------------------------------------------------------------------ 4. quality

static void setBusy (TonalatorAudioProcessor& proc)
{
    set (proc, "fmDepth", 0.3f);
    set (proc, "syncFrom", 1.0f);
    set (proc, "foldMod", 0.4f);
    set (proc, "mixSine", 0.5f);
    set (proc, "ampMode", 1.0f);          // Drone: steady
}

static void testQuality()
{
    double level[3] = {};
    for (int q = 0; q < 3; ++q)
    {
        Runner r;
        setBusy (r.proc);
        set (r.proc, "quality", (float) q);
        r.noteOn (48);
        r.run (200);
        level[q] = rmsOf (r.out, 4000, r.out.size());
        double mx;
        CHECK (finiteAndBounded (r.out, 4.0, mx), "quality %d: finite and bounded (max %g)", q, mx);
        CHECK (level[q] > 0.01, "quality %d: sound (%g)", q, level[q]);
    }
    for (int q : { 0, 2 })
    {
        const double dB = 20.0 * std::log10 (level[q] / level[1]);
        CHECK (std::fabs (dB) < 1.5, "quality %d is %+.2f dB from 4x", q, dB);
        std::printf ("quality %s level vs 4x: %+.2f dB\n", q == 0 ? "2x" : "8x", dB);
    }
    // Changing the quality while a note sounds: no click, the sound comes back at the same level
    Runner ref;
    setBusy (ref.proc);
    ref.noteOn (45);
    ref.run (300);
    Runner r;
    setBusy (r.proc);
    r.noteOn (45);
    r.run (20);
    for (int q : { 1, 0, 2, 1, 2, 0, 1, 0, 2, 2, 0, 1 })
    {
        set (r.proc, "quality", (float) q);
        r.run (24);
    }
    double mx;
    CHECK (finiteAndBounded (r.out, 4.0, mx), "quality changes: finite and bounded (%g)", mx);
    const double stepRef = maxStepOf (ref.out, 2000, ref.out.size()), stepSw = maxStepOf (r.out, 2000, r.out.size());
    CHECK (stepSw < 1.5 * stepRef + 0.01, "quality changes: biggest step %.4f vs %.4f steady", stepSw, stepRef);
    std::printf ("quality changes while playing: biggest step %.4f (steady %.4f)\n", stepSw, stepRef);

    // The first load makes a clear sound with one note
    Runner first;
    first.noteOn (60);
    first.run (100);
    const double lv = rmsOf (first.out, 4000, first.out.size());
    std::printf ("first load, one note C4 at velocity 100: %.1f dB RMS\n", 20.0 * std::log10 (lv));
    CHECK (lv > 0.03, "first load makes a clear sound (rms %.4f)", lv);
}

// ------------------------------------------------------------------------------------------------ 5. MIDI and side chain

static void testMidiAndSidechain()
{
    // A note starts exactly where it is in the block
    {
        Runner r (48000.0, 512);
        r.noteOn (60, 300);
        r.run (2);
        const double before = rmsOf (r.out, 0, 300), after = rmsOf (r.out, 300, 700);
        CHECK (before < 1.0e-6 && after > 0.005, "a note at sample 300: silent before (%g), sounding after (%g)", before, after);
    }
    // Pitch bend, mod wheel and aftertouch arrive
    {
        auto play = [] (const juce::MidiMessage* extra, int fmFrom)
        {
            Runner r;
            set (r.proc, "fmFrom", (float) fmFrom);
            set (r.proc, "fmDepth", fmFrom != 1 ? 0.4f : 0.0f);
            if (extra != nullptr) r.midi.addEvent (*extra, 0);
            r.noteOn (57, 1);
            r.run (60);
            return std::make_pair (r.out, r.proc.getEngine().playedHz());
        };
        const auto bend = juce::MidiMessage::pitchWheel (1, 16383);
        const auto wheel = juce::MidiMessage::controllerEvent (1, 1, 127);
        const auto touch = juce::MidiMessage::channelPressureChange (1, 127);
        CHECK (diffOf (play (nullptr, 1).first, play (&bend, 1).first, 2000) > 0.01, "pitch bend changes the sound");
        CHECK (diffOf (play (nullptr, PatModWheel).first, play (&wheel, PatModWheel).first, 2000) > 0.01, "the mod wheel reaches the patch bay");
        CHECK (diffOf (play (nullptr, PatAftertouch).first, play (&touch, PatAftertouch).first, 2000) > 0.01, "aftertouch reaches the patch bay");
    }
    // The side chain: accepted layouts, read before the output overwrites it, ignored when nothing is patched from it
    {
        TonalatorAudioProcessor p;
        auto layout = p.getBusesLayout();
        auto ok = [&] (juce::AudioChannelSet in, juce::AudioChannelSet out)
        {
            layout.inputBuses.getReference (0) = in;
            layout.outputBuses.getReference (0) = out;
            return p.checkBusesLayoutSupported (layout);
        };
        const auto off = juce::AudioChannelSet::disabled(), mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
        CHECK (ok (off, stereo) && ok (mono, stereo) && ok (stereo, stereo) && ok (off, mono), "side chain off, mono or stereo; output mono or stereo");

        const auto tone = [] (long i) { return 0.8f * (float) std::sin (2.0 * 3.14159265358979 * 217.0 * (double) i / 48000.0); };
        auto play = [&] (int fmFrom, bool withSignal)
        {
            Runner r (48000.0, 256, true);
            set (r.proc, "fmFrom", (float) fmFrom);
            set (r.proc, "fmDepth", 0.5f);
            if (withSignal) r.sideSignal = tone;
            r.noteOn (57);
            r.run (80);
            return std::make_pair (r.out, r.proc.getEngine().takeSidechainPeak());
        };
        const auto patchedSilent = play (PatSidechain, false), patched = play (PatSidechain, true);
        const auto unpatchedSilent = play (PatOff, false), unpatched = play (PatOff, true);
        CHECK (diffOf (patchedSilent.first, patched.first, 2000) > 0.02, "the side chain patched to FM changes the sound");
        CHECK (diffOf (unpatchedSilent.first, unpatched.first, 0) < 1.0e-6, "with nothing patched the side chain is not heard");
        CHECK (patched.second > 0.5f, "the side chain level reaches its lamp (%g)", patched.second);
        std::printf ("midi and side chain: notes sample accurate; bend, wheel, aftertouch and side chain all arrive\n");
    }
}

// ------------------------------------------------------------------------------------------------ 6. panel

static void collect (juce::Component& c, std::vector<juce::Component*>& out)
{
    out.push_back (&c);
    for (auto* child : c.getChildren()) collect (*child, out);
}

static std::vector<juce::Component*> controlsOf (TonalatorPanel& panel)
{
    std::vector<juce::Component*> controls;
    for (auto* c : panel.getChildren())
        if (c != &panel.getBackdrop())
            controls.push_back (c);
    return controls;
}

// Texts: on the panel, none touching another, none on a control. Returns how many texts there are.
static int checkTexts (TonalatorPanel& panel, const char* what)
{
    using namespace TnStyle;
    const auto boxes = panel.textBoxes();
    int outside = 0, touching = 0, onControl = 0;
    auto show = [] (const juce::Rectangle<float>& r) { return r.toString(); };
    for (size_t i = 0; i < boxes.size(); ++i)
    {
        const auto& b = boxes[i];
        if (b.getX() < 4.0f || b.getRight() > (float) panelW - 4.0f || b.getY() < 0.0f || b.getBottom() > (float) panelH) ++outside;
        for (size_t j = i + 1; j < boxes.size(); ++j)
            if (b.reduced (0.3f).intersects (boxes[j].reduced (0.3f)))
                if (++touching < 8) std::printf ("  %s: texts touch: %s and %s\n", what, show (b).toRawUTF8(), show (boxes[j]).toRawUTF8());
        for (auto* c : controlsOf (panel))
        {
            const auto r = c->getBounds().toFloat();
            bool hit;
            if (dynamic_cast<TnKnob*> (c) != nullptr)
            {
                const auto m = r.getCentre();
                const float ring = r.getWidth() * 0.5f - 2.0f;
                const auto near = b.getConstrainedPoint (m);
                hit = near.getDistanceFrom (m) < ring - 0.5f;
            }
            else
                hit = b.reduced (0.3f).intersects (r.reduced (1.0f));
            if (hit && ++onControl < 8)
                std::printf ("  %s: text %s lies on control %s %s\n", what, show (b).toRawUTF8(), c->getName().toRawUTF8(), c->getBounds().toString().toRawUTF8());
        }
    }
    CHECK (outside == 0 && touching == 0 && onControl == 0, "%s: %d texts: %d off the panel, %d pairs touching, %d on a control",
           what, (int) boxes.size(), outside, touching, onControl);
    return (int) boxes.size();
}

static void testPanel()
{
    using namespace TnStyle;
    const float w = titleWidth();
    CHECK (w > 60.0f && w <= titleRight - titleLeft, "title width %.1f fits the title area (%.0f)", w, titleRight - titleLeft);
    std::printf ("title \"TONALATOR\": %.1f of %.0f panel units\n", w, titleRight - titleLeft);

    // Every zoom: window size, and the title in the drawn pixels
    for (int z = 0; z < TonalatorAudioProcessor::kNumZooms; ++z)
    {
        TonalatorAudioProcessor proc;
        proc.setZoom (z);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        const float s = TonalatorAudioProcessor::kZooms[z];
        CHECK (ed->getWidth() == juce::roundToInt (panelW * s) && ed->getHeight() == juce::roundToInt (panelH * s),
               "zoom %.0f%%: window %d x %d", s * 100.0f, ed->getWidth(), ed->getHeight());
        const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        CHECK (img.isValid() && img.getWidth() == ed->getWidth(), "zoom %.0f%%: the panel draws", s * 100.0f);
        int spill = 0, inside = 0;
        for (int y = (int) (10 * s); y < (int) (40 * s); ++y)
        {
            for (int x = (int) std::ceil (titleLeft * s); x < (int) (titleRight * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++inside;
            for (int x = (int) std::ceil ((ornamentLeftEnd + 1.5f) * s); x < (int) ((titleLeft - 0.5f) * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
            for (int x = (int) std::ceil ((titleRight + 0.5f) * s); x < (int) ((ornamentRightStart - 1.5f) * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
        }
        CHECK (inside > 60 && spill == 0, "zoom %.0f%%: title drawn inside its ornaments (%d lit pixels inside, %d outside)", s * 100.0f, inside, spill);
    }

    TonalatorAudioProcessor proc;
    std::unique_ptr<juce::AudioProcessorEditor> edBase (proc.createEditor());
    auto* ed = dynamic_cast<TonalatorAudioProcessorEditor*> (edBase.get());
    if (ed == nullptr) { CHECK (false, "the panel opens"); return; }
    auto& panel = ed->getPanel();
    CHECK (panel.getBackdrop().getCachedComponentImage() != nullptr, "the panel's fixed artwork is stored as a picture");
    const int texts = checkTexts (panel, "first load");

    // Controls: inside the panel, not overlapping, labels and menu entries fit
    std::vector<juce::Component*> all;
    collect (panel, all);
    int menus = 0, tooWide = 0, switches = 0, notFit = 0, outside = 0, overlapping = 0;
    const auto controls = controlsOf (panel);
    for (auto* c : controls)
    {
        if (c->getX() < 0 || c->getY() < 0 || c->getRight() > panelW || c->getBottom() > panelH) ++outside;
        if (auto* cb = dynamic_cast<juce::ComboBox*> (c))
        {
            ++menus;
            const float room = TnLookAndFeel::menuTextRoom (*cb);
            for (int i = 0; i < cb->getNumItems(); ++i)
            {
                const float t = widthOf (cb->getItemText (i), menuFont());
                if (t > room && ++tooWide < 4) std::printf ("  menu text too wide: %s (%.1f of %.1f)\n", cb->getItemText (i).toRawUTF8(), t, room);
            }
        }
        if (auto* sg = dynamic_cast<TnSegments*> (c))
        {
            ++switches;
            if (! sg->labelsFit() && ++notFit < 4) std::printf ("  switch labels do not fit: %s\n", sg->getLabels().joinIntoString (",").toRawUTF8());
        }
    }
    for (size_t i = 0; i < controls.size(); ++i)
        for (size_t j = i + 1; j < controls.size(); ++j)
            if (controls[i]->getBounds().intersects (controls[j]->getBounds()))
                if (++overlapping < 6) std::printf ("  controls overlap: %s (%s) and %s (%s)\n",
                    controls[i]->getName().toRawUTF8(), controls[i]->getBounds().toString().toRawUTF8(),
                    controls[j]->getName().toRawUTF8(), controls[j]->getBounds().toString().toRawUTF8());
    CHECK (outside == 0, "%d controls outside the panel", outside);
    CHECK (overlapping == 0, "%d pairs of controls overlap", overlapping);
    CHECK (tooWide == 0, "%d menu entries too wide (of %d menus)", tooWide, menus);
    CHECK (notFit == 0, "%d switches whose labels do not fit (of %d)", notFit, switches);
    std::printf ("panel: %d texts and %d controls, none touching or overlapping; %d menus and %d switches whose texts all fit\n",
                 texts, (int) controls.size(), menus, switches);

    // Every control of the list is on the panel
    int missing = 0;
    for (auto* p : allParams (proc))
    {
        const juce::String id = p->paramID;
        bool found = panel.findControl (id) != nullptr;
        for (int v = 1; v < kNumPatch && ! found; ++v) found = panel.findControl (id + ":" + juce::String (v)) != nullptr;
        if (! found && ++missing < 5) std::printf ("  not on the panel: %s\n", id.toRawUTF8());
    }
    CHECK (missing == 0, "%d controls not on the panel", missing);
    // The patch bay: every source on the FM and Fold rows; Source and side chain on the Sync row
    int lamps = 0;
    for (const char* id : { "fmFrom", "foldFrom", "syncFrom" })
        for (int v = 1; v < kNumPatch; ++v)
            if (panel.findControl (juce::String (id) + ":" + juce::String (v)) != nullptr) ++lamps;
    CHECK (lamps == 2 * (kNumPatch - 1) + 2, "patch bay: %d lamps", lamps);

    // At first load the side chain gain and the LFO (nothing patched from them) are dimmed, as in the approved draft
    auto dimmedNow = [&]
    {
        juce::StringArray d;
        for (auto* c : controlsOf (panel)) if (TnStyle::dimOf (*c) < 0.99f) d.add (c->getName());
        d.sort (false);
        return d.joinIntoString (" ");
    };
    CHECK (dimmedNow() == "LFO wave lfoRate scGain", "dimmed at first load: %s", dimmedNow().toRawUTF8());
    {
        auto& pm = panel.getPresetMenu();
        CHECK (pm.isEnabled() && pm.getNumItems() == presets::kNumPresets && pm.getText() == "Init",
               "Preset menu: %d entries, shows %s", pm.getNumItems(), pm.getText().toRawUTF8());
    }
    auto lit = [&] (const char* id) { return TnStyle::dimOf (*panel.findControl (id)) > 0.99f; };

    // Patch lamps: a click patches the source, a second click unplugs; sections follow
    auto click = [&] (const char* id)
    {
        if (auto* l = dynamic_cast<TnRouteLamp*> (panel.findControl (id))) l->click();
        else CHECK (false, "patch lamp %s exists", id);
        panel.tickNow();
    };
    auto value = [&] (const char* id) { return juce::roundToInt (realValue (param (proc, id))); };
    CHECK (panel.shownText ("fmFrom") == "Source" && panel.shownText ("jackFm") == "on" && panel.shownText ("syncFrom") == "Off"
           && panel.shownText ("jackSync") == "off" && panel.shownText ("foldFrom") == "from Envelope", "the jack lamps and names at first load");
    click ("fmFrom:2");
    CHECK (value ("fmFrom") == PatSidechain && lit ("scGain") && ! lit ("srcRatio"), "side chain to FM: its gain wakes, the Source osc sleeps");
    click ("fmFrom:2");
    CHECK (value ("fmFrom") == PatOff && ! lit ("fmDepth") && ! lit ("scGain") && panel.shownText ("jackFm") == "off", "unplugged: Lin FM dims");
    click ("syncFrom:1");
    CHECK (value ("syncFrom") == SyncSource && lit ("srcRatio") && ! lit ("srcWave") && panel.shownText ("jackSync") == "on",
           "Source to Sync wakes the Source osc (its wave shape does not matter to sync)");
    click ("syncFrom:1");
    click ("syncFrom:2");
    CHECK (value ("syncFrom") == SyncSidechain && lit ("scGain"), "side chain to Sync");
    click ("syncFrom:2");
    click ("foldFrom:4");
    CHECK (value ("foldFrom") == PatOff && ! lit ("foldMod") && panel.shownText ("foldFrom") == "no source", "Envelope unplugged: Mod dims");
    click ("foldFrom:3");
    CHECK (value ("foldFrom") == PatLfo && lit ("lfoRate") && lit ("foldMod"), "LFO to Wavefold wakes the LFO");
    click ("fmFrom:1");
    click ("foldFrom:4");
    set (proc, "ampMode", 1.0f);
    panel.tickNow();
    CHECK (! lit ("envAttack") && ! lit ("velocity") && ! lit ("voices"), "Drone dims the envelope, Velocity and Voices");
    set (proc, "foldMod", 0.5f);
    panel.tickNow();
    CHECK (lit ("envAttack") && ! lit ("velocity"), "in Drone, the envelope still works when it moves the Wavefold");
    set (proc, "foldMod", 0.0f);
    set (proc, "ampMode", 0.0f);
    panel.tickNow();
    CHECK (lit ("envAttack") && lit ("voices"), "Env lights them again");

    // Values on the panel follow the controls; the Wavefold marker follows the modulation
    auto runFor = [&] (int blocks, juce::MidiBuffer m = {})
    {
        juce::AudioBuffer<float> b (2, 512);
        for (int i = 0; i < blocks; ++i) { b.clear(); proc.processBlock (b, m); m.clear(); }
    };
    set (proc, "coarse", 7.0f);
    set (proc, "pitchSnap", 0.0f);
    proc.prepareToPlay (48000.0, 512);
    runFor (20);
    panel.tickNow();
    CHECK (panel.shownText ("coarse") == "+7 st", "Coarse shows +7 st (%s)", panel.shownText ("coarse").toRawUTF8());
    {
        set (proc, "fold", 0.2f);
        set (proc, "foldMod", 0.5f);
        set (proc, "foldFrom", (float) PatVelocity);
        juce::MidiBuffer m;
        m.addEvent (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 127), 0);
        runFor (40, m);
        panel.tickNow();
        const float x = panel.shownText ("foldMarker").getFloatValue();
        CHECK (std::fabs (x - TonalatorPanel::foldMarkerX (0.7f)) < 1.0f, "Wavefold marker at %.1f, expected %.1f", x, TonalatorPanel::foldMarkerX (0.7f));
        set (proc, "foldMod", 0.0f);
        runFor (40);
        panel.tickNow();
        const float rest = panel.shownText ("foldMarker").getFloatValue();
        CHECK (std::fabs (rest - TonalatorPanel::foldMarkerX (0.2f)) < 1.0f, "without modulation the marker sits under the fader (%.1f)", rest);
        set (proc, "foldFrom", (float) PatEnvelope);
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        runFor (2, off);
    }
    // Every patch name fits where the panel writes it
    for (int v = 0; v < kNumPatch; ++v)
    {
        set (proc, "fmFrom", (float) v);
        set (proc, "foldFrom", (float) v);
        set (proc, "syncFrom", (float) (v % 3));
        panel.tickNow();
        checkTexts (panel, "patch names");
    }
    set (proc, "fmFrom", (float) PatSource);
    set (proc, "foldFrom", (float) PatEnvelope);
    set (proc, "syncFrom", 0.0f);

    // The longest values still fit: every knob at each end
    for (const float end : { 0.0f, 1.0f })
    {
        for (auto* p : allParams (proc))
            if (dynamic_cast<juce::AudioParameterFloat*> (p) != nullptr) p->setValueNotifyingHost (end);
        set (proc, "srcRatio", end > 0.5f ? 15.0f : 3.0f);
        panel.tickNow();
        checkTexts (panel, end > 0.5f ? "every knob at maximum" : "every knob at minimum");
    }
    for (const float v : { -47.3f, 23.7f })
    {
        set (proc, "coarse", v);
        juce::AudioBuffer<float> b (2, 512);
        juce::MidiBuffer m;
        for (int i = 0; i < 40; ++i) { b.clear(); proc.processBlock (b, m); }
        panel.tickNow();
        checkTexts (panel, "Coarse with decimals");
    }

    // Choosing a preset from the menu applies it; the menu follows a preset chosen in Logic; and with every preset the
    // texts still fit
    {
        auto& pm = panel.getPresetMenu();
        pm.setSelectedId (11, juce::sendNotificationSync);         // Glass Bell
        CHECK (proc.getCurrentProgram() == 10 && value ("srcRatio") == 8, "choosing Glass Bell in the Preset menu applies it (%d)", proc.getCurrentProgram());
        proc.setCurrentProgram (12);
        panel.tickNow();
        CHECK (pm.getText() == presets::name (12), "the Preset menu follows a preset chosen in Logic (%s)", pm.getText().toRawUTF8());
        CHECK (! lit ("envAttack") && ! lit ("voices"), "Folding Drone dims the envelope and Voices");
        for (int i = 0; i < presets::kNumPresets; ++i)
        {
            proc.setCurrentProgram (i);
            panel.tickNow();
            checkTexts (panel, presets::name (i));
        }
        proc.setCurrentProgram (0);
        panel.tickNow();
    }

    // Quality menu
    juce::ComboBox* quality = nullptr;
    for (auto* c : controls) if (auto* cb = dynamic_cast<juce::ComboBox*> (c)) if (cb->getName() == "Quality") quality = cb;
    set (proc, "quality", 1.0f);
    CHECK (quality != nullptr && quality->getNumItems() == 3 && quality->getItemText (2) == "8x heavy", "Quality menu: 2x, 4x, 8x heavy");

    // Zoom menu
    auto& zoom = panel.getZoomMenu();
    CHECK (zoom.getNumItems() == 5 && zoom.getItemText (1) == "ZOOM 100%", "Zoom menu: %d entries", zoom.getNumItems());
    zoom.setSelectedId (4, juce::sendNotificationSync);
    CHECK (proc.getZoom() == 3 && ed->getWidth() == juce::roundToInt (panelW * 1.5f), "choosing Zoom 150%% resizes the window (%d)", ed->getWidth());

    // The panel records the scopes only while it is open: with no note, one voice runs for the scopes; closed, none
    {
        Runner r;
        std::unique_ptr<juce::AudioProcessorEditor> open (r.proc.createEditor());
        r.run (10);
        CHECK (r.proc.getEngine().runningVoices() == 1, "panel open, no note: one voice runs for the scopes (%d)", r.proc.getEngine().runningVoices());
        CHECK (rmsOf (r.out, 0, r.out.size()) < 1.0e-6, "... silently");
        open.reset();
        r.run (10);
        CHECK (r.proc.getEngine().runningVoices() == 0, "panel closed, no note: nothing runs (%d)", r.proc.getEngine().runningVoices());
    }
}

// ------------------------------------------------------------------------------------------------ 7. drawing cost

// What is timed as "the live update" is exactly what the timer asks to have redrawn while notes are playing: every
// scope, plus any lamp or value that changed since the tick before.
static void testDrawingCost()
{
    for (const int z : { 1, 4 })
    {
        Runner r (48000.0, 512);
        auto& proc = r.proc;
        proc.setZoom (z);
        std::unique_ptr<juce::AudioProcessorEditor> edBase (proc.createEditor());
        auto* ed = dynamic_cast<TonalatorAudioProcessorEditor*> (edBase.get());
        if (ed == nullptr) { CHECK (false, "the panel opens"); return; }
        const float s = TonalatorAudioProcessor::kZooms[z];
        auto& panel = ed->getPanel();
        for (int note : { 48, 55, 60, 64 })
            r.noteOn (note);
        r.run (40);
        panel.tickNow();
        r.run (3);                      // about a thirtieth of a second later
        panel.tickNow();
        const auto areas = panel.lastTickAreas();
        const int all = panel.liveAreas().size();
        CHECK (areas.size() >= 8 && areas.size() <= 14 && areas.size() < all,
               "zoom %.0f%%: a tick while playing redraws the scopes and little else (%d of %d live parts)", s * 100.0f, areas.size(), all);

        juce::Image img (juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
        juce::RectangleList<int> live;
        for (const auto& a : areas)
            live.add (a.toFloat().transformedBy (juce::AffineTransform::scale (s)).getSmallestIntegerContainer());
        auto timeIt = [&] (bool liveOnly, int n)
        {
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i)
            {
                juce::Graphics g (img);
                if (liveOnly) g.reduceClipRegion (live);
                ed->paintEntireComponent (g, true);
            }
            return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / n;
        };
        auto& backdrop = panel.getBackdrop();
        backdrop.setBufferedToImage (false);
        timeIt (false, 3);
        const double whole = timeIt (false, 20);
        backdrop.setBufferedToImage (true);
        timeIt (true, 3);
        const double tick = timeIt (true, 60);
        std::printf ("drawing at zoom %.0f%%: live update %.2f ms (%d parts), whole panel every time %.2f ms\n",
                     s * 100.0f, tick, areas.size(), whole);
        CHECK (tick < 0.6 * whole, "zoom %.0f%%: the live update (%.2f ms) is much lighter than drawing the whole panel (%.2f ms)", s * 100.0f, tick, whole);
        CHECK (tick < 6.0, "zoom %.0f%%: the live update takes %.2f ms (limit 6 ms; 30 updates a second)", s * 100.0f, tick);
    }
}

// ------------------------------------------------------------------------------------------------ 8. automation

static void testAutomation()
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        Runner r (rate, 512, true);
        std::mt19937 g (77u + (unsigned) rate);
        std::mt19937 noise (5u);
        r.sideSignal = [&noise] (long) { return std::uniform_real_distribution<float> (-1.0f, 1.0f) (noise); };
        auto ps = allParams (r.proc);
        for (int b = 0; b < 400; ++b)
        {
            for (auto* p : ps)
                if (std::uniform_int_distribution<int> (0, 5) (g) == 0)
                    p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
            if (b % 7 == 0) r.noteOn (36 + std::uniform_int_distribution<int> (0, 48) (g), 100);
            if (b % 11 == 0) r.noteOff (36 + std::uniform_int_distribution<int> (0, 48) (g), 200);
            if (b % 37 == 0) r.proc.setCurrentProgram ((b / 37) % presets::kNumPresets);
            r.run (1);
        }
        double mx;
        CHECK (finiteAndBounded (r.out, 20.0, mx), "automation at %.0f Hz: finite, max %g", rate, mx);
        std::printf ("heavy automation through the plugin, every control, %.0f Hz: max output %.2f\n", rate, mx);
    }
    // A block larger than the one announced, and an empty block
    {
        Runner r (48000.0, 64);
        juce::AudioBuffer<float> big (2, 4000);
        juce::MidiBuffer m;
        m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 10);
        big.clear();
        r.proc.processBlock (big, m);
        juce::AudioBuffer<float> none (2, 0);
        r.proc.processBlock (none, m);
        CHECK (big.getMagnitude (0, 0, 4000) > 0.01f && std::isfinite (big.getSample (0, 3999)), "an over-long block plays");
    }
}

// ------------------------------------------------------------------------------------------------ 9. CPU

static void testCpu()
{
    for (int q = 0; q < 3; ++q)
    {
        Runner r (48000.0, 512);
        set (r.proc, "quality", (float) q);
        for (int k = 0; k < 4; ++k) r.noteOn (48 + 4 * k);
        r.run (4);
        const auto t0 = std::chrono::steady_clock::now();
        const int blocks = (int) (6.0 * 48000.0 / 512.0);
        for (int b = 0; b < blocks; ++b) { r.buffer.clear(); r.proc.processBlock (r.buffer, r.midi); }
        const double c = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / 6.0 * 100.0;
        std::printf ("plugin cpu (%% of one core, 48 kHz, 512 block), first-load sound, 4 notes, %dx: %.2f\n", Engine::factorFor (q), c);
        if (q == 1) CHECK (c < 10.0, "4 notes at 4x cost %.2f%% (limit 10%%)", c);
    }
}

// ------------------------------------------------------------------------------------------------ pictures

static void writeSnapshots (const juce::File& dir)
{
    dir.createDirectory();
    auto shoot = [&] (Runner& r, const juce::String& name, int zoom, std::vector<int> notes, int blocks = 60)
    {
        r.proc.setZoom (zoom);
        std::unique_ptr<juce::AudioProcessorEditor> editor (r.proc.createEditor());
        for (int n : notes) r.noteOn (n);
        for (int b = 0; b < blocks; b += 6)
        {
            r.run (6);
            if (auto* e = dynamic_cast<TonalatorAudioProcessorEditor*> (editor.get())) e->getPanel().tickNow();
        }
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        juce::PNGImageFormat png;
        juce::FileOutputStream out (dir.getChildFile (name));
        out.setPosition (0);
        out.truncate();
        png.writeImageToStream (image, out);
    };
    { Runner r; shoot (r, "panel-first-load-100.png", 1, {}); }
    { Runner r; shoot (r, "panel-first-load-200.png", 4, { 48, 55, 64 }); }
    { Runner r;
      set (r.proc, "fmDepth", 0.35f); set (r.proc, "syncFrom", 1.0f); set (r.proc, "coarse", 7.3f);
      set (r.proc, "mixSquare", 0.5f); set (r.proc, "mixTri", 0.4f);
      set (r.proc, "pitchSnap", 1.0f); set (r.proc, "pitchScale", 13.0f);
      shoot (r, "panel-fm-sync-125.png", 2, { 45 }); }
    { Runner r (48000.0, 256, true);
      r.sideSignal = [] (long i) { return 0.7f * (float) std::sin (2.0 * 3.14159265358979 * 110.0 * (double) i / 48000.0); };
      set (r.proc, "fmFrom", 2.0f); set (r.proc, "fmDepth", 0.3f); set (r.proc, "foldFrom", (float) PatTri);
      set (r.proc, "fold", 0.8f); set (r.proc, "foldMod", 0.2f);
      shoot (r, "panel-sidechain-fold-75.png", 0, { 40 }); }
    { Runner r; set (r.proc, "ampMode", 1.0f); set (r.proc, "quality", 2.0f); set (r.proc, "coarse", -48.0f);
      shoot (r, "panel-drone-slow-8x-150.png", 3, {}, 800); }
    // some factory presets
    { Runner r; r.proc.setCurrentProgram (1); shoot (r, "panel-preset-east-coast-100.png", 1, { 48, 55, 60 }); }
    { Runner r; r.proc.setCurrentProgram (3); shoot (r, "panel-preset-audio-rate-wavefolder-100.png", 1, { 48 }, 200); }
    { Runner r; r.proc.setCurrentProgram (4); shoot (r, "panel-preset-sync-sweep-lead-125.png", 2, { 60 }, 30); }
    { Runner r; r.proc.setCurrentProgram (12); shoot (r, "panel-preset-folding-drone-150.png", 3, {}, 400); }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    juce::File goldenDir (TONALATOR_GOLDEN_DIR);
    for (int i = 1; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (a == "--snapshot" && i + 1 < argc) { writeSnapshots (juce::File (argv[i + 1])); return 0; }
        if (a == "--write-golden") { writeGolden (goldenDir); return 0; }
    }

    {
        TonalatorAudioProcessor proc;
        testControlList (proc, goldenDir);
    }
    testSavedProjects (goldenDir);
    testInit();
    testPresets();
    testQuality();
    testMidiAndSidechain();
    testPanel();
    testDrawingCost();
    testAutomation();
    testCpu();

    std::printf ("plugin checks: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

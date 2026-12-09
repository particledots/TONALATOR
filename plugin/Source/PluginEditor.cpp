#include "PluginEditor.h"

using namespace TnStyle;
using Kind = TnSegments::Kind;

namespace
{
    // Section geometry (panel units), shared by the controls and the artwork. Same numbers as the approved draft.
    constexpr float kAY = 90.5f, kAH = 88.0f;                     // row A: side chain, Source osc, LFO
    constexpr float kBY = 186.5f, kBH = 90.0f;                    // row B: the patch bay
    constexpr float kCY = 284.5f, kCH = 84.0f;                    // row C: the oscillator
    constexpr float kBus1 = 376.0f;                               // the core's line to the four shapes
    constexpr float kDY = 383.5f, kDH = 150.0f;                   // row D: the four shapes and the wavefolder
    constexpr float kEY = 543.5f, kEH = 62.0f, kBus2 = 597.0f;    // row E: the mixer
    constexpr float kFY = 615.5f, kFH = 100.0f;                   // row F: voices, envelope, amp
    constexpr float kCoreX = 212.0f, kAmpX = 632.0f;
    constexpr float kFoldInY = 462.0f;                            // the sine's line into the wavefolder

    constexpr float kXSc = 100.0f, kXSrc = 162.0f, kXLfo = 450.0f;    // the three outside sources' lines
    struct Column { float x; int patch; const char* name; };
    constexpr Column kColumns[] = {
        { kXSc, tonalator::PatSidechain, "SIDE CH" }, { kXSrc, tonalator::PatSource, "SOURCE" },
        { 232.0f, tonalator::PatSquare, "SQUARE" }, { 272.0f, tonalator::PatSaw, "SAW" }, { 312.0f, tonalator::PatTri, "TRI" },
        { 352.0f, tonalator::PatSine, "SINE" }, { 392.0f, tonalator::PatFold, "FOLD" }, { kXLfo, tonalator::PatLfo, "LFO" },
        { 492.0f, tonalator::PatEnvelope, "ENV" }, { 536.0f, tonalator::PatVelocity, "VEL" },
        { 582.0f, tonalator::PatModWheel, "WHEEL" }, { 628.0f, tonalator::PatAftertouch, "TOUCH" } };
    constexpr float kRowY[3] = { kBY + 43, kBY + 60, kBY + 77 };   // TO FM, TO SYNC, TO FOLD

    struct Shape { float x; const char* title; };                  // the four plain output sections, 86 wide
    constexpr Shape kShapes[4] = { { 14.5f, "SQUARE" }, { 106.5f, "SAW" }, { 198.5f, "TRI" }, { 290.5f, "SINE" } };
    constexpr float kShapeW = 86.0f, kShapeIn = 72.0f;             // the line from the core enters this far in
    constexpr float kFoldX = 396.5f, kFoldW = 269.0f;
    constexpr float kMixX[5] = { 57.5f, 149.5f, 241.5f, 333.5f, 600.0f };

    // The Wavefold fader (the track's top left corner and width), as in the draft.
    constexpr float kFaderX = 410.0f, kFaderY = 411.0f, kFaderW = 180.0f;

    // The scopes, in this order: the five outputs (0..4), the mix, the Source oscillator, the LFO.
    enum ScopeView { vSquare, vSaw, vTri, vSine, vFold, vMix, vSource, vLfo, vCount };
    const juce::Rectangle<float> kScopes[vCount] = {
        { 22.5f, 403.5f, 70, 118 }, { 114.5f, 403.5f, 70, 118 }, { 206.5f, 403.5f, 70, 118 }, { 298.5f, 403.5f, 70, 118 },
        { 406, 479, 250, 47 }, { 420, 552, 104, 38 }, { 328, 108, 82, 46 }, { 598, 108, 56, 46 } };

    constexpr float kEnvX = 216.0f, kEnvStep = 46.0f, kEnvCy = 652.0f;
    constexpr float kOutLampX = 496.0f, kOutLampStep = 13.0f, kOutLampY = 689.0f;
    constexpr float kOutThresholds[5] = { -36.0f, -24.0f, -12.0f, -6.0f, 0.0f };     // dB

    // Below this many Hz the panel's scopes show the slow recording (the last 2 seconds), or they would look still.
    constexpr float kSlowBelowHz = 15.0f;

    // The frame of a section with its title set into the top line.
    void frame (juce::Graphics& g, float x, float y, float w, float h, const juce::String& title, float offset = 18.0f)
    {
        g.setColour (gold());
        g.drawRoundedRectangle (x, y, w, h, 10.0f, 0.9f);
        const float tw = widthOf (title, capsFont());
        const float tx = x + offset;
        g.setColour (panel());
        g.fillRect (tx - 6.0f, y - 5.0f, tw + 12.0f, 10.0f);
        textIn (g, title, capsFont(), tx, y + 4.0f, goldText(), juce::Justification::centredLeft);
    }

    void dot (juce::Graphics& g, float x, float y)
    {
        g.setColour (gold());
        g.fillEllipse (x - 1.8f, y - 1.8f, 3.6f, 3.6f);
    }

    void node (juce::Graphics& g, float x, float y)
    {
        g.setColour (panel());
        g.fillEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f);
        g.setColour (gold());
        g.drawEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f, 0.9f);
    }

    void stroke (juce::Graphics& g, float x1, float y1, float x2, float y2)
    {
        g.setColour (gold());
        if (x1 == x2) g.fillRect (x1 - 0.45f, juce::jmin (y1, y2), 0.9f, std::fabs (y2 - y1));
        else          g.fillRect (juce::jmin (x1, x2), y1 - 0.45f, std::fabs (x2 - x1), 0.9f);
    }

    void arrowRight (juce::Graphics& g, float tipX, float y)
    {
        juce::Path p;
        p.startNewSubPath (tipX - 5.0f, y - 3.0f);
        p.lineTo (tipX, y);
        p.lineTo (tipX - 5.0f, y + 3.0f);
        g.setColour (gold());
        g.strokePath (p, juce::PathStrokeType (0.9f));
    }

    void arrowDown (juce::Graphics& g, float x, float tipY)
    {
        juce::Path p;
        p.startNewSubPath (x - 3.0f, tipY - 5.0f);
        p.lineTo (x, tipY);
        p.lineTo (x + 3.0f, tipY - 5.0f);
        g.setColour (gold());
        g.strokePath (p, juce::PathStrokeType (0.9f));
    }

    void label (juce::Graphics& g, const char* s, float x, float y, juce::Justification j = juce::Justification::centred,
                juce::Colour c = text())
    {
        textIn (g, juce::String::fromUTF8 (s), labelFont(), x, y, c, j);
    }

    void rowTitle (juce::Graphics& g, const char* s, float x, float y, juce::Justification j = juce::Justification::centredLeft)
    {
        textIn (g, s, rowFont(), x, y, goldText(), j);
    }

    void smallText (juce::Graphics& g, const juce::String& s, float x, float y, float size, float spacing,
                    juce::Justification j = juce::Justification::centred, juce::Colour c = muted())
    {
        textIn (g, s, font (size, false, spacing), x, y, c, j);
    }

    void scopeBox (juce::Graphics& g, juce::Rectangle<float> r)
    {
        g.setColour (juce::Colour (0xFF0F0F11));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (gold().withAlpha (0.45f));
        g.drawRoundedRectangle (r.reduced (0.4f), 4.0f, 0.8f);
        g.setColour (text().withAlpha (0.10f));
        g.fillRect (r.getX() + 4.0f, r.getCentreY() - 0.3f, r.getWidth() - 8.0f, 0.6f);
    }

    // The Coarse value on the panel (one decimal at most, so it fits between the two knobs).
    juce::String coarseText (float v)
    {
        const float r = std::round (v * 10.0f) / 10.0f;
        const bool whole = std::fabs (r - std::round (r)) < 0.005f;
        return (r > 0.049f ? "+" : "") + (whole ? juce::String (juce::roundToInt (r)) : juce::String (r, 1)) + " st";
    }

    // One cycle of an LFO shape, for the LFO's picture (phase 0..1, value -1..+1).
    float lfoShape (int wave, float p)
    {
        switch (wave)
        {
            case tonalator::LfoSine:     return std::sin (juce::MathConstants<float>::twoPi * p);
            case tonalator::LfoTri:      return p < 0.25f ? 4.0f * p : (p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f);
            case tonalator::LfoRampUp:   return 2.0f * p - 1.0f;
            case tonalator::LfoRampDown: return 1.0f - 2.0f * p;
            case tonalator::LfoSquare:   return p < 0.5f ? 1.0f : -1.0f;
            default:
            {
                const float steps[6] = { 0.35f, -0.7f, 0.9f, -0.15f, -0.9f, 0.55f };     // a picture of "random steps"
                return steps[juce::jlimit (0, 5, (int) (p * 6.0f))];
            }
        }
    }
}

// ================================================================================================ panel

TonalatorPanel::TonalatorPanel (TonalatorAudioProcessor& p) : proc (p)
{
    setLookAndFeel (&lnf);
    using namespace TnParams;

    // The fixed artwork, drawn once into a stored picture
    backdrop.setBounds (0, 0, panelW, panelH);
    backdrop.setInterceptsMouseClicks (false, false);
    backdrop.setBufferedToImage (true);
    addAndMakeVisible (backdrop);

    // Header: Zoom
    for (int i = 0; i < TonalatorAudioProcessor::kNumZooms; ++i)
        zoomMenu.addItem ("ZOOM " + juce::String (juce::roundToInt (TonalatorAudioProcessor::kZooms[i] * 100.0f)) + "%", i + 1);
    zoomMenu.setSelectedId (proc.getZoom() + 1, juce::dontSendNotification);
    zoomMenu.setBounds (564, 14, 96, 22);
    zoomMenu.setName ("Zoom");
    zoomMenu.onChange = [this]
    {
        const int z = zoomMenu.getSelectedId() - 1;
        if (z >= 0 && onZoomChosen) onZoomChosen (z);
    };
    addAndMakeVisible (zoomMenu);

    // Preset row: the Preset menu (Init + the factory presets) and the Quality menu
    presetMenu.setName ("Preset");
    for (int i = 0; i < proc.getNumPrograms(); ++i)
        presetMenu.addItem (proc.getProgramName (i), i + 1);
    presetMenu.setBounds (30, 58, 420, 22);
    addAndMakeVisible (presetMenu);
    presetMenu.onChange = [this]
    {
        const int id = presetMenu.getSelectedId();
        if (id > 0) { proc.setCurrentProgram (id - 1); shownPresetId = id - 1; }
    };
    updatePresetMenu();
    qualityMenu = &menu (quality, "Quality", { 552, 58, 100, 22 });
    qualityMenu->changeItemText (3, "8x heavy");                      // the list's third entry (8x) is the CPU-hungry one

    // Row A: side chain, Source oscillator, LFO
    knob (scGain, 50, 128, 15);
    knob (srcRatio, 187, 128, 15);
    knob (srcFine, 232, 128, 15);
    segs (srcWave, { "SINE", "TRI", "SAW", "SQUARE" }, { 258, 101, 66, 60 }, Kind::List);
    segs (srcKeys, { "KEYS" }, { 258, 161, TnSegments::optionWidth ("KEYS"), 13 }, Kind::Option);
    knob (lfoRate, 478, 128, 15);
    menu (lfoWave, "LFO wave", { 508, 106, 82, 20 });

    // Row B: the patch bay. A lamp where each destination's row crosses a source's line
    const char* rows[3] = { fmFrom, syncFrom, foldFrom };
    for (int r = 0; r < 3; ++r)
        for (const auto& c : kColumns)
        {
            // Sync takes only the Source oscillator or the side chain (the same numbers as in the patch list).
            if (r == 1 && c.patch != tonalator::PatSource && c.patch != tonalator::PatSidechain)
                continue;
            lamp (rows[r], c.patch, c.x, kRowY[r]);
        }

    // Row C: the oscillator
    knob (coarse, 58, 322, 22);
    knob (fine, 132, 322, 15);
    knob (fmDepth, 194, 322, 17);
    segs (pitchSnap, { "OFF", "SEMI", "STEPS" }, { 420, 295, 232, 20 }, Kind::Pill);
    menu (pitchScale, "Scale", { 420, 333, 176, 20 });
    menu (pitchKey, "Key", { 600, 333, 52, 20 });

    // Row D: the wavefolder
    {
        auto f = std::make_unique<TnFader> (proc.getValueTreeState(), fold);
        f->setBounds (juce::Rectangle<float> (kFaderX, kFaderY - 3.0f, kFaderW, TnFader::kTrackH + 6.0f).toNearestInt());
        f->setName (fold);
        addAndMakeVisible (*f);
        byId.push_back ({ fold, f.get() });
        owned.push_back (std::move (f));
    }
    knob (foldMod, 628, 421, 15);

    // Row E: the mixer
    for (int o = 0; o < 5; ++o)
        knob (mix[o], kMixX[o], 571, 15);

    // Row F: voices, envelope, amp
    menu (voices, "Voices", { 26, 645, 82, 20 });
    knob (glide, 142, 655, 15);
    const char* env[4] = { envAttack, envDecay, envSustain, envRelease };
    for (int k = 0; k < 4; ++k)
        knob (env[k], kEnvX + kEnvStep * (float) k, kEnvCy, 15);
    knob (velocity, 410, kEnvCy, 15);
    segs (ampMode, { "ENV", "DRONE" }, { 448, 642, 122, 20 }, Kind::Pill);
    knob (volume, kAmpX, 687, 16);

    // ---------------------------------------------------------------- the live parts
    // Scopes (redrawn every tick; the picture's data comes from updateScope)
    for (int v = 0; v < vCount; ++v)
    {
        traces[(size_t) v].assign (2 * (size_t) (juce::roundToInt (kScopes[v].getWidth()) - 8) + 1, 0.0f);     // two points per unit
        const juce::String owner = v == vSource ? srcRatio : (v == vLfo ? lfoWave : "");
        lives.push_back ({ "scope" + juce::String (v), kScopes[v].expanded (1.0f), [] { return juce::String(); },
                           [this, v, owner] (juce::Graphics& g, const juce::String&)
                           {
                               const auto& t = traces[(size_t) v];
                               const auto sc = kScopes[v];
                               const float amp = v <= vSine ? 0.27f : (v == vMix ? 0.38f : 0.41f);
                               const float a = owner.isNotEmpty() && isDimmed (owner) ? dimAlpha : 1.0f;
                               juce::Path path;
                               for (size_t i = 0; i < t.size(); ++i)
                               {
                                   const juce::Point<float> pt (sc.getX() + 4.0f + 0.5f * (float) i,
                                                                sc.getCentreY() - juce::jlimit (-1.15f, 1.15f, t[i]) * sc.getHeight() * amp);
                                   if (i == 0) path.startNewSubPath (pt); else path.lineTo (pt);
                               }
                               g.setColour (text().withAlpha (0.85f * a));
                               g.strokePath (path, juce::PathStrokeType (1.2f));
                               if (v == vLfo)       // a dot where the LFO is now
                               {
                                   const float ph = proc.getEngine().lfoPhase();
                                   const float x = sc.getX() + 4.0f + ph * 0.5f * (float) (t.size() - 1);
                                   const float y = sc.getCentreY() - lfoShape (juce::roundToInt (proc.getValueTreeState().getRawParameterValue (TnParams::lfoWave)->load()), ph)
                                                                         * sc.getHeight() * amp;
                                   g.setColour (TnStyle::lamp().withMultipliedAlpha (a));
                                   g.fillEllipse (x - 2.4f, y - 2.4f, 4.8f, 4.8f);
                               }
                           }, {} });
    }

    // The names of the controls that can be dimmed (they dim with their control)
    caption (scGain, "GAIN", 50, 157);
    caption (srcRatio, "RATIO", 187, 157);
    caption (srcFine, "FINE", 232, 157);
    caption (lfoRate, "RATE", 478, 157);
    caption (fmDepth, "LIN FM", 194, 351);
    caption (foldMod, "MOD", 628, 451);
    caption (voices, "NOTES", 67, 685);
    caption (envAttack, "ATK", kEnvX, 681);
    caption (envDecay, "DEC", kEnvX + kEnvStep, 681);
    caption (envSustain, "SUS", kEnvX + 2 * kEnvStep, 681);
    caption (envRelease, "REL", kEnvX + 3 * kEnvStep, 681);
    caption (velocity, "VELOCITY", 410, 681);

    // Value texts under the knobs
    auto P = [this] { return proc.readParams(); };
    value (scGain, 50, 170, 24, [P] { return gainText (P().scGain); });
    value (srcRatio, 187, 170, 20, [P] { return ratioText (P().srcRatio); });
    value (srcFine, 232, 170, 22, [P] { return centText (P().srcFine); });
    value (lfoRate, 478, 170, 24, [P] { return rateText (P().lfoRate); });
    // the Coarse offset really played (after Pitch Snap / Scale)
    value (coarse, 99, 339, 21, [this] { return coarseText (proc.getEngine().playedCoarse()); });
    value (fine, 132, 364, 22, [P] { return centText (P().fine); });
    value (fmDepth, 194, 364, 22, [P] { return percentText (P().fmDepth); });
    value (fold, 500, 463, 22, [P] { return percentText (P().fold); });
    value (foldMod, 628, 463, 22, [P] { return bipolarText (P().foldMod); });
    value (glide, 142, 698, 24, [P] { return glideText (P().glide); });
    value (envAttack, kEnvX, 694, 22, [P] { return timeText (P().envAttack); });
    value (envDecay, kEnvX + kEnvStep, 694, 22, [P] { return timeText (P().envDecay); });
    value (envSustain, kEnvX + 2 * kEnvStep, 694, 22, [P] { return percentText (P().envSustain); });
    value (envRelease, kEnvX + 3 * kEnvStep, 694, 22, [P] { return timeText (P().envRelease); });
    value (velocity, 410, 694, 22, [P] { return percentText (P().velocity); });

    // The two jacks of the oscillator: a lamp when something is plugged in, and its name
    {
        const struct { const char* id; const char* key; float y; bool sync; } jacks[2] = {
            { fmFrom, "jackFm", 310.0f, false }, { syncFrom, "jackSync", 332.0f, true } };
        for (const auto& j : jacks)
        {
            const bool sync = j.sync;
            const float y = j.y;
            lives.push_back ({ j.key, { 230.0f, y - 8.0f, 16.0f, 16.0f },
                               [P, sync] { return juce::String ((sync ? P().syncFrom : P().fmFrom) != 0 ? "on" : "off"); },
                               [y] (juce::Graphics& g, const juce::String& s)
                               { drawLamp (g, 238.0f, y, s == "on", s == "on" ? 3.2f : 3.0f); }, {} });
            lives.push_back ({ j.id, { 319.0f, y - 6.0f, 58.0f, 13.0f },
                               [P, sync]
                               {
                                   return patchChoices()[sync ? P().syncFrom : P().fmFrom];   // (Sync: Off, Source, Side chain)
                               },
                               [y] (juce::Graphics& g, const juce::String& s)
                               { smallText (g, s, 320.0f, y + 3.5f, 10.0f, 0.4f, juce::Justification::centredLeft,
                                            s == "Off" ? muted() : text()); }, {} });
        }
    }

    // What the Wavefold input is patched from
    lives.push_back ({ foldFrom, { 590.0f, 466.0f, 68.0f, 11.0f },
                       [P] { return P().foldFrom == 0 ? juce::String ("no source") : "from " + patchChoices()[P().foldFrom]; },
                       [] (juce::Graphics& g, const juce::String& s)
                       { smallText (g, s, 656.0f, 474.0f, 9.0f, 0.4f, juce::Justification::centredRight); }, {} });

    // The Wavefold marker: a small pointer under the fader showing the amount really applied (slider plus modulation)
    lives.push_back ({ "foldMarker", { kFaderX + 5.0f, kFaderY + 22.5f, kFaderW - 10.0f, 6.0f },
                       [this]
                       {
                           return juce::String (std::round (foldMarkerX (proc.getEngine().playedFold()) * 2.0f) * 0.5f, 1);
                       },
                       [] (juce::Graphics& g, const juce::String& s)
                       {
                           const float x = s.getFloatValue();
                           juce::Path t;
                           t.addTriangle (x - 3.5f, kFaderY + 28.0f, x, kFaderY + 23.5f, x + 3.5f, kFaderY + 28.0f);
                           g.setColour (text().withAlpha (0.9f));
                           g.fillPath (t);
                       }, {} });

    // The mixer's levels: a value right of each knob and a lamp left of it
    for (int o = 0; o < 5; ++o)
    {
        const float cx = kMixX[o];
        const char* id = mix[o];
        lives.push_back ({ id, { cx + 18.0f, 564.0f, 29.0f, 14.0f },
                           [P, o] { return percentText (P().mix[o]); },
                           [cx] (juce::Graphics& g, const juce::String& s)
                           { smallText (g, s, cx + 20.0f, 575.0f, 9.5f, 0.3f, juce::Justification::centredLeft); }, {} });
        lives.push_back ({ id, { cx - 34.0f, 563.0f, 16.0f, 16.0f },
                           [P, o] { return juce::String (P().mix[o] > 0.0f ? "on" : "off"); },
                           [cx] (juce::Graphics& g, const juce::String& s)
                           { drawLamp (g, cx - 26.0f, 571.0f, s == "on", s == "on" ? 3.2f : 3.0f); }, {} });
    }

    // The side chain's "IN" lamp: lit while sound arrives
    lives.push_back ({ scGain, { 74.0f, 108.0f, 20.0f, 28.0f },
                       [this] { return juce::String (sideLevel > 0.003f ? "on" : "off") + (isDimmed (TnParams::scGain) ? "d" : ""); },
                       [] (juce::Graphics& g, const juce::String& s)
                       {
                           const float a = s.endsWithChar ('d') ? dimAlpha : 1.0f;
                           const bool on = s.startsWith ("on");
                           drawLamp (g, 84.0f, 118.0f, on, on ? 3.2f : 3.0f, a);
                           smallText (g, "IN", 84.0f, 133.0f, 9.0f, 0.8f, juce::Justification::centred, muted().withMultipliedAlpha (a));
                       }, {} });

    // The output level lamps
    lives.push_back ({ "output", { kOutLampX - 7.0f, kOutLampY - 7.0f, 4.0f * kOutLampStep + 14.0f, 14.0f },
                       [this]
                       {
                           const float db = juce::Decibels::gainToDecibels (outLevel, -100.0f);
                           int n = 0;
                           while (n < 5 && db > kOutThresholds[n]) ++n;
                           return juce::String (n);
                       },
                       [] (juce::Graphics& g, const juce::String& s)
                       {
                           for (int i = 0; i < 5; ++i)
                               drawLamp (g, kOutLampX + kOutLampStep * (float) i, kOutLampY, i < s.getIntValue(), 2.6f);
                       }, {} });

    updateDimming();
    proc.setScopeActive (true);          // the engine records the scopes while the panel is open
    timerCallback();
    startTimerHz (30);
}

TonalatorPanel::~TonalatorPanel()
{
    proc.setScopeActive (false);
    stopTimer();
    setLookAndFeel (nullptr);
}

juce::Component* TonalatorPanel::findControl (const juce::String& id) const
{
    for (const auto& [name, c] : byId)
        if (name == id) return c;
    return nullptr;
}

juce::String TonalatorPanel::shownText (const juce::String& id) const
{
    for (const auto& l : lives)
        if (l.id == id) return l.shown;
    return {};
}

TnKnob& TonalatorPanel::knob (const char* id, float cx, float cy, float ring)
{
    auto k = std::make_unique<TnKnob> (proc.getValueTreeState(), id);
    // the bounds hold the gold range arc too (it is drawn by the knob, so it dims with it)
    k->setBounds (juce::Rectangle<float> (cx - ring - 2.0f, cy - ring - 2.0f, 2.0f * ring + 4.0f, 2.0f * ring + 4.0f).toNearestInt());
    k->setName (id);
    addAndMakeVisible (*k);
    auto& r = *k;
    byId.push_back ({ id, k.get() });
    owned.push_back (std::move (k));
    return r;
}

TnSegments& TonalatorPanel::segs (const char* id, juce::StringArray labels, juce::Rectangle<float> r, Kind kind, float rowH)
{
    auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.getValueTreeState().getParameter (id));
    jassert (p != nullptr);
    auto s = std::make_unique<TnSegments> (*p, std::move (labels), kind, rowH);
    s->setBounds (r.toNearestInt());
    s->setName (id);
    addAndMakeVisible (*s);
    auto& ref = *s;
    byId.push_back ({ id, s.get() });
    owned.push_back (std::move (s));
    return ref;
}

TnMenu& TonalatorPanel::menu (const char* id, const juce::String& name, juce::Rectangle<float> r)
{
    auto m = std::make_unique<TnMenu> (proc.getValueTreeState(), id, name);
    m->setBounds (r.toNearestInt());
    addAndMakeVisible (*m);
    auto& ref = *m;
    byId.push_back ({ id, m.get() });
    owned.push_back (std::move (m));
    return ref;
}

TnRouteLamp& TonalatorPanel::lamp (const char* id, int value, float cx, float cy)
{
    auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.getValueTreeState().getParameter (id));
    jassert (p != nullptr);
    auto l = std::make_unique<TnRouteLamp> (*p, value);
    l->setBounds (juce::Rectangle<float> (cx - TnRouteLamp::kLampX, cy - 7.0f, TnRouteLamp::widthFor ({}), 14.0f).toNearestInt());
    const auto name = juce::String (id) + ":" + juce::String (value);
    l->setName (name);
    addAndMakeVisible (*l);
    auto& ref = *l;
    byId.push_back ({ name, l.get() });
    owned.push_back (std::move (l));
    return ref;
}

// A control's name centred on cx with its baseline at y, dimmed with its control.
void TonalatorPanel::caption (const char* id, const char* name, float cx, float y)
{
    const juce::String owner (id), words (name);
    lives.push_back ({ owner + "/name", { cx - 29.0f, y - 10.0f, 58.0f, 12.0f },
                       [this, owner] { return juce::String (isDimmed (owner) ? "d" : "l"); },
                       [cx, y, words] (juce::Graphics& g, const juce::String& s)
                       {
                           textIn (g, words, labelFont(), cx, y, text().withMultipliedAlpha (s == "d" ? dimAlpha : 1.0f),
                                   juce::Justification::centred);
                       }, {} });
}

// A value text centred on cx with its baseline at y, dimmed with its control.
void TonalatorPanel::value (const char* id, float cx, float y, float halfWidth, std::function<juce::String()> textNow)
{
    const juce::String name (id);
    lives.push_back ({ name, { cx - halfWidth, y - 9.0f, 2.0f * halfWidth, 12.0f },
                       [this, name, textNow] { return textNow() + (isDimmed (name) ? "\n" : ""); },
                       [cx, y] (juce::Graphics& g, const juce::String& s)
                       {
                           const bool dim = s.endsWithChar ('\n');
                           smallText (g, dim ? s.dropLastCharacters (1) : s, cx, y, 9.5f, 0.4f, juce::Justification::centred,
                                      muted().withMultipliedAlpha (dim ? dimAlpha : 1.0f));
                       }, {} });
}

void TonalatorPanel::attachPopups (juce::Component* parent)
{
    for (auto& c : owned)
        if (auto* k = dynamic_cast<juce::Slider*> (c.get()))      // the knobs and the Wavefold fader
            k->setPopupDisplayEnabled (true, true, parent);
}

bool TonalatorPanel::isDimmed (const juce::String& id) const
{
    auto* c = findControl (id);
    return c != nullptr && dimOf (*c) < 1.0f;
}

// A control that does nothing at the moment is dimmed (it still works, so it can be set up in advance).
void TonalatorPanel::updateDimming()
{
    const auto P = proc.readParams();
    auto dim = [this] (const juce::String& id, bool off)
    {
        if (auto* c = findControl (id)) setDim (*c, off);
    };
    using namespace TnParams;
    dim (scGain, ! tonalator::isPatched (P, tonalator::PatSidechain));
    const bool noSource = ! tonalator::isPatched (P, tonalator::PatSource);
    for (const char* id : { srcRatio, srcFine, srcKeys }) dim (id, noSource);
    // (hard sync listens to the Source's cycles, not to its wave shape)
    dim (srcWave, P.fmFrom != tonalator::PatSource && P.foldFrom != tonalator::PatSource);
    const bool noLfo = ! tonalator::isPatched (P, tonalator::PatLfo);
    for (const char* id : { lfoRate, lfoWave }) dim (id, noLfo);
    dim (fmDepth, P.fmFrom == tonalator::PatOff);
    dim (foldMod, P.foldFrom == tonalator::PatOff);
    // Drone: no velocity and one voice; the envelope matters only if it is patched somewhere and turned up
    const bool drone = P.ampMode == tonalator::AmpDrone;
    const bool envUsed = (P.fmFrom == tonalator::PatEnvelope && P.fmDepth > 0.0f)
                      || (P.foldFrom == tonalator::PatEnvelope && P.foldMod != 0.0f);
    for (const char* id : { envAttack, envDecay, envSustain, envRelease })
        dim (id, drone && ! envUsed);
    for (const char* id : { TnParams::velocity, TnParams::voices })
        dim (id, drone);
}

float TonalatorPanel::foldMarkerX (float amount)
{
    return kFaderX + TnFader::kInset + (kFaderW - 2.0f * TnFader::kInset) * juce::jlimit (0.0f, 1.0f, amount);
}

// Reads the newest part of one wave's recording and turns it into points: a steady picture of two or three cycles, or,
// for signals too slow for that, the newest 1024 samples. (TESALATOR's scope. All five outputs of a voice come from one
// phase, so the triangle triggers the pictures of all five and of the mix; while the oscillator is hard-synced to the
// Source, the Source triggers them, because the oscillator then repeats with it.)
void TonalatorPanel::updateScope (int view, bool slow, int end)
{
    auto& line = traces[(size_t) view];
    const int w = (int) line.size() - 1;
    if (view == vLfo)
    {
        const int wave = proc.readParams().lfoWave;
        for (int i = 0; i <= w; ++i)
            line[(size_t) i] = lfoShape (wave, juce::jmin (0.9999f, (float) i / (float) w));
        return;
    }
    const int which = view == vMix ? tonalator::Engine::kScopeMix : (view == vSource ? tonalator::Engine::kScopeSource : view);
    if (slow && view <= vMix)
    {
        // very low pitches: the slow recording (about the last 2 seconds), shown whole, newest on the right
        constexpr int S = tonalator::Engine::kSlowScopeSize;
        float sl[S];
        if (view < vMix)
            proc.getEngine().scopeCopySlow (view, sl, S);
        else
        {
            // the mix: the five slow recordings at their levels, scaled to fit
            const auto P = proc.readParams();
            float one[S];
            std::fill (sl, sl + S, 0.0f);
            for (int o = 0; o < tonalator::kNumOutputs; ++o)
            {
                proc.getEngine().scopeCopySlow (o, one, S);
                for (int i = 0; i < S; ++i) sl[i] += P.mix[o] * one[i];
            }
            float top = 1.0e-4f;
            for (float v : sl) top = std::max (top, std::fabs (v));
            for (float& v : sl) v *= 0.95f / top;
        }
        for (int i = 0; i <= w; ++i)
        {
            const double pos = (double) (S - 1) * (double) i / (double) w;
            const int k = juce::jlimit (0, S - 2, (int) pos);
            const float fr = (float) (pos - (double) k);
            line[(size_t) i] = sl[k] + (sl[k + 1] - sl[k]) * fr;
        }
        return;
    }
    constexpr int N = 2048;
    float raw[N], ref[N];
    const int trigger = view == vSource || proc.readParams().syncFrom == tonalator::SyncSource
                          ? tonalator::Engine::kScopeSource : (int) tonalator::OutTri;
    proc.getEngine().scopeCopy (which, raw, N, end);
    proc.getEngine().scopeCopy (trigger, ref, N, end);

    double mean = 0.0, peakV = 0.0;
    for (float v : ref) mean += (double) v;
    mean /= (double) N;
    for (float v : raw) peakV = std::max (peakV, (double) std::fabs (v));

    double first = -1.0, last = -1.0;
    int count = 0;
    constexpr double hyst = 0.02;
    bool below = ref[0] < mean - hyst;
    for (int i = 1; i < N; ++i)
    {
        if (ref[i] < mean - hyst) below = true;
        else if (below && ref[i] >= mean)
        {
            const double pos = (double) (i - 1) + (mean - ref[i - 1]) / std::max (1.0e-9, (double) ref[i] - ref[i - 1]);
            if (first < 0.0) first = pos;
            last = pos;
            ++count;
            below = false;
        }
    }
    double start = (double) (N - 1024), window = 1024.0;
    if (count >= 2)
    {
        const double period = (last - first) / (double) (count - 1);
        const int cycles = std::min (view == vFold ? 3 : 2, (int) std::floor (((double) N - 2.0 - first) / period));
        if (period >= 4.0 && cycles >= 1) { start = first; window = period * (double) cycles; }
    }

    float gain = 1.0f;
    if (view == vMix)
    {
        // the mix is scaled to fit (it can be quiet or loud); the scale follows slowly
        const float want = peakV > 1.0e-4 ? (float) (0.95 / peakV) : mixGain;
        mixGain += 0.3f * (juce::jlimit (0.5f, 200.0f, want) - mixGain);
        gain = mixGain;
    }
    for (int i = 0; i <= w; ++i)
    {
        const double pos = start + window * (double) i / (double) w;
        const int k = juce::jlimit (0, N - 2, (int) pos);
        const float fr = (float) (pos - (double) k);
        line[(size_t) i] = (raw[k] + (raw[k + 1] - raw[k]) * fr) * gain;
    }
}

juce::Array<juce::Rectangle<int>> TonalatorPanel::liveAreas() const
{
    juce::Array<juce::Rectangle<int>> a;
    for (const auto& l : lives) a.add (l.area.getSmallestIntegerContainer());
    return a;
}

// The Preset menu shows the entry chosen last ("Custom" for a project saved before presets existed).
void TonalatorPanel::updatePresetMenu()
{
    const int shown = proc.shownPreset();
    if (shown >= 0)
        presetMenu.setSelectedId (shown + 1, juce::dontSendNotification);
    else
    {
        presetMenu.setSelectedId (0, juce::dontSendNotification);
        presetMenu.setText ("Custom", juce::dontSendNotification);
    }
    shownPresetId = shown;
}

void TonalatorPanel::timerCallback()
{
    if (proc.shownPreset() != shownPresetId) updatePresetMenu();
    {
        const auto t = qualityMenu->getItemText (qualityMenu->getSelectedItemIndex());     // "8x heavy" also on the closed menu
        if (t.isNotEmpty() && qualityMenu->getText() != t) qualityMenu->setText (t, juce::dontSendNotification);
    }
    updateDimming();
    outLevel = std::max (proc.getEngine().takeOutputPeak(), outLevel * 0.82f);
    sideLevel = std::max (proc.getEngine().takeSidechainPeak(), sideLevel * 0.82f);
    const bool slow = proc.getEngine().playedHz() < kSlowBelowHz;
    const int end = proc.getEngine().scopePosition();
    for (int v = 0; v < vCount; ++v)
        updateScope (v, slow, end);
    tickAreas.clearQuick();
    for (auto& l : lives)
    {
        const auto now = l.state();
        const bool scope = l.id.startsWith ("scope");
        if (scope || now != l.shown)
        {
            l.shown = now;
            tickAreas.add (l.area.getSmallestIntegerContainer());
            repaint (tickAreas.getLast());
        }
    }
}

void TonalatorPanel::paintOverChildren (juce::Graphics& g)
{
    for (const auto& l : lives)
        if (g.clipRegionIntersects (l.area.getSmallestIntegerContainer()))
            l.draw (g, l.shown);
}

// ------------------------------------------------------------------------------------------------ fixed artwork

std::vector<juce::Rectangle<float>> TonalatorPanel::textBoxes()
{
    std::vector<juce::Rectangle<float>> boxes;
    textLog() = &boxes;
    juce::Image img (juce::Image::ARGB, panelW, panelH, true);
    juce::Graphics g (img);
    paintArt (g);
    for (const auto& l : lives)
        l.draw (g, l.shown);
    textLog() = nullptr;
    return boxes;
}

void TonalatorPanel::paintArt (juce::Graphics& g)
{
    using J = juce::Justification;
    g.setColour (panel());
    g.fillRoundedRectangle (0.0f, 0.0f, (float) panelW, (float) panelH, 12.0f);

    // Header
    textIn (g, "TONALATOR", titleFont(), 340.0f, titleBaseline, goldText(), J::centred);
    g.setColour (gold());
    g.fillRect (132.0f, 24.6f, ornamentLeftEnd - 132.0f, 0.8f);
    g.fillRect (ornamentRightStart, 24.6f, 548.0f - ornamentRightStart, 0.8f);
    dot (g, 132.0f, 25.0f);
    dot (g, 548.0f, 25.0f);
    textIn (g, "PARTICLEDOTS", font (11.0f, false, 2.5f), 22.0f, 29.0f, muted(), J::centredLeft);

    // Preset row
    frame (g, 14.5f, 48.5f, 651.0f, 36.0f, juce::String::fromUTF8 ("PRESET \xc2\xb7 QUALITY"));
    rowTitle (g, "QUALITY", 542.0f, 73.5f, J::centredRight);

    // Row A: the outside sources
    frame (g, 14.5f, kAY, 122.0f, kAH, "SIDE CHAIN", 13.0f);
    frame (g, 142.5f, kAY, 278.0f, kAH, "SOURCE OSC");
    scopeBox (g, kScopes[vSource]);
    frame (g, 426.5f, kAY, 239.0f, kAH, "LFO");
    smallText (g, "shared by", 548, 143, 9.5f, 0.4f);
    smallText (g, "all voices", 548, 155, 9.5f, 0.4f);
    scopeBox (g, kScopes[vLfo]);

    // Row B: the patch bay. A source's line runs down; a destination's row runs across.
    frame (g, 14.5f, kBY, 651.0f, kBH, "PATCH", 250.0f);
    smallText (g, "OWN OUTPUTS", 312, kBY + 17, 9.0f, 1.6f);
    g.setColour (gold().withAlpha (0.55f));
    g.fillRect (218.0f, kBY + 13.7f, 52.0f, 0.6f);
    g.fillRect (354.0f, kBY + 13.7f, 52.0f, 0.6f);
    for (const auto& c : kColumns)
    {
        if (c.x == kXSc || c.x == kXSrc || c.x == kXLfo)
        {
            stroke (g, c.x, kAY + kAH, c.x, kRowY[2]);
            node (g, c.x, kAY + kAH);
            const bool left = c.x == kXSc;
            smallText (g, c.name, left ? c.x - 6 : c.x + 6, kBY + 29, 9.0f, 0.8f, left ? J::centredRight : J::centredLeft);
        }
        else
        {
            smallText (g, c.name, c.x, kBY + 29, 9.0f, 0.8f);
            stroke (g, c.x, kBY + 33, c.x, kRowY[2]);
        }
    }
    const char* names[3] = { "TO FM", "TO SYNC", "TO FOLD" };
    for (int r = 0; r < 3; ++r)
    {
        rowTitle (g, names[r], 24.0f, kRowY[r] + 4.0f);
        stroke (g, 84.0f, kRowY[r], r == 1 ? kXSrc : 628.0f, kRowY[r]);
    }

    // Row C: the oscillator
    frame (g, 14.5f, kCY, 651.0f, kCH, "OSCILLATOR");
    label (g, "COARSE", 58, 358);
    label (g, "FINE", 132, 351);
    smallText (g, "FM FROM", 248, 313.5f, 10.0f, 1.2f, J::centredLeft, soft());
    smallText (g, "HARD SYNC", 248, 335.5f, 10.0f, 1.2f, J::centredLeft, soft());
    rowTitle (g, "SNAP", 412, 309, J::centredRight);
    rowTitle (g, "SCALE", 412, 347, J::centredRight);

    // The core's line splits into the four shapes
    stroke (g, kCoreX, kCY + kCH, kCoreX, kBus1);
    node (g, kCoreX, kCY + kCH);
    stroke (g, kShapes[0].x + kShapeIn, kBus1, kShapes[3].x + kShapeIn, kBus1);
    for (const auto& sh : kShapes)
    {
        frame (g, sh.x, kDY, kShapeW, kDH, sh.title, 12.0f);       // first: its title gap must not rub out the arrow
        stroke (g, sh.x + kShapeIn, kBus1, sh.x + kShapeIn, kDY);
        arrowDown (g, sh.x + kShapeIn, kDY - 0.5f);
    }
    for (int s = 1; s < 3; ++s) dot (g, kShapes[s].x + kShapeIn, kBus1);
    dot (g, kCoreX, kBus1);

    // The wavefolder is fed by the sine
    frame (g, kFoldX, kDY, kFoldW, kDH, "WAVEFOLDER");
    const float sineRight = kShapes[3].x + kShapeW;
    stroke (g, sineRight, kFoldInY, kFoldX, kFoldInY);
    node (g, sineRight, kFoldInY);
    arrowRight (g, kFoldX - 0.5f, kFoldInY);
    for (int v : { vSquare, vSaw, vTri, vSine, vFold }) scopeBox (g, kScopes[v]);
    smallText (g, "sine", kFaderX, 451, 9.0f, 0.6f, J::centredLeft);
    smallText (g, "folded", kFaderX + kFaderW, 451, 9.0f, 0.6f, J::centredRight);
    label (g, "WAVEFOLD", 500, 451);

    // Row E: the mixer. Each of the five outputs runs down through its level into the mix line.
    frame (g, 14.5f, kEY, 651.0f, kEH, "MIXER", 172.0f);
    for (const float x : kMixX)
    {
        stroke (g, x, kDY + kDH, x, 556.0f);
        stroke (g, x, 586.0f, x, kBus2);
        node (g, x, kDY + kDH);
    }
    scopeBox (g, kScopes[vMix]);
    stroke (g, kMixX[0], kBus2, kAmpX, kBus2);
    for (int s = 1; s < 5; ++s) dot (g, kMixX[s], kBus2);

    // Row F: voices; the envelope works the amp, which feeds Volume
    frame (g, 14.5f, kFY, 160.0f, kFH, "VOICES");
    label (g, "GLIDE", 142, 685);
    frame (g, 180.5f, kFY, 485.0f, kFH, juce::String::fromUTF8 ("ENVELOPE \xc2\xb7 AMP"));
    stroke (g, kAmpX, kBus2, kAmpX, 635);
    arrowDown (g, kAmpX, 635);
    g.setColour (panel());
    g.fillRoundedRectangle (kAmpX - 17, 635, 34, 18, 9);
    g.setColour (gold());
    g.drawRoundedRectangle (kAmpX - 17, 635, 34, 18, 9, 0.9f);
    smallText (g, "AMP", kAmpX + 0.5f, 647.5f, 9.0f, 1.0f, J::centred, text());
    stroke (g, 570, kEnvCy, 588, kEnvCy);
    stroke (g, 588, kEnvCy, 588, 642);
    stroke (g, 588, 642, kAmpX - 17, 642);
    stroke (g, kAmpX, 653, kAmpX, 671);
    label (g, "VOLUME", kAmpX - 22, 691, J::centredRight);
    smallText (g, "OUTPUT", 488, 692, 9.5f, 0.6f, J::centredRight);
}

// ================================================================================================ editor

TonalatorAudioProcessorEditor::TonalatorAudioProcessorEditor (TonalatorAudioProcessor& p)
    : juce::AudioProcessorEditor (p), proc (p), panel (p)
{
    addAndMakeVisible (panel);
    panel.setBounds (0, 0, panelW, panelH);
    panel.attachPopups (this);
    panel.onZoomChosen = [this] (int z) { applyZoom (z); };
    setResizable (false, false);
    applyZoom (proc.getZoom());
}

void TonalatorAudioProcessorEditor::applyZoom (int z)
{
    proc.setZoom (z);
    const float s = TonalatorAudioProcessor::kZooms[proc.getZoom()];
    setSize (juce::roundToInt ((float) panelW * s), juce::roundToInt ((float) panelH * s));
}

void TonalatorAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (window());
}

void TonalatorAudioProcessorEditor::resized()
{
    const float s = (float) getWidth() / (float) panelW;
    panel.setTransform (juce::AffineTransform::scale (s));
}

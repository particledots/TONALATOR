// Every control of TONALATOR, as Logic sees it.
//
// IMPORTANT: these ids, their order, ranges and menu lists are fixed from the first build (0.1.0) and must never
// change. Saved projects and automation refer to them.
// If something must be added one day, add it at the END with ParameterID version 2.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace TnParams
{
    // Oscillator
    inline constexpr const char* coarse     = "coarse";
    inline constexpr const char* fine       = "fine";
    // Source oscillator
    inline constexpr const char* srcRatio   = "srcRatio";
    inline constexpr const char* srcFine    = "srcFine";
    inline constexpr const char* srcWave    = "srcWave";
    inline constexpr const char* srcKeys    = "srcKeys";
    // Linear FM and hard sync
    inline constexpr const char* fmFrom     = "fmFrom";
    inline constexpr const char* fmDepth    = "fmDepth";
    inline constexpr const char* syncFrom   = "syncFrom";
    // Wavefolder
    inline constexpr const char* fold       = "fold";
    inline constexpr const char* foldFrom   = "foldFrom";
    inline constexpr const char* foldMod    = "foldMod";
    // LFO and side chain
    inline constexpr const char* lfoRate    = "lfoRate";
    inline constexpr const char* lfoWave    = "lfoWave";
    inline constexpr const char* scGain     = "scGain";
    // Mixer
    inline constexpr const char* mixSquare  = "mixSquare";
    inline constexpr const char* mixSaw     = "mixSaw";
    inline constexpr const char* mixTri     = "mixTri";
    inline constexpr const char* mixSine    = "mixSine";
    inline constexpr const char* mixFold    = "mixFold";
    inline constexpr const char* volume     = "volume";
    // Amp
    inline constexpr const char* envAttack  = "envAttack";
    inline constexpr const char* envDecay   = "envDecay";
    inline constexpr const char* envSustain = "envSustain";
    inline constexpr const char* envRelease = "envRelease";
    inline constexpr const char* velocity   = "velocity";
    inline constexpr const char* ampMode    = "ampMode";
    // Playing
    inline constexpr const char* voices     = "voices";
    inline constexpr const char* glide      = "glide";
    inline constexpr const char* pitchSnap  = "pitchSnap";
    inline constexpr const char* pitchScale = "pitchScale";
    inline constexpr const char* pitchKey   = "pitchKey";
    inline constexpr const char* quality    = "quality";

    // The mixer's five levels in order (square, saw, triangle, sine, fold).
    inline constexpr const char* mix[5] = { mixSquare, mixSaw, mixTri, mixSine, mixFold };

    juce::StringArray patchChoices();       // what can feed FM and Wavefold (enum tonalator::Patch)
    juce::StringArray ratioChoices();       // the Source oscillator's ratios

    // The LFO rate knob's range: 0.02 .. 30 Hz, with 1 Hz a little below the middle.
    juce::NormalisableRange<float> lfoRateRange();

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // How values are written, in Logic and on the panel.
    juce::String percentText (float v);
    juce::String bipolarText (float v);
    juce::String semitoneText (float v);
    juce::String centText (float semitones);
    juce::String ratioText (int index);
    juce::String rateText (float hz);
    juce::String timeText (float knob);        // envelope times
    juce::String glideText (float knob);
    juce::String volumeText (float v);
    juce::String gainText (float db);
}

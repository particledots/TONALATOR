// The plugin wrapper. It talks to Logic, reads the control values, the MIDI and the side chain and passes them to the
// engine. It contains no sound-making code.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <tonalator/Engine.h>
#include <tonalator/Presets.h>
#include "Parameters.h"

class TonalatorAudioProcessor : public juce::AudioProcessor
{
public:
    TonalatorAudioProcessor();
    ~TonalatorAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }   // the longest Release

    // Programs = the Preset menu: 0 is "Init" (every control at its default), then the factory presets (engine Presets.h).
    // A preset never changes Pitch Snap, Scale, Key or Quality.
    int getNumPrograms() override { return tonalator::presets::kNumPresets; }
    int getCurrentProgram() override { return programIndex.load(); }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int i) override { return tonalator::presets::name (juce::jlimit (0, getNumPrograms() - 1, i)); }
    void changeProgramName (int, const juce::String&) override {}
    // The Preset menu entry chosen last (saved with the project), or -1 if a saved state does not say ("Custom").
    int shownPreset() const { return presetShown.load(); }

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getValueTreeState() { return apvts; }
    tonalator::Params readParams() const;                              // what the engine is given
    tonalator::Engine& getEngine() { return engine; }
    void setScopeActive (bool on) { engine.setScopeActive (on); }     // the panel is open: record the scopes

    // The panel's zoom (saved with the project). Index into kZooms.
    static constexpr int kNumZooms = 5;
    static constexpr float kZooms[kNumZooms] = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
    static constexpr int kDefaultZoom = 1;
    int getZoom() const { return zoom.load(); }
    void setZoom (int z) { zoom = juce::jlimit (0, kNumZooms - 1, z); }

private:
    void handleMidi (const juce::MidiMessage&);
    void applyParams (const tonalator::Params&);        // sets every control a preset sets

    juce::AudioProcessorValueTreeState apvts;
    tonalator::Engine engine;
    std::atomic<int> zoom { kDefaultZoom };
    std::atomic<int> programIndex { 0 }, presetShown { 0 };
    juce::AudioBuffer<float> sidechainCopy;              // the side chain, mixed to mono, before the output is written

    // Fast access to the current control values (audio thread).
    std::atomic<float> *coarse {}, *fine {}, *srcRatio {}, *srcFine {}, *srcWave {}, *srcKeys {};
    std::atomic<float> *fmFrom {}, *fmDepth {}, *syncFrom {}, *fold {}, *foldFrom {}, *foldMod {};
    std::atomic<float> *lfoRate {}, *lfoWave {}, *scGain {}, *mix[5] {}, *volume {};
    std::atomic<float> *envA {}, *envD {}, *envS {}, *envR {}, *velocity {}, *ampMode {};
    std::atomic<float> *voices {}, *glide {}, *snap {}, *scale {}, *key {}, *quality {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TonalatorAudioProcessor)
};

// The panel's own controls: knobs, switches (pill rows, lamp lists, option lamps), patch lamps, menus, and the look.
// Copied from TESALATOR, which has them from Triune (names changed). One is new here: the Wavefold fader.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Style.h"

class TnLookAndFeel : public juce::LookAndFeel_V4
{
public:
    TnLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return TnStyle::menuFont(); }
    juce::Font getPopupMenuFont() override { return TnStyle::font (13.0f); }
    juce::Font getSliderPopupFont (juce::Slider&) override { return TnStyle::font (13.0f); }
    juce::Font getLabelFont (juce::Label&) override { return TnStyle::menuFont(); }

    // The room a closed menu has for its text (panel units): the text is centred left of the arrow and must not reach it.
    static float menuTextRoom (const juce::ComboBox& box) { return (float) box.getWidth() - 20.0f; }
};

// A knob bound to one parameter: a black skirt with a cream cap and a dark pointer line, inside its gold range arc.
// The bounds are the arc's square plus 2 units, so the whole ring can be grabbed.
class TnKnob : public juce::Slider
{
public:
    TnKnob (juce::AudioProcessorValueTreeState&, const char* paramId);
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// The Wavefold fader: a horizontal slider with a cream cap in a slot with eleven ticks. The cap's centre travels from
// kInset to width - kInset.
class TnFader : public juce::Slider
{
public:
    TnFader (juce::AudioProcessorValueTreeState&, const char* paramId);
    static constexpr float kInset = 10.0f;
    static constexpr float kTrackH = 18.0f;
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// A switch bound to one parameter, drawn in one of three ways:
//   Pill:   a row of choices in a gold pill; the chosen one is lit by a blue lamp. Segments are as wide as their labels need.
//   List:   choices stacked with a lamp each.
//   Option: one on/off lamp with its label.
class TnSegments : public juce::Component
{
public:
    enum class Kind { Pill, List, Option };
    TnSegments (juce::RangedAudioParameter&, juce::StringArray labels, Kind kind, float rowHeight = 15.0f);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    const juce::StringArray& getLabels() const { return labels; }
    // True when every label fits its segment / row (for the check program).
    bool labelsFit() const;
    // The width a pill needs at least for its labels; the width an Option needs.
    static float pillMinWidth (const juce::StringArray&);
    static float optionWidth (const juce::String& label);

private:
    std::vector<float> pillEdges() const;      // x of every segment border, 0 .. width
    juce::RangedAudioParameter& param;
    juce::StringArray labels;
    Kind kind;
    float rowH;
    int selected = 0;
    juce::ParameterAttachment attachment;
};

// One lamp of the patch bay, bound to a choice parameter: lit when the parameter is at 'value'. Clicking it patches that
// source; clicking it while lit unplugs the row (value 0). It may carry a label to the right of the lamp.
// All the lamps of a row share one parameter, so a row takes one source.
class TnRouteLamp : public juce::Component
{
public:
    TnRouteLamp (juce::RangedAudioParameter&, int value, juce::String label = {});
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { click(); }
    void click();                                  // what a mouse click does (also used by the check program)
    bool isLit() const { return selected == value; }
    static constexpr float kLampX = 7.0f;          // the lamp's centre, from the component's left edge
    static float widthFor (const juce::String& label);
private:
    juce::RangedAudioParameter& param;
    int value;
    juce::String label;
    int selected = 0;
    juce::ParameterAttachment attachment;
};

// A drop-down menu bound to a choice parameter.
class TnMenu : public juce::ComboBox
{
public:
    TnMenu (juce::AudioProcessorValueTreeState&, const char* paramId, const juce::String& name);
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
};

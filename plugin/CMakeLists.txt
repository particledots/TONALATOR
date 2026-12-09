# The TONALATOR plugin wrapper: what Logic sees (AU / VST3), the controls and the panel.
# The sound itself lives in ../engine.
#
# The identifiers below were chosen once, for the first build (0.1.0), and must never change
# (Logic finds saved projects' plugins by them). Plugin code Tnal is used by no other particledots plugin
# (checked against all of them on 2026-12-08); Pdot is the shared particledots manufacturer code.

juce_add_plugin(Tonalator
    COMPANY_NAME                "particledots"
    BUNDLE_ID                   com.particledots.tonalator
    PLUGIN_MANUFACTURER_CODE    Pdot
    PLUGIN_CODE                 Tnal
    FORMATS                     AU VST3
    PRODUCT_NAME                "TONALATOR"
    PLUGIN_NAME                 "TONALATOR"
    DESCRIPTION                 "Sawtooth-core instrument (inspired by the Instruo tona, not affiliated)"
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Instrument Synth
    AU_MAIN_TYPE                kAudioUnitType_MusicDevice
)

target_sources(Tonalator PRIVATE
    Source/Parameters.h
    Source/Parameters.cpp
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
    Source/Controls.h
    Source/Controls.cpp
    Source/Style.h
)

target_compile_definitions(Tonalator PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(Tonalator
    PRIVATE
        tonalator_engine
        TonalatorFonts
        juce::juce_audio_processors
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

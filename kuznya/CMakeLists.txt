juce_add_plugin(Kuznya
    PRODUCT_NAME "Kuznya" COMPANY_NAME "Brain0ff"
    PLUGIN_MANUFACTURER_CODE Brn0 PLUGIN_CODE Kzn1
    FORMATS VST3 VST3_CATEGORIES Fx Distortion Reverb
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE)
target_sources(Kuznya PRIVATE src/Dsp.cpp src/Processor.cpp src/Editor.cpp)
target_link_libraries(Kuznya PRIVATE mazok_common juce::juce_recommended_warning_flags)

juce_add_console_app(KuznyaTests)
target_sources(KuznyaTests PRIVATE tests/Tests.cpp src/Dsp.cpp src/Processor.cpp src/Editor.cpp)
target_include_directories(KuznyaTests PRIVATE src)
target_compile_definitions(KuznyaTests PRIVATE JucePlugin_Name="Kuznya" JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(KuznyaTests PRIVATE mazok_common)

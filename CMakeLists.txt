cmake_minimum_required(VERSION 3.22)
project(DFAMSynth VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Add JUCE as a subdirectory (override with -DJUCE_DIR=path)
if(NOT DEFINED JUCE_DIR)
    if(EXISTS "C:/JUCE/CMakeLists.txt")
        set(JUCE_DIR "C:/JUCE")
    elseif(EXISTS "$ENV{HOME}/JUCE/CMakeLists.txt")
        set(JUCE_DIR "$ENV{HOME}/JUCE")
    else()
        message(FATAL_ERROR "JUCE not found. Set -DJUCE_DIR=<path-to-JUCE>")
    endif()
endif()
add_subdirectory("${JUCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/JUCE")

juce_add_plugin(DFAMSynth
    COMPANY_NAME "DFAMSynth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    PLUGIN_MANUFACTURER_CODE Dfam
    PLUGIN_CODE Dfam
    FORMATS VST3 Standalone
    PRODUCT_NAME "DFAM Synth"
)

juce_generate_juce_header(DFAMSynth)

target_sources(DFAMSynth
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/DSP/Oscillator.cpp
        Source/DSP/Envelope.cpp
        Source/DSP/NoiseGenerator.cpp
        Source/DSP/LadderFilter.cpp
        Source/DSP/Resonator.cpp
        Source/DSP/DfamReverb.cpp
        Source/DSP/Wavefolder.cpp
        Source/DSP/WaveBanks.cpp
        Source/Sequencer/Sequencer.cpp
        Source/UI/Widgets.cpp
        Source/Randomizer.cpp
)

target_include_directories(DFAMSynth
    PRIVATE
        Source
)

target_compile_definitions(DFAMSynth
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(DFAMSynth
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# ---------------------------------------------------------------------------
# DFAMRender: offline renderer (real processor -> WAV) for measuring and
# auditioning sound changes. Not part of the plugin.
option(DFAM_BUILD_RENDER_TOOL "Build the DFAMRender offline renderer" ON)
if(DFAM_BUILD_RENDER_TOOL)
    juce_add_console_app(DFAMRender PRODUCT_NAME "DFAMRender")
    juce_generate_juce_header(DFAMRender)
    target_sources(DFAMRender PRIVATE
        Tools/RenderMain.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/UI/Widgets.cpp
        Source/Randomizer.cpp
        Source/DSP/Oscillator.cpp
        Source/DSP/Envelope.cpp
        Source/DSP/NoiseGenerator.cpp
        Source/DSP/LadderFilter.cpp
        Source/DSP/Resonator.cpp
        Source/DSP/DfamReverb.cpp
        Source/DSP/Wavefolder.cpp
        Source/DSP/WaveBanks.cpp
        Source/Sequencer/Sequencer.cpp)
    target_include_directories(DFAMRender PRIVATE Source)
    target_compile_definitions(DFAMRender PRIVATE
        JucePlugin_Name="DFAM Synth"
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JUCE_STANDALONE_APPLICATION=0)
    target_link_libraries(DFAMRender PRIVATE
        juce::juce_audio_utils juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()

# DFAMTests: unit and processor-level tests (exit code = failures).
option(DFAM_BUILD_TESTS "Build the DFAMTests test runner" ON)
if(DFAM_BUILD_TESTS)
    juce_add_console_app(DFAMTests PRODUCT_NAME "DFAMTests")
    juce_generate_juce_header(DFAMTests)
    target_sources(DFAMTests PRIVATE
        Tools/TestMain.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/UI/Widgets.cpp
        Source/Randomizer.cpp
        Source/DSP/Oscillator.cpp
        Source/DSP/Envelope.cpp
        Source/DSP/NoiseGenerator.cpp
        Source/DSP/LadderFilter.cpp
        Source/DSP/Resonator.cpp
        Source/DSP/DfamReverb.cpp
        Source/DSP/Wavefolder.cpp
        Source/DSP/WaveBanks.cpp
        Source/Sequencer/Sequencer.cpp)
    target_include_directories(DFAMTests PRIVATE Source)
    target_compile_definitions(DFAMTests PRIVATE
        JucePlugin_Name="DFAM Synth"
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JUCE_STANDALONE_APPLICATION=0)
    target_link_libraries(DFAMTests PRIVATE
        juce::juce_audio_utils juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()

cmake_minimum_required(VERSION 3.22)

project(TTMix VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Static MSVC runtime: the plug-in loads without the Visual C++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(TTMIX_BUILD_TESTS "Build the DSP test runner" ON)
set(TTMIX_JUCE_PATH "" CACHE PATH "Optional local JUCE checkout; downloaded when empty")

if(TTMIX_JUCE_PATH)
    add_subdirectory(${TTMIX_JUCE_PATH} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.9
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(TTMIX_DSP_SOURCES
    Source/dsp/Biquad.h
    Source/dsp/EqModule.h
    Source/dsp/EqModule.cpp
    Source/dsp/Compressor.h
    Source/dsp/Compressor.cpp
    Source/dsp/Limiter.h
    Source/dsp/Limiter.cpp
    Source/dsp/LoudnessMeter.h
    Source/dsp/LoudnessMeter.cpp
    Source/dsp/ModuleApi.h
    Source/dsp/MixRules.h
    Source/dsp/MixRules.cpp
    Source/dsp/DspUtil.h
    Source/dsp/Modules.h
    Source/dsp/ModuleRegistry.cpp
    Source/dsp/CoreModules.cpp
    Source/dsp/DynamicsModules.cpp
    Source/dsp/ToneModules.cpp
    Source/dsp/SpaceModules.cpp
    Source/dsp/RhythmModules.cpp
    Source/dsp/Pitch.h
    Source/dsp/Pitch.cpp
    Source/dsp/PitchModules.cpp
    Source/dsp/MasterModules.cpp
    Source/dsp/SpectralModules.cpp
    Source/dsp/VocoderModule.cpp
    Source/dsp/ModulePresets.h
    Source/dsp/ModulePresets.cpp)

juce_add_plugin(TTMix
    COMPANY_NAME "tai thung studio"
    PLUGIN_MANUFACTURER_CODE Ttst
    PLUGIN_CODE Ttmx
    FORMATS VST3 Standalone
    PRODUCT_NAME "Bep Anh Trung"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Dynamics EQ)

target_sources(TTMix PRIVATE
    ${TTMIX_DSP_SOURCES}
    Source/Parameters.h
    Source/Parameters.cpp
    Source/PresetManager.h
    Source/PresetManager.cpp
    Source/InstanceHub.h
    Source/InstanceHub.cpp
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
    Source/ui/LookAndFeel.h
    Source/ui/LookAndFeel.cpp
    Source/ui/Widgets.h
    Source/ui/Widgets.cpp
    Source/ui/ModulePanels.h
    Source/ui/ModulePanels.cpp
    Source/ui/ExtraPanels.h
    Source/ui/ExtraPanels.cpp
    Source/ui/GuidePanels.cpp
    Source/ui/Device.h
    Source/ui/Device.cpp
    Source/ui/GuidePanels.h)

target_include_directories(TTMix PRIVATE Source)

target_compile_definitions(TTMix PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

# Interface font: Be Vietnam Pro (SIL Open Font License, see Resources/Fonts/OFL.txt).
juce_add_binary_data(TTMixFonts
    NAMESPACE TTMixFonts
    SOURCES
        Resources/Fonts/BeVietnamPro-Regular.ttf
        Resources/Fonts/BeVietnamPro-SemiBold.ttf)

target_link_libraries(TTMix
    PRIVATE
        TTMixFonts
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(TTMIX_BUILD_TESTS)
    juce_add_console_app(TTMixTests PRODUCT_NAME "TTMixTests")
    target_sources(TTMixTests PRIVATE ${TTMIX_DSP_SOURCES} Tests/DspTests.cpp)
    target_include_directories(TTMixTests PRIVATE Source)
    target_compile_definitions(TTMixTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(TTMixTests
        PRIVATE
            juce::juce_dsp
            juce::juce_audio_basics
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
endif()

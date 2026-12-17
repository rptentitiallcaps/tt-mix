cmake_minimum_required(VERSION 3.22)

if(APPLE)
    if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET OR CMAKE_OSX_DEPLOYMENT_TARGET STREQUAL "")
        set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version (High Sierra+)")
    endif()
    if(NOT DEFINED CMAKE_OSX_ARCHITECTURES OR CMAKE_OSX_ARCHITECTURES STREQUAL "")
        set(CMAKE_OSX_ARCHITECTURES "x86_64;arm64" CACHE STRING "Universal Binary (Intel + Apple Silicon)")
    endif()
endif()

project(TTMix VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Static MSVC runtime: the plug-in loads without the Visual C++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(TTMIX_BUILD_TESTS "Build the DSP test runner" ON)
option(TTMIX_BUILD_CLAP "Build CLAP plugin format via clap-juce-extensions" OFF)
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
    Source/dsp/FastMath.h
    Source/dsp/SimdKernels.h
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
    Source/dsp/Contracts.h
    Source/dsp/Oversampler.h
    Source/dsp/Convolution.h
    Source/dsp/TempoDetector.h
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
    Source/dsp/ModulePresets.cpp
    Source/dsp/VocalPitchEditor.h
    Source/dsp/VocalPitchEditor.cpp
    Source/dsp/SpatialStage.h
    Source/dsp/SpatialStage.cpp
    Source/dsp/TrackClassifier.h)

# Sampler DSP (Bep Anh Trung 2): real-time code, no UI headers, tested in TTMixTests.
set(TTSAMPLER_DSP_SOURCES
    Source/sampler/dsp/SampleData.h
    Source/sampler/dsp/Kit.h
    Source/sampler/dsp/SampleTags.h
    Source/sampler/dsp/SamplerEngine.h
    Source/sampler/dsp/SamplerEngine.cpp
    Source/sampler/dsp/Scales.h
    Source/sampler/dsp/Slicer.h
    Source/sampler/dsp/Slicer.cpp
    Source/sampler/dsp/Analysis.h
    Source/sampler/dsp/Analysis.cpp
    Source/sampler/dsp/SoundClass.h
    Source/sampler/dsp/SoundClass.cpp
    Source/sampler/dsp/KeyLayout.h
    Source/sampler/dsp/FolderTree.h
    Source/sampler/dsp/KeyZones.h
    Source/sampler/dsp/Stretch.h
    Source/sampler/dsp/Stretch.cpp
    Source/sampler/dsp/RealtimeStretch.h
    Source/sampler/dsp/PadFx.h
    Source/sampler/dsp/PadFx.cpp
    Source/sampler/dsp/LibraryQuery.h
    Source/sampler/dsp/LibraryQuery.cpp
    Source/sampler/dsp/Guide.h
    Source/sampler/dsp/Guide.cpp
    Source/sampler/dsp/KitCombo.h
    Source/sampler/dsp/KitCombo.cpp
    Source/sampler/dsp/GenrePresets.h
    Source/sampler/dsp/GenrePresets.cpp
    Source/sampler/dsp/PatternPlayer.h
    Source/sampler/dsp/SfzParser.h)

# Interface font: Inter (SIL Open Font License 1.1, Helvetica-style neo-grotesque with full Vietnamese).
juce_add_binary_data(TTMixFonts
    NAMESPACE TTMixFonts
    SOURCES
        Resources/Fonts/Inter-Regular.ttf
        Resources/Fonts/Inter-SemiBold.ttf)

# Shared core of both plug-ins. INTERFACE libraries: each plug-in compiles the sources
# itself, so both keep their own JUCE build and nothing is linked twice.
add_library(BepCoreDsp INTERFACE)
target_sources(BepCoreDsp INTERFACE ${TTMIX_DSP_SOURCES})
target_include_directories(BepCoreDsp INTERFACE Source)

add_library(BepCoreUi INTERFACE)
target_sources(BepCoreUi INTERFACE
    Source/ui/LookAndFeel.h
    Source/ui/LookAndFeel.cpp
    Source/ui/DeviceStyle.h
    Source/ui/DeviceStyle.cpp)
target_include_directories(BepCoreUi INTERFACE Source)
target_link_libraries(BepCoreUi INTERFACE TTMixFonts)

set(BEP_COMMON_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

if(APPLE)
    set(BEP_PLUGIN_FORMATS VST3 AU Standalone)
else()
    set(BEP_PLUGIN_FORMATS VST3 Standalone)
endif()

juce_add_plugin(TTMix
    COMPANY_NAME "tai thung studio"
    BUNDLE_ID "com.taithungstudio.bepanhtrung"
    PLUGIN_MANUFACTURER_CODE Ttst
    PLUGIN_CODE Ttmx
    FORMATS ${BEP_PLUGIN_FORMATS}
    PRODUCT_NAME "Bep Anh Trung"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Bep Anh Trung can quyen micro de thu am live trong ZAI DIEU."
    VST3_CATEGORIES Fx Dynamics EQ)

target_sources(TTMix PRIVATE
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
    Source/ui/Widgets.h
    Source/ui/Widgets.cpp
    Source/ui/ModulePanels.h
    Source/ui/ModulePanels.cpp
    Source/ui/ExtraPanels.h
    Source/ui/ExtraPanels.cpp
    Source/ui/GuidePanels.cpp
    Source/ui/Device.h
    Source/ui/Device.cpp
    Source/ui/GuidePanels.h
    Source/ui/ZaiDieuPanel.h
    Source/ui/ZaiDieuPanel.cpp
    Source/ui/SpaceStagePanel.h
    Source/ui/SpaceStagePanel.cpp)

target_include_directories(TTMix PRIVATE Source)

target_compile_definitions(TTMix PUBLIC ${BEP_COMMON_DEFINITIONS})

target_link_libraries(TTMix
    PRIVATE
        BepCoreDsp
        BepCoreUi
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Bep Anh Trung 2: sampling instrument (VSTi). Codes and the state tag are permanent.
juce_add_plugin(BepAnhTrung2
    COMPANY_NAME "tai thung studio"
    BUNDLE_ID "com.taithungstudio.bepanhtrung2"
    PLUGIN_MANUFACTURER_CODE Ttst
    PLUGIN_CODE Bat2
    FORMATS ${BEP_PLUGIN_FORMATS}
    PRODUCT_NAME "Bep Anh Trung 2"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Sampler)

target_sources(BepAnhTrung2 PRIVATE
    ${TTSAMPLER_DSP_SOURCES}
    Source/sampler/Recipes.h
    Source/sampler/SampleLoader.h
    Source/sampler/SampleLoader.cpp
    Source/sampler/PackLibrary.h
    Source/sampler/PackLibrary.cpp
    Source/sampler/KitModel.h
    Source/sampler/KitModel.cpp
    Source/sampler/SamplerProcessor.h
    Source/sampler/SamplerProcessor.cpp
    Source/sampler/SamplerEditor.h
    Source/sampler/SamplerEditor.cpp
    Source/sampler/SamplerPages.h
    Source/sampler/SamplerPages.cpp)

target_include_directories(BepAnhTrung2 PRIVATE Source)
target_compile_definitions(BepAnhTrung2 PUBLIC ${BEP_COMMON_DEFINITIONS})

target_link_libraries(BepAnhTrung2
    PRIVATE
        BepCoreDsp
        BepCoreUi
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(TTMIX_BUILD_CLAP)
    include(FetchContent)
    FetchContent_Declare(clap_juce_extensions
        GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG main
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(clap_juce_extensions)

    clap_juce_extensions_plugin(TARGET TTMix
        CLAP_ID "com.taithungstudio.bepanhtrung"
        CLAP_FEATURES audio-effect mixing mastering equalizer)

    clap_juce_extensions_plugin(TARGET BepAnhTrung2
        CLAP_ID "com.taithungstudio.bepanhtrung2"
        CLAP_FEATURES instrument sampler drum)
endif()

if(TTMIX_BUILD_TESTS)
    juce_add_console_app(TTMixTests PRODUCT_NAME "TTMixTests")
    target_sources(TTMixTests PRIVATE ${TTSAMPLER_DSP_SOURCES} Tests/DspTests.cpp)
    target_include_directories(TTMixTests PRIVATE Source)
    target_compile_definitions(TTMixTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(TTMixTests
        PRIVATE
            BepCoreDsp
            juce::juce_dsp
            juce::juce_audio_basics
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    if(MSVC)
        target_link_options(TTMixTests PRIVATE /STACK:4194304)
    endif()
endif()

# ---------------------------------------------------------------------------
# BepAnhTrungMCP: Native C++ MCP (Model Context Protocol) server for BAT1 & BAT2.
juce_add_console_app(BepAnhTrungMCP PRODUCT_NAME "BepAnhTrungMCP")
target_sources(BepAnhTrungMCP PRIVATE
    ${TTSAMPLER_DSP_SOURCES}
    Source/mcp/McpBridge.h
    Source/mcp/BepAnhTrungMcpMain.cpp)
target_include_directories(BepAnhTrungMCP PRIVATE Source)
target_compile_definitions(BepAnhTrungMCP PRIVATE ${BEP_COMMON_DEFINITIONS})
target_link_libraries(BepAnhTrungMCP
    PRIVATE
        BepCoreDsp
        juce::juce_dsp
        juce::juce_audio_formats
        juce::juce_audio_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

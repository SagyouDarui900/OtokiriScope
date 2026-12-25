cmake_minimum_required(VERSION 3.22)

project(OtokiriScope VERSION 1.1.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.10
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(OtokiriScope
    COMPANY_NAME "OtokiriScope"
    BUNDLE_ID "com.github.otokiriscope.OtokiriScope"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Otks
    PLUGIN_CODE Otks
    FORMATS VST3
    PRODUCT_NAME "OtokiriScope"
)

juce_add_binary_data(OtokiriScopeResources
    SOURCES
        Resources/logo.png
        Resources/Fonts/EncodeSansExpanded-Black.ttf
        Resources/Fonts/ChakraPetch-SemiBold.ttf
        Resources/Fonts/RocknRollOne-Regular.ttf
)

juce_generate_juce_header(OtokiriScope)

target_sources(OtokiriScope PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/ui/OtokiriTheme.h
)

target_compile_definitions(OtokiriScope
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

if (MSVC)
    target_compile_options(OtokiriScope PRIVATE /utf-8)
endif()

target_link_libraries(OtokiriScope
    PRIVATE
        OtokiriScopeResources
        juce::juce_audio_utils
        juce::juce_gui_extra
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

option(OTOKIRISCOPE_BUILD_TESTS "Build OtokiriScope unit tests" ON)
if (OTOKIRISCOPE_BUILD_TESTS)
    enable_testing()
    juce_add_console_app(OtokiriProcessorTest
        PRODUCT_NAME "OtokiriProcessorTest"
    )
    juce_generate_juce_header(OtokiriProcessorTest)
    target_sources(OtokiriProcessorTest PRIVATE
        Tests/OtokiriProcessorTest.cpp
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/ui/OtokiriTheme.h
    )
    target_compile_definitions(OtokiriProcessorTest PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
    )
    if (MSVC)
        target_compile_options(OtokiriProcessorTest PRIVATE /utf-8)
    endif()
    target_link_libraries(OtokiriProcessorTest
        PRIVATE
            OtokiriScopeResources
            juce::juce_audio_utils
            juce::juce_gui_extra
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags
    )
    add_test(NAME OtokiriProcessorTest COMMAND OtokiriProcessorTest)
endif()

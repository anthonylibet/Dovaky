cmake_minimum_required(VERSION 3.22)

project(DovakyBeat VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")

# JUCE : soit un dossier local (-DJUCE_DIR=/chemin/vers/JUCE), soit telecharge automatiquement.
if(DEFINED JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

option(DOVAKY_BUILD_TESTS "Construire les tests" ON)

juce_add_plugin(DovakyBeat
    COMPANY_NAME "Dovaky"
    BUNDLE_ID "com.dovaky.beat"
    PLUGIN_MANUFACTURER_CODE Dvky
    PLUGIN_CODE DvBt
    FORMATS VST3 AU
    PRODUCT_NAME "Dovaky Beat"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Drum
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    COPY_PLUGIN_AFTER_BUILD FALSE)

set(DOVAKY_SOURCES
    Source/SampleData.cpp
    Source/SampleClassifier.cpp
    Source/BeatExporter.cpp
    Source/Patterns.cpp
    Source/SampleDatabase.cpp
    Source/SoundFeatures.cpp
    Source/SpliceDatabase.cpp
    Source/ClaudeStyles.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/LaneComponent.cpp
    Source/LibraryPanel.cpp
    Source/StylePicker.cpp
    Source/ShapePanel.cpp
    Source/SoundPanel.cpp
    Source/MidiEditor.cpp
    Source/TypeColours.cpp
    Source/TypeColoursPanel.cpp
    Source/SettingsPanel.cpp
    Source/MidiClip.cpp
    Source/Favourites.cpp
    Source/SoundBrowser.cpp
    Source/Tuning.cpp
    Source/Look.cpp)

target_sources(DovakyBeat PRIVATE ${DOVAKY_SOURCES})

# SQLite pour lire la base de l'app Splice : systeme sur Mac/Linux, winsqlite3 (fourni par Windows 10+) sur Windows.
if(WIN32)
    set(DOVAKY_SQLITE winsqlite3)
else()
    find_package(SQLite3 REQUIRED)
    set(DOVAKY_SQLITE SQLite::SQLite3)
endif()
target_link_libraries(DovakyBeat PRIVATE ${DOVAKY_SQLITE})

target_compile_options(DovakyBeat PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

target_compile_definitions(DovakyBeat PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(DovakyBeat
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Dovaky Sampler : une piste de Dovaky Beat sous forme d'instrument (son integre, enveloppe complete).
juce_add_plugin(DovakySampler
    COMPANY_NAME "Dovaky"
    BUNDLE_ID "com.dovaky.sampler"
    PLUGIN_MANUFACTURER_CODE Dvky
    PLUGIN_CODE DvSm
    FORMATS VST3 AU
    PRODUCT_NAME "Dovaky Sampler"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    COPY_PLUGIN_AFTER_BUILD FALSE)

set(SAMPLER_SOURCES
    Source/Sampler/SamplerEngine.cpp
    Source/Sampler/SamplerPitch.cpp
    Source/Sampler/SamplerParts.cpp
    Source/Sampler/SamplerLink.cpp
    Source/Sampler/SamplerLinkPanel.cpp
    Source/Sampler/SamplerProcessor.cpp
    Source/Sampler/SamplerEditor.cpp)

target_sources(DovakySampler PRIVATE
    ${SAMPLER_SOURCES}
    Source/SampleData.cpp
    Source/SampleClassifier.cpp
    Source/SampleDatabase.cpp
    Source/SoundFeatures.cpp
    Source/SpliceDatabase.cpp
    Source/ClaudeStyles.cpp
    Source/StylePicker.cpp
    Source/TypeColours.cpp
    Source/Favourites.cpp
    Source/SoundBrowser.cpp
    Source/Tuning.cpp
    Source/Look.cpp)
target_compile_options(DovakySampler PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
target_compile_definitions(DovakySampler PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(DovakySampler
    PRIVATE
        ${DOVAKY_SQLITE}
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Dovaky FX : risers, downlifters, impacts... de la bibliotheque, cales sur le morceau.
juce_add_plugin(DovakyFX
    COMPANY_NAME "Dovaky"
    BUNDLE_ID "com.dovaky.fx"
    PLUGIN_MANUFACTURER_CODE Dvky
    PLUGIN_CODE DvFx
    FORMATS VST3 AU
    PRODUCT_NAME "Dovaky FX"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    COPY_PLUGIN_AFTER_BUILD FALSE)

set(FX_SOURCES
    Source/Fx/FxProcessor.cpp
    Source/Fx/FxRender.cpp
    Source/Fx/FxEditor.cpp)

target_sources(DovakyFX PRIVATE
    ${FX_SOURCES}
    Source/SampleData.cpp
    Source/SampleClassifier.cpp
    Source/SampleDatabase.cpp
    Source/SoundFeatures.cpp
    Source/SpliceDatabase.cpp
    Source/ClaudeStyles.cpp
    Source/StylePicker.cpp
    Source/LibraryPanel.cpp
    Source/Favourites.cpp
    Source/SoundBrowser.cpp
    Source/Tuning.cpp
    Source/Look.cpp)
target_compile_options(DovakyFX PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
target_compile_definitions(DovakyFX PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(DovakyFX
    PRIVATE
        ${DOVAKY_SQLITE}
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(DOVAKY_BUILD_TESTS)
    # Application console qui compile les memes sources que le plugin, sans hote.
    juce_add_console_app(DovakyBeatTests PRODUCT_NAME "DovakyBeatTests")
    target_sources(DovakyBeatTests PRIVATE Tests/TestMain.cpp ${DOVAKY_SOURCES} ${SAMPLER_SOURCES} ${FX_SOURCES})
    target_include_directories(DovakyBeatTests PRIVATE Source)
    target_compile_options(DovakyBeatTests PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
    target_compile_definitions(DovakyBeatTests PRIVATE
        JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 JUCE_STANDALONE_APPLICATION=1
        DOVAKY_SAMPLER_NO_ENTRY=1 DOVAKY_FX_NO_ENTRY=1)
    target_link_libraries(DovakyBeatTests PRIVATE
        ${DOVAKY_SQLITE}
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
endif()

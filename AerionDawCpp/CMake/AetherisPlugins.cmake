# The Aetheris Suite as VST3 plugins for any host: one .vst3 for every plugin in
# Source/Devices, all in <build>/AetherisSuite/Aetheris Suite, with a folder of
# pictures (and, outside Aerion's installer, sounds) they share.
#
#   cmake -B build -DAERION_BUILD_SUITE_PLUGINS=ON
#   cmake --build build --config Release --target AetherisPlugins
option(AERION_BUILD_SUITE_PLUGINS "Build the Aetheris Suite as VST3 plugins" OFF)
if (NOT AERION_BUILD_SUITE_PLUGINS)
    return()
endif()

# JUCE and the suite, compiled once and linked into every plugin.
add_library(AetherisCore STATIC
    Source/Devices/Device.cpp
    Source/Devices/Capture.cpp
    Source/Devices/DeviceEditor.cpp
    Source/Devices/Help.cpp
    Source/Devices/Mastering.cpp
    Source/Audio/LoudnessMeter.cpp
    Source/Devices/Riffs.cpp
    Source/Devices/UserPresets.cpp
    Source/SuitePlugins/Shared.cpp)
target_compile_features(AetherisCore PUBLIC cxx_std_20)
set_target_properties(AetherisCore PROPERTIES POSITION_INDEPENDENT_CODE ON VISIBILITY_INLINES_HIDDEN ON
    C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)
target_link_libraries(AetherisCore PRIVATE
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_audio_formats juce::juce_dsp juce::juce_gui_extra)
target_compile_definitions(AetherisCore PRIVATE
    AETHERIS_PLUGINS=1 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_REPORT_APP_USAGE=0
    _USE_MATH_DEFINES NOMINMAX $<TARGET_PROPERTY:AerionNam,INTERFACE_COMPILE_DEFINITIONS>)
target_include_directories(AetherisCore PRIVATE Source/SuitePlugins/Juce)
target_include_directories(AetherisCore SYSTEM PRIVATE $<TARGET_PROPERTY:AerionNam,INTERFACE_SYSTEM_INCLUDE_DIRECTORIES>)
target_compile_definitions(AetherisCore INTERFACE $<TARGET_PROPERTY:AetherisCore,COMPILE_DEFINITIONS>)
target_include_directories(AetherisCore INTERFACE $<TARGET_PROPERTY:AetherisCore,INCLUDE_DIRECTORIES>)

set(AETHERIS_FOLDER "${CMAKE_BINARY_DIR}/AetherisSuite/Aetheris Suite")
add_custom_target(AetherisPlugins ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${AETHERIS_FOLDER}/Shared/Pictures"
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Suite" "${AETHERIS_FOLDER}/Shared/Pictures"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE" "${CMAKE_CURRENT_SOURCE_DIR}/../CREDITS.md" "${CMAKE_CURRENT_SOURCE_DIR}/../THIRD-PARTY-LICENSES.txt" "${AETHERIS_FOLDER}/Shared")

# The code (four letters) and the bundle id tell a host which plugin a song uses: they never change.
function(aetheris_plugin id name code category)
    set(target "Aetheris_${id}")
    set(instrument FALSE)
    if (category STREQUAL "Instrument")
        set(instrument TRUE)
    endif()
    juce_add_plugin(${target}
        PRODUCT_NAME "${name}"
        VERSION ${PROJECT_VERSION}
        COMPANY_NAME "Aethos Studio"
        BUNDLE_ID "com.aethos.aetheris.${id}"
        PLUGIN_MANUFACTURER_CODE Aeth
        PLUGIN_CODE ${code}
        DESCRIPTION "${name}, Aetheris Suite"
        FORMATS VST3
        IS_SYNTH ${instrument}
        NEEDS_MIDI_INPUT ${instrument}
        VST3_CATEGORIES ${category} ${ARGN}
        VST3_AUTO_MANIFEST FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(${target} PRIVATE Source/SuitePlugins/Plugin.cpp)
    target_compile_definitions(${target} PRIVATE AETHERIS_DEVICE="${id}")
    # JUCE adds its modules as source files: without them, as they are in AetherisCore.
    get_target_property(linked ${target} LINK_LIBRARIES)
    list(FILTER linked EXCLUDE REGEX "^juce::juce_audio_plugin_client$|^juce::juce_audio_processors|^juce::juce_gui|^juce::juce_core")
    set_target_properties(${target} PROPERTIES LINK_LIBRARIES "${linked}")
    target_link_libraries(${target} PRIVATE AetherisCore)
    # Not through the static library: its model types sign themselves up, and unused files are left out.
    target_link_libraries(${target}_VST3 PRIVATE AerionNam)
    add_custom_command(TARGET ${target}_VST3 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "$<TARGET_FILE_DIR:${target}_VST3>/../.." "${AETHERIS_FOLDER}/${name}.vst3")
    if (APPLE)
        add_custom_command(TARGET ${target}_VST3 POST_BUILD
            COMMAND /usr/bin/codesign --force --deep --sign - "${AETHERIS_FOLDER}/${name}.vst3")
    endif()
    add_dependencies(AetherisPlugins ${target}_VST3)
endfunction()

aetheris_plugin(eq         "EQ"          AeEq Fx EQ)
aetheris_plugin(compressor "Compressor"  AeCo Fx Dynamics)
aetheris_plugin(gate       "Gate"        AeGa Fx Dynamics)
aetheris_plugin(deesser    "De-Esser"    AeDs Fx Dynamics)
aetheris_plugin(limiter    "Limiter"     AeLi Fx Dynamics)
aetheris_plugin(saturator  "Emberbite"   AeSa Fx Distortion)
aetheris_plugin(delay      "Echowraith"  AeDl Fx Delay)
aetheris_plugin(reverb     "Stonehall"   AeRv Fx Reverb)
aetheris_plugin(modulation "Tidewheel"   AeMo Fx Modulation)
aetheris_plugin(pump       "Warpulse"    AePu Fx Dynamics)
aetheris_plugin(utility    "Utility"     AeUt Fx Tools)
aetheris_plugin(amp        "Ironmaw"     AeAm Fx Distortion)
aetheris_plugin(tuner      "Tuner"       AeTu Fx Tools)
aetheris_plugin(ambience   "Everdeep"    AeAb Fx Reverb)
aetheris_plugin(voidtide   "Voidtide"    AeVo Fx Delay)
aetheris_plugin(mastering  "Stormcrest"  AeMa Fx Mastering)
aetheris_plugin(synth      "Nightspire"  AeSy Instrument Synth)
aetheris_plugin(sampler    "Shardkeeper" AeSm Instrument Sampler)
aetheris_plugin(drums      "Thunderhide" AeDr Instrument Drum)
aetheris_plugin(bass       "Grimroot"    AeBa Instrument Sampler)
aetheris_plugin(guitar     "Ravenstring" AeGu Instrument Sampler)
aetheris_plugin(celtic     "Feywind"     AeCe Instrument Sampler)
aetheris_plugin(soundscape "Veilwalker"  AeSc Instrument Sampler)
aetheris_plugin(piano      "Ivorygrave"  AePi Instrument Piano)

cmake_minimum_required(VERSION 3.20)

# One version for everything. A release build passes the release tag's version
# (the tag without its leading v, e.g. 0.5.1 or 0.5.1-alpha.2) as
# AERION_PACKAGE_VERSION. The update check, About dialog, crash reports,
# installers, the exe's file version and the macOS bundle all follow it, so they
# cannot disagree. A local build, with no tag, uses AERION_DEFAULT_VERSION.
set(AERION_DEFAULT_VERSION 0.7.4)
set(AERION_PACKAGE_VERSION "" CACHE STRING
    "Version of a release build: the release tag without its leading v; empty for a local build (AERION_DEFAULT_VERSION)")
if (AERION_PACKAGE_VERSION)
    string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+(\\.[0-9]+)?" AERION_VERSION_CORE "${AERION_PACKAGE_VERSION}")
    if (NOT AERION_VERSION_CORE)
        message(FATAL_ERROR "AERION_PACKAGE_VERSION must start with major.minor.patch (got '${AERION_PACKAGE_VERSION}')")
    endif()
else()
    set(AERION_VERSION_CORE ${AERION_DEFAULT_VERSION})
endif()

# Aerion runs on macOS 11 and later. Ignored outside macOS.
if (NOT CMAKE_OSX_DEPLOYMENT_TARGET OR CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS 11.0)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Oldest macOS version Aerion runs on" FORCE)
endif()
set(AERION_OSX_DEPLOYMENT_TARGET "${CMAKE_OSX_DEPLOYMENT_TARGET}")

# The numeric part (0.5.1) is the project version; a suffix such as -alpha.2
# only lives in AERION_PACKAGE_VERSION, because file and bundle versions are numbers.
project(AerionDaw VERSION ${AERION_VERSION_CORE})
if (NOT AERION_PACKAGE_VERSION)
    set(AERION_PACKAGE_VERSION "${PROJECT_VERSION}")
endif()

# Release stage shown next to the version (About dialog, installer title).
set(AERION_RELEASE_STAGE "Alpha" CACHE STRING "Release stage shown next to the version, e.g. Alpha, Beta; empty for none")

# Linux packages: where Aerion and what it reads at run time lie.
set(AERION_LINUX_FOLDER "opt/aerion-daw")

# GCC 15 and later also check templates nobody uses, and Tracktion's nanorange has a misspelt name in one.
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 15)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wno-template-body>)
endif()

# Fetch Tracktion Engine (includes JUCE)
include(FetchContent)
set(TRACKTION_BUILD_EXAMPLES OFF CACHE BOOL "Disable Tracktion examples" FORCE)
set(TRACKTION_BUILD_TESTS OFF CACHE BOOL "Disable Tracktion tests" FORCE)
set(TRACKTION_BUILD_BENCHMARKS OFF CACHE BOOL "Disable Tracktion benchmarks" FORCE)

FetchContent_Declare(
    tracktion_engine
    GIT_REPOSITORY https://github.com/Tracktion/tracktion_engine.git
    GIT_TAG        v3.2.0
    GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(tracktion_engine)
# Tracktion's examples folder overwrites the target with 10.13 for the whole build,
# where the amp's library (NAM) does not compile.
set(CMAKE_OSX_DEPLOYMENT_TARGET "${AERION_OSX_DEPLOYMENT_TARGET}")
target_compile_definitions(tracktion_engine INTERFACE
    TRACKTION_ENABLE_CONTROL_SURFACES=1
    TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1
)

# Aerion's changes to Tracktion Engine (see Patches/README.md). Applied to the
# tree FetchContent uses, including a local FETCHCONTENT_SOURCE_DIR checkout.
include(CMake/ApplyPatches.cmake)
aerion_apply_patches("${tracktion_engine_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/Patches/tracktion")

# MSVC: /EHa instead of /EHsc, so that when PluginFaultGuard catches a crash
# inside a hosted plugin, the destructors of the frames in between run. That
# releases the lock JUCE's plugin wrapper holds while the plugin processes.
if (MSVC)
    string(REPLACE "/EHsc" "/EHa" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
endif()

# ---- Local AI: ONNX Runtime (MIT), prebuilt -------------------------------------
# Milestone 7 (Documentation/MILESTONE_7.md). Aerion does not link ONNX Runtime:
# Source/AI/OnnxRuntime.cpp loads the library by its full path the first time an
# AI feature runs, so nothing of it is loaded while AI is unused, a missing or
# unloadable library only switches Local AI off, and the universal macOS build
# links although Microsoft ships ONNX Runtime for Apple Silicon only (an Intel
# Mac reports Local AI as unavailable). Only the headers are needed to compile;
# the library is copied next to the app (Windows) or into Contents/Frameworks.
set(AERION_ORT_VERSION "1.32.0")
if (WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(_aerion_ort_url  "https://github.com/microsoft/onnxruntime/releases/download/v${AERION_ORT_VERSION}/onnxruntime-win-x64-${AERION_ORT_VERSION}.zip")
    set(_aerion_ort_hash "SHA256=aaa1d04fcf86bd31e84b90bc0cbde80e632bd0720dcc5d8ba05c4fe45c09d127")
elseif (APPLE)
    set(_aerion_ort_url  "https://github.com/microsoft/onnxruntime/releases/download/v${AERION_ORT_VERSION}/onnxruntime-osx-arm64-${AERION_ORT_VERSION}.tgz")
    set(_aerion_ort_hash "SHA256=8ddca23f532b9d4fbb279ba9b08dab6c0ac94fdc9aec2eb44a1db7049216c043")
elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    set(_aerion_ort_url  "https://github.com/microsoft/onnxruntime/releases/download/v${AERION_ORT_VERSION}/onnxruntime-linux-x64-${AERION_ORT_VERSION}.tgz")
    set(_aerion_ort_hash "SHA256=bb169b7e374731730d2ae406fb39de7be4b315f413a9132efe896261c31bb503")
endif()

if (_aerion_ort_url)
    option(AERION_ENABLE_LOCAL_AI "Build the local AI features (ONNX Runtime, loaded at run time)" ON)
else()
    set(AERION_ENABLE_LOCAL_AI OFF CACHE BOOL "No prebuilt ONNX Runtime for this platform" FORCE)
endif()

if (AERION_ENABLE_LOCAL_AI)
    FetchContent_Declare(onnxruntime_prebuilt
        URL      "${_aerion_ort_url}"
        URL_HASH "${_aerion_ort_hash}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(onnxruntime_prebuilt)
    set(AERION_ORT_INCLUDE_DIR "${onnxruntime_prebuilt_SOURCE_DIR}/include")
    if (WIN32)
        set(AERION_ORT_RUNTIME_FILES
            "${onnxruntime_prebuilt_SOURCE_DIR}/lib/onnxruntime.dll"
            "${onnxruntime_prebuilt_SOURCE_DIR}/lib/onnxruntime_providers_shared.dll")
    elseif (NOT APPLE)
        set(AERION_ORT_RUNTIME_FILES
            "${onnxruntime_prebuilt_SOURCE_DIR}/lib/libonnxruntime.so.${AERION_ORT_VERSION}")
    else()
        set(AERION_ORT_RUNTIME_FILES
            "${onnxruntime_prebuilt_SOURCE_DIR}/lib/libonnxruntime.${AERION_ORT_VERSION}.dylib")
    endif()
    message(STATUS "Aerion DAW: Local AI on (ONNX Runtime ${AERION_ORT_VERSION}, loaded at run time)")
else()
    message(STATUS "Aerion DAW: Local AI off")
endif()

# aerion_use_local_ai(<target> <copy runtime>): ONNX Runtime headers and the
# AERION_LOCAL_AI define for a target; with <copy runtime> TRUE the library is
# copied next to its executable after each build (on macOS into the bundle's
# Frameworks folder, before the ad-hoc signing step below).
function(aerion_use_local_ai target copy_runtime)
    if (NOT AERION_ENABLE_LOCAL_AI)
        target_compile_definitions(${target} PRIVATE AERION_LOCAL_AI=0)
        return()
    endif()
    target_compile_definitions(${target} PRIVATE AERION_LOCAL_AI=1 ORT_API_MANUAL_INIT AERION_ORT_VERSION="${AERION_ORT_VERSION}")
    target_include_directories(${target} PRIVATE "${AERION_ORT_INCLUDE_DIR}")
    if (NOT copy_runtime)
        return()
    endif()
    if (APPLE AND TARGET ${target} AND "${target}" STREQUAL "AerionDaw")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Frameworks"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AERION_ORT_RUNTIME_FILES}
                    "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Frameworks/libonnxruntime.dylib"
            COMMENT "Copying ONNX Runtime into the app bundle")
    elseif (APPLE)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AERION_ORT_RUNTIME_FILES} "$<TARGET_FILE_DIR:${target}>/libonnxruntime.dylib"
            COMMENT "Copying ONNX Runtime next to ${target}")
    elseif (NOT WIN32)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AERION_ORT_RUNTIME_FILES} "$<TARGET_FILE_DIR:${target}>/libonnxruntime.so"
            COMMENT "Copying ONNX Runtime next to ${target}")
    else()
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AERION_ORT_RUNTIME_FILES} "$<TARGET_FILE_DIR:${target}>"
            COMMENT "Copying ONNX Runtime next to ${target}")
    endif()
endfunction()

# Setup executable
juce_add_gui_app(AerionDaw
    PRODUCT_NAME "Aerion DAW"
    VERSION ${PROJECT_VERSION}
    COMPANY_NAME "Aethos Studio Ltd."
    BUNDLE_ID "com.aethos.aeriondaw"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Aerion DAW records audio from your audio interface and microphone."
    ICON_BIG "Resources/aerion_logo.svg"
    ICON_SMALL "Resources/aerion_logo.svg"
)

# ONNX Runtime headers, and its library copied into the build output. Must come
# before the macOS ad-hoc signing step, which signs what is in the bundle.
aerion_use_local_ai(AerionDaw TRUE)

# ---- Local AI models, installed with Aerion --------------------------------------
# Every model marked "bundled" in Resources/LocalAI/models.json ships inside the
# app and its installer, so no feature downloads anything at run time. The files
# come from AERION_MODELS_DIR/<id>/<version>/<file>; a model with a "buildUrl"
# (Basic Pitch) is fetched there at configure time, the others (HTDemucs,
# EfficientAT) are made by the scripts in Tools/LocalAI, which the release workflow runs.
# Each file must match the manifest's SHA-256. They are copied next to the exe
# (Windows: Models/...) or into the bundle (macOS: Contents/Resources/Models/...).
set(AERION_MODELS_DIR "${CMAKE_BINARY_DIR}/models" CACHE PATH "Folder holding the bundled Local AI models, as <id>/<version>/<file>")
option(AERION_REQUIRE_BUNDLED_MODELS "Fail the configure step when a bundled model is missing (release packaging)" OFF)
set(AERION_BUNDLED_MODELS "")
if (AERION_ENABLE_LOCAL_AI)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/LocalAI/models.json")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Resources/LocalAI/models.json" _aerion_manifest)
    string(JSON _aerion_model_count LENGTH "${_aerion_manifest}" models)
    math(EXPR _aerion_last_model "${_aerion_model_count} - 1")
    foreach (_i RANGE ${_aerion_last_model})
        string(JSON _bundled ERROR_VARIABLE _err GET "${_aerion_manifest}" models ${_i} bundled)
        if (NOT _bundled OR _err)
            continue()
        endif()
        string(JSON _id      GET "${_aerion_manifest}" models ${_i} id)
        string(JSON _version GET "${_aerion_manifest}" models ${_i} version)
        string(JSON _file    GET "${_aerion_manifest}" models ${_i} file)
        string(JSON _sha     GET "${_aerion_manifest}" models ${_i} sha256)
        string(JSON _url ERROR_VARIABLE _err GET "${_aerion_manifest}" models ${_i} buildUrl)
        if (_err)
            set(_url "")
        endif()

        set(_rel "${_id}/${_version}/${_file}")
        set(_src "${AERION_MODELS_DIR}/${_rel}")
        if (NOT EXISTS "${_src}" AND _url)
            message(STATUS "Aerion DAW: downloading model ${_id} for the build")
            file(DOWNLOAD "${_url}" "${_src}" EXPECTED_HASH SHA256=${_sha} STATUS _st)
            list(GET _st 0 _code)
            if (NOT _code EQUAL 0)
                file(REMOVE "${_src}")
            endif()
        endif()

        set(_problem "")
        if (NOT EXISTS "${_src}")
            set(_problem "is missing: ${_src}")
        else()
            file(SHA256 "${_src}" _have)
            if (NOT _have STREQUAL _sha)
                set(_problem "does not match the manifest (sha256 ${_have}, expected ${_sha}): ${_src}")
            endif()
        endif()

        if (_problem)
            if (AERION_REQUIRE_BUNDLED_MODELS)
                message(FATAL_ERROR "Aerion DAW: bundled model ${_id} ${_problem}")
            endif()
            message(WARNING "Aerion DAW: bundled model ${_id} ${_problem}. This build leaves it out; the feature that needs it will say so.")
        else()
            list(APPEND AERION_BUNDLED_MODELS "${_rel}")
        endif()
    endforeach()

    foreach (_rel IN LISTS AERION_BUNDLED_MODELS)
        get_filename_component(_reldir "${_rel}" DIRECTORY)
        if (APPLE)
            set(_dest "$<TARGET_BUNDLE_CONTENT_DIR:AerionDaw>/Resources/Models/${_rel}")
        else()
            set(_dest "$<TARGET_FILE_DIR:AerionDaw>/Models/${_rel}")
        endif()
        add_custom_command(TARGET AerionDaw POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${AERION_MODELS_DIR}/${_rel}" "${_dest}"
            COMMENT "Copying the ${_rel} model into the build output")
        if (WIN32)
            install(FILES "${AERION_MODELS_DIR}/${_rel}" DESTINATION "Models/${_reldir}" COMPONENT local_ai)
        elseif (NOT APPLE)
            install(FILES "${AERION_MODELS_DIR}/${_rel}" DESTINATION "${AERION_LINUX_FOLDER}/Models/${_reldir}" COMPONENT aerion)
        endif()   # macOS: the bundle already holds it
    endforeach()
    list(LENGTH AERION_BUNDLED_MODELS _n)
    message(STATUS "Aerion DAW: ${_n} Local AI model(s) bundled")
endif()

# ---- Whose work is in Aerion ------------------------------------------------------
# The credits and the licence texts travel with every copy (CREDITS.md at the root).
set(AERION_NOTICES "${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE" "${CMAKE_CURRENT_SOURCE_DIR}/../CREDITS.md" "${CMAKE_CURRENT_SOURCE_DIR}/../THIRD-PARTY-LICENSES.txt")
if (AERION_ENABLE_LOCAL_AI)
    configure_file("${onnxruntime_prebuilt_SOURCE_DIR}/ThirdPartyNotices.txt" "${CMAKE_BINARY_DIR}/notices/ONNXRuntime-ThirdPartyNotices.txt" COPYONLY)
    list(APPEND AERION_NOTICES "${CMAKE_BINARY_DIR}/notices/ONNXRuntime-ThirdPartyNotices.txt")
endif()
if (APPLE)
    add_custom_command(TARGET AerionDaw POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:AerionDaw>/Resources/Licences"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AERION_NOTICES} "$<TARGET_BUNDLE_CONTENT_DIR:AerionDaw>/Resources/Licences"
        COMMENT "Copying the credits and licences into the app bundle")
elseif (WIN32)
    install(FILES ${AERION_NOTICES} DESTINATION "Licences" COMPONENT core)
else()
    install(FILES ${AERION_NOTICES} DESTINATION "${AERION_LINUX_FOLDER}/Licences" COMPONENT aerion)
endif()

# ---- Recorded sounds of the Aetheris Suite ---------------------------------------
# Public-domain drums and bass, made by "AerionBench --make-sounds=<sources>,<folder>"
# (Tools/Sounds/fetch_sources.sh fetches the sources). Without them the plugins fall back
# to calculated sounds.
set(AERION_SOUNDS_DIR "${CMAKE_BINARY_DIR}/sounds" CACHE PATH "Folder holding the recorded sounds of the Aetheris Suite")
option(AERION_REQUIRE_SOUNDS "Fail the configure step when the recorded sounds are missing (release packaging)" OFF)
if (EXISTS "${AERION_SOUNDS_DIR}/sounds.json")
    if (APPLE)
        set(_sounds "$<TARGET_BUNDLE_CONTENT_DIR:AerionDaw>/Resources/Sounds")
    else()
        set(_sounds "$<TARGET_FILE_DIR:AerionDaw>/Sounds")
    endif()
    add_custom_command(TARGET AerionDaw POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${AERION_SOUNDS_DIR}" "${_sounds}"
        COMMENT "Copying the recorded sounds into the build output")
    if (WIN32)
        install(DIRECTORY "${AERION_SOUNDS_DIR}/" DESTINATION "Sounds" COMPONENT core)
    elseif (NOT APPLE)
        install(DIRECTORY "${AERION_SOUNDS_DIR}/" DESTINATION "${AERION_LINUX_FOLDER}/Sounds" COMPONENT aerion)
    endif()
elseif (AERION_REQUIRE_SOUNDS)
    message(FATAL_ERROR "Aerion DAW: no recorded sounds in ${AERION_SOUNDS_DIR}")
else()
    message(WARNING "Aerion DAW: no recorded sounds in ${AERION_SOUNDS_DIR}. Drums and Bass will use calculated sounds.")
endif()

# macOS-specific bundle and signing configuration
if (APPLE)
    set_target_properties(AerionDaw PROPERTIES
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.aethos.aeriondaw"
        MACOSX_BUNDLE_BUNDLE_NAME "Aerion DAW"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_LONG_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_COPYRIGHT "Copyright © Aethos Studio Ltd."
        MACOSX_DEPLOYMENT_TARGET "11.0"
    )

    # Ad-hoc code signing for local development builds.
    # For distribution, you'll need a proper signing identity.
    add_custom_command(TARGET AerionDaw POST_BUILD
        COMMAND /usr/bin/codesign --force --deep --sign - "$<TARGET_BUNDLE_DIR:AerionDaw>"
        COMMENT "Ad-hoc code signing for macOS app bundle"
    )
endif()

# Linux: Aerion shows no web pages, and WebKit would be a large thing to depend on.
if (NOT WIN32 AND NOT APPLE)
    add_compile_definitions(JUCE_WEB_BROWSER=0)
    # Windows and macOS read MP3 files with their own decoders; here JUCE does.
    add_compile_definitions(JUCE_USE_MP3AUDIOFORMAT=1)
    # libcurl is loaded when it is needed: one built on Ubuntu does not match Fedora's when linked.
    add_compile_definitions(JUCE_LOAD_CURL_SYMBOLS_LAZILY=1)
endif()

# The rendered pictures of the Aetheris Suite (Tools/SuiteArt makes them).
file(GLOB _aerion_suite_pictures CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Suite/*.jpg" "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Suite/*.png")
juce_add_binary_data(AerionSuitePictures HEADER_NAME "SuiteArt.h" NAMESPACE SuiteArt SOURCES ${_aerion_suite_pictures})
set_target_properties(AerionSuitePictures PROPERTIES POSITION_INDEPENDENT_CODE ON)

# The interface fonts: Windows and macOS bring their own.
set(_aerion_interface_fonts)
if (UNIX AND NOT APPLE)
    set(_aerion_interface_fonts
        Resources/Fonts/Inter-Regular.ttf
        Resources/Fonts/Inter-Bold.ttf
        Resources/Fonts/JetBrainsMono-Bold.ttf)
endif()

juce_add_binary_data(AerionDawResources
    SOURCES
        ${_aerion_interface_fonts}
        Resources/aerion_logo_ui.svg
        Resources/aerion_fader.svg
        Resources/asio_compatible_logo.svg
        Resources/Cinzel-Regular.ttf
        Resources/Cinzel-Bold.ttf
        # The signs of written music (Views/ScoreEditor.cpp).
        Resources/Fonts/Bravura.otf
        Resources/Icons/aerion_inspector.svg
        Resources/Icons/aerion_browser.svg
        Resources/Icons/aerion_select.svg
        Resources/Icons/aerion_cut.svg
        Resources/Icons/aerion_comp.svg
        Resources/Icons/aerion_punch.svg
        Resources/Icons/aerion_pdc.svg
        Resources/Icons/aerion_magnet.svg
        Resources/Icons/aerion_metronome.svg
        Resources/Icons/aerion_countin.svg
        Resources/Icons/aerion_xfade.svg
        Resources/Icons/aerion_auto.svg
        Resources/Icons/aerion_undo.svg
        Resources/Icons/aerion_redo.svg
        Resources/Icons/aerion_draw.svg
        Resources/Icons/aerion_erase.svg
        Resources/Icons/aerion_mute_tool.svg
        Resources/Icons/aerion_ripple.svg
        Resources/Icons/aerion_quantize.svg
        Resources/Icons/aerion_zoom_song.svg
        Resources/Icons/aerion_zoom_loop.svg
        Resources/Icons/aerion_follow.svg
        Resources/Icons/aerion_transport_play.svg
        Resources/Icons/aerion_transport_stop.svg
        Resources/Icons/aerion_transport_record.svg
        Resources/Icons/aerion_transport_rewind.svg
        Resources/Icons/aerion_transport_forward.svg
        Resources/Icons/aerion_transport_loop.svg
        # Local AI model list (Source/AI/ModelRegistry.cpp).
        Resources/LocalAI/models.json
        # The user manual (Help > User Manual), kept at the repository root.
        ../Aerion-DAW-Manual.html
)

juce_generate_juce_header(AerionDaw)

# Add source files
target_sources(AerionDaw PRIVATE
    Source/Main.cpp
    Source/UI/WindowFrame.h
    Source/UI/WindowFrame.cpp
    Source/UI/GlobalKeys.h
    Source/UI/GlobalKeys.cpp
    Source/UI/KeyboardPlaying.cpp
    Source/MainComponent.h
    Source/MainComponent.cpp
    Source/MainComponentActions.cpp
    Source/Actions/ActionRegistry.h
    Source/Actions/ActionRegistry.cpp
    Source/Actions/Macros.cpp
    Source/Workspace/LayoutModel.cpp
    Source/Workspace/Profile.cpp
    Source/Score/Notation.cpp
    Source/Score/Technique.cpp
    Source/Score/Form.cpp
    Source/Score/ChordShapes.cpp
    Source/Score/Performance.cpp
    Source/Score/GuitarPro.cpp
    Source/Score/GuitarPro7.cpp
    Source/Score/GuitarProImport.cpp
    Source/Score/MusicXml.cpp
    Source/Score/AsciiTab.cpp
    Source/Score/MidiExport.cpp
    Source/Score/PdfPages.cpp
    Source/Devices/Device.cpp
    Source/Devices/Capture.cpp
    Source/Devices/DeviceEditor.cpp
    Source/Devices/Help.cpp
    Source/Devices/Mastering.cpp
    Source/Devices/Riffs.cpp
    Source/Devices/UserPresets.cpp
    Source/UI/ThemeTypefaces.cpp
    Source/AerionTooltipWindow.h
    Source/AerionTooltipWindow.cpp
    Source/ProjectData.h
    Source/ProjectData.cpp
    Source/AudioEngine.h
    Source/AudioEngine.cpp
    Source/Audio/LoudnessMeter.h
    Source/Audio/LoudnessMeter.cpp
    Source/Audio/OutputAnalysers.h
    Source/Audio/OutputAnalysers.cpp
    Source/Audio/OutputTap.h
    Source/Audio/MasterTap.h
    Source/Audio/TapTempo.h
    Source/Audio/Timecode.h
    Source/PluginFaultGuard.h
    Source/BridgedPluginWatch.h
    Source/UserManual.h
    Source/PluginFaultGuard.cpp
    Source/CrashReporter.h
    Source/CrashReporter.cpp
    Source/ScannerProcesses.h
    Source/ScannerProcesses.cpp
    Source/ProcessExit.h
    Source/ProcessExit.cpp
    Source/Keymap.h
    Source/GoogleDriveClient.h
    Source/GoogleDriveClient.cpp
    Source/AI/Job.h
    Source/AI/OnnxRuntime.h
    Source/AI/OnnxRuntime.cpp
    Source/AI/InferenceService.h
    Source/AI/InferenceService.cpp
    Source/AI/ModelRegistry.h
    Source/AI/ModelRegistry.cpp
    Source/AI/AudioAnalysis.h
    Source/AI/AudioAnalysis.cpp
    Source/AI/AnalysisCache.h
    Source/AI/AnalysisCache.cpp
    Source/AI/ClipAnalysis.h
    Source/AI/ClipAnalysis.cpp
    Source/AI/BasicPitch.h
    Source/AI/BasicPitch.cpp
    Source/AI/ClipToMidi.h
    Source/AI/ClipToMidi.cpp
    Source/AI/StemSeparator.h
    Source/AI/StemSeparator.cpp
    Source/AI/ClipStems.h
    Source/AI/ClipStems.cpp
    Source/AI/SongBreakdown.h
    Source/AI/SongBreakdown.cpp
    Source/AI/PitchTracker.cpp
    Source/AI/ClipPitch.cpp
    Source/Views/ModelManagerWindow.h
    Source/Views/ScoreEditor.h
    Source/Views/ScoreEditor.cpp
    Source/Views/ScoreTechniques.cpp
    Source/Views/ScorePedal.cpp
    Source/Views/ScoreSong.cpp
    Source/Views/ScoreFiles.cpp
    Source/Views/ScorePractice.cpp
    Source/Assistant/AssistantTools.h
    Source/Assistant/AssistantTools.cpp
    Source/Assistant/MixMeasurement.cpp
    Source/Assistant/PluginStates.cpp
    Source/Assistant/PluginWindowUse.cpp
    Source/Assistant/KeyStore.h
    Source/Assistant/KeyStore.cpp
    Source/Assistant/Conversation.h
    Source/Assistant/Conversation.cpp
    Source/Assistant/Assistant.h
    Source/Assistant/Assistant.cpp
    Source/Assistant/ChatStore.h
    Source/Assistant/ChatStore.cpp
    Source/Views/RefractChat.h
    Source/Views/BrowserList.h
    Source/Views/ThemeEditor.h
    Source/UI/Themes.h
    Source/Views/AssistantPanel.h
    Source/Views/SyncWindow.h
    Source/Views/ConvertToMidiDialog.h
    Source/Export/MixdownExportDialog.h
    Source/Export/MixdownExportDialog.cpp
    Source/Export/MixdownExportJob.h
    Source/Export/MixdownExportJob.cpp
    Source/Export/WaveformPreviewComponent.h
    Source/Updates/UpdateChecker.h
    Source/Updates/UpdateChecker.cpp
    Source/Updates/Downloader.h
    Source/Updates/Downloader.cpp
    Source/Updates/UpdateDialog.h
    Source/Updates/Updater.h
)

# Link necessary JUCE and Tracktion modules
target_link_libraries(AerionDaw PRIVATE
    juce::juce_core
    juce::juce_data_structures
    juce::juce_events
    juce::juce_graphics
    juce::juce_gui_basics
    juce::juce_gui_extra
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_cryptography
    tracktion_core
    tracktion_graph
    tracktion_engine
    AerionDawResources
)

# Compile modern C++
target_compile_features(AerionDaw PRIVATE cxx_std_20)

# Enable plugin hosting in juce_audio_processors. Without these, the
# format manager has zero formats and PluginDirectoryScanner is a no-op.
target_compile_definitions(AerionDaw PRIVATE
    JUCE_PLUGINHOST_VST3=1
    $<$<PLATFORM_ID:Darwin>:JUCE_PLUGINHOST_AU=1>
    AERION_RELEASE_STAGE="${AERION_RELEASE_STAGE}"
)

# --- Paint / hot-path profiling (opt-in) ---------------------------------------
# Turns on the AERION_PROFILE_* probes in Source/UI/Profiling.h, which report
# paint timings and per-pass item counts to the JUCE log every few seconds.
# OFF by default: with the option off the macros expand to nothing, so profiled
# call sites cost nothing in shipping builds.
#
#   cmake --preset win-msvc-release -S AerionDawCpp -B build -DAERION_ENABLE_PROFILING=ON
option(AERION_ENABLE_PROFILING "Enable Aerion paint/hot-path profiling probes" OFF)

if (AERION_ENABLE_PROFILING)
    target_compile_definitions(AerionDaw PRIVATE AERION_ENABLE_PROFILING=1)
    message(STATUS "Aerion DAW: paint profiling ENABLED - timings will be written to the app log.")
endif()

# --- Audio backends ------------------------------------------------------------
# JUCE's juce_audio_devices already enables the platform-native backends by
# default (WASAPI + DirectSound on Windows, CoreAudio on macOS, ALSA on Linux).
# This block adds the other "industry standard" backends that are opt-in due
# to external SDK / library dependencies, auto-detecting them so each user's
# build picks up whatever is actually installed on their machine.

# ---- ASIO (Windows-only, GPLv3, on by default) --------------------------------
# Steinberg's ASIO SDK is now available under GPLv3 (https://www.steinberg.net/
# developers/), which is GPL-compatible with the rest of the Aerion stack
# (Tracktion Engine v3.2 is GPL). We therefore include the SDK headers in the
# repo (under AerionDawCpp/External/) and enable JUCE_ASIO for **all build
# configurations** when the SDK is present, so a fresh clone gets ASIO in both
# Debug and Release without any extra steps.
#
# Override with -DAERION_ENABLE_ASIO=<AUTO|NEVER|DEBUG_ONLY>:
#   AUTO         (default) - all configs, when the SDK is present
#   NEVER                  - never compile ASIO (use to validate a SDK-free build)
#   DEBUG_ONLY             - legacy mode: only enable ASIO in Debug configs
#
# The SDK is auto-discovered under AerionDawCpp/External/ (any folder name),
# or via -DAERION_ASIO_SDK_DIR=<path> / the ASIO_SDK_DIR environment variable.
#
# Trademark notice: "ASIO" is a trademark of Steinberg Media Technologies GmbH.
# Aerion uses the official ASIO-compatible logo and attribution per Steinberg's
# trademark guidelines (see Resources/asio_compatible_logo.svg + About box +
# Splash screen).
set(AERION_ENABLE_ASIO "AUTO" CACHE STRING
    "ASIO inclusion policy: AUTO (all configs), NEVER, DEBUG_ONLY.")
set_property(CACHE AERION_ENABLE_ASIO PROPERTY STRINGS AUTO NEVER DEBUG_ONLY)

if (WIN32 AND NOT AERION_ENABLE_ASIO STREQUAL "NEVER")
    if (NOT DEFINED AERION_ASIO_SDK_DIR AND DEFINED ENV{ASIO_SDK_DIR})
        set(AERION_ASIO_SDK_DIR "$ENV{ASIO_SDK_DIR}")
    endif()

    # Probe explicit overrides first, then walk a small tree under External/ so
    # the SDK works whether the user renamed it to /asiosdk or kept the
    # versioned name (e.g. ASIO-SDK_2.3.4_2025-10-15/ASIOSDK).
    set(_aerion_asio_explicit_dirs
        "${AERION_ASIO_SDK_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/External/asiosdk"
        "${CMAKE_CURRENT_SOURCE_DIR}/../External/asiosdk")

    set(_aerion_asio_search_roots
        "${CMAKE_CURRENT_SOURCE_DIR}/External"
        "${CMAKE_CURRENT_SOURCE_DIR}/../External")

    set(_aerion_asio_common "")

    foreach (_cand IN LISTS _aerion_asio_explicit_dirs)
        if (_cand AND EXISTS "${_cand}/common/iasiodrv.h")
            set(_aerion_asio_common "${_cand}/common")
            break()
        endif()
    endforeach()

    if (NOT _aerion_asio_common)
        foreach (_root IN LISTS _aerion_asio_search_roots)
            if (EXISTS "${_root}")
                file(GLOB_RECURSE _aerion_asio_hits LIST_DIRECTORIES FALSE
                     "${_root}/*/common/iasiodrv.h"
                     "${_root}/*/*/common/iasiodrv.h"
                     "${_root}/*/*/*/common/iasiodrv.h")
                if (_aerion_asio_hits)
                    list(GET _aerion_asio_hits 0 _aerion_asio_hit)
                    get_filename_component(_aerion_asio_common "${_aerion_asio_hit}" DIRECTORY)
                    break()
                endif()
            endif()
        endforeach()
    endif()

    if (_aerion_asio_common)
        # Gate the SDK include + JUCE_ASIO macro per build configuration. With
        # AERION_ENABLE_ASIO=AUTO (the default) the macro is enabled for ALL
        # configs, including Release - the SDK is GPLv3 so this is fine for our
        # GPL-licensed binaries. DEBUG_ONLY restores the previous gating.
        if (AERION_ENABLE_ASIO STREQUAL "DEBUG_ONLY")
            set(_aerion_asio_cfg_match "$<CONFIG:Debug>")
            message(STATUS "Aerion DAW: ASIO SDK found at ${_aerion_asio_common} - "
                           "enabling JUCE_ASIO for Debug builds only "
                           "(AERION_ENABLE_ASIO=DEBUG_ONLY).")
        else()
            set(_aerion_asio_cfg_match "1")
            message(STATUS "Aerion DAW: ASIO SDK found at ${_aerion_asio_common} - "
                           "enabling JUCE_ASIO for ALL configurations (Debug + Release). "
                           "Steinberg ASIO SDK is bundled under GPLv3 and the official "
                           "ASIO-compatible mark on splash (corner) + full notice in About box.")
        endif()

        target_compile_definitions(AerionDaw PRIVATE
            $<${_aerion_asio_cfg_match}:JUCE_ASIO=1>)
        target_include_directories(AerionDaw PRIVATE
            $<${_aerion_asio_cfg_match}:${_aerion_asio_common}>)
    else()
        message(STATUS "Aerion DAW: ASIO SDK not found - building without ASIO backend. "
                       "Drop the Steinberg ASIO SDK at AerionDawCpp/External/asiosdk or set "
                       "AERION_ASIO_SDK_DIR / ASIO_SDK_DIR to enable ASIO support.")
    endif()
elseif (WIN32)
    message(STATUS "Aerion DAW: AERION_ENABLE_ASIO=NEVER - ASIO backend disabled for all configurations.")
endif()

# ---- WinRT MIDI (Windows 10+) -------------------------------------------------
# Enables the modern Windows MIDI stack (Bluetooth-LE MIDI, hot-plug USB MIDI,
# multi-client). Requires the Windows 10/11 SDK, which ships with Visual Studio.
# Disabled by default in JUCE; we turn it on for Windows builds and let it
# silently no-op at runtime if the OS is too old.
if (WIN32)
    target_compile_definitions(AerionDaw PRIVATE JUCE_USE_WINRT_MIDI=1)
endif()

# ---- JACK (cross-platform pro-audio bus, opt-in) ------------------------------
# Used by many Linux producers and a subset of macOS users (Reaper, Ardour,
# Bitwig). Auto-detected: if the JACK headers + library are visible, we enable
# JUCE_JACK=1. On Windows JACK uses JackRouter; we additionally accept a header
# path via JACK_INCLUDE_DIR / JACK_LIBRARY for non-standard installs.
if (NOT WIN32)
    find_path(JACK_INCLUDE_DIR NAMES jack/jack.h
              HINTS /usr/include /usr/local/include /opt/homebrew/include)
    find_library(JACK_LIBRARY NAMES jack
                 HINTS /usr/lib /usr/local/lib /opt/homebrew/lib)
    if (JACK_INCLUDE_DIR AND JACK_LIBRARY)
        message(STATUS "Aerion DAW: JACK detected (${JACK_LIBRARY}) - enabling JUCE_JACK")
        target_compile_definitions(AerionDaw PRIVATE JUCE_JACK=1)
        target_include_directories(AerionDaw PRIVATE "${JACK_INCLUDE_DIR}")
        # JUCE loads libjack at runtime via dlopen, so we don't need to link it.
    else()
        message(STATUS "Aerion DAW: JACK headers not found - skipping JACK backend "
                       "(install jackd2/dev or set JACK_INCLUDE_DIR + JACK_LIBRARY).")
    endif()
endif()

# --- Tests ----------------------------------------------------------------------
# Opt-in smoke-test target (Milestone 5). Off by default so local app builds and
# CPack packaging are unaffected; CI configures with -DAERION_BUILD_TESTS=ON.
# ProjectData.cpp references tracktion::Edit, so the test target links the same
# engine modules as the app and shares the FetchContent build tree.
option(AERION_BUILD_TESTS "Build the AerionTests smoke-test console app" OFF)

if (AERION_BUILD_TESTS)
    enable_testing()

    juce_add_console_app(AerionTests PRODUCT_NAME "AerionTests")
    juce_generate_juce_header(AerionTests)

    target_sources(AerionTests PRIVATE
        Source/Tests/TestsMain.cpp
        Source/Tests/AudioEngineTests.cpp
        Source/Tests/GlobalKeysTests.cpp
        Source/UI/GlobalKeys.h
        Source/UI/GlobalKeys.cpp
        Source/UI/KeyboardPlaying.cpp
        Source/UI/ThemeTypefaces.cpp
        Source/Tests/PluginFaultTests.cpp
        Source/Tests/ScoreTests.cpp
        Source/Tests/TechniqueTests.cpp
        Source/Tests/SongTests.cpp
        Source/Tests/ScoreFileTests.cpp
        Source/Tests/PracticeTests.cpp
        Source/Tests/CrashReporterTests.cpp
        Source/Tests/UpdateTests.cpp
        Source/Updates/UpdateChecker.h
        Source/Updates/UpdateChecker.cpp
        Source/CrashReporter.h
        Source/CrashReporter.cpp
        Source/ScannerProcesses.h
        Source/ScannerProcesses.cpp
        Source/ProcessExit.cpp
        Source/Actions/ActionRegistry.cpp
        Source/Actions/Macros.cpp
        Source/Workspace/LayoutModel.cpp
    Source/Workspace/Profile.cpp
    Source/Score/Notation.cpp
    Source/Score/Technique.cpp
    Source/Score/Form.cpp
    Source/Score/ChordShapes.cpp
    Source/Score/Performance.cpp
    Source/Score/GuitarPro.cpp
    Source/Score/GuitarPro7.cpp
    Source/Score/GuitarProImport.cpp
    Source/Score/MusicXml.cpp
    Source/Score/AsciiTab.cpp
    Source/Score/MidiExport.cpp
    Source/Score/PdfPages.cpp
    Source/Devices/Device.cpp
    Source/Devices/Capture.cpp
    Source/Devices/DeviceEditor.cpp
    Source/Devices/Help.cpp
    Source/Devices/Mastering.cpp
    Source/Devices/Riffs.cpp
    Source/Devices/UserPresets.cpp
        Source/ProjectData.h
        Source/ProjectData.cpp
        Source/AudioEngine.h
        Source/AudioEngine.cpp
        Source/Audio/LoudnessMeter.h
        Source/Audio/LoudnessMeter.cpp
        Source/Audio/OutputAnalysers.h
        Source/Audio/OutputAnalysers.cpp
        Source/Tests/LoudnessTests.cpp
        Source/Tests/OutputAnalyserTests.cpp
        Source/PluginFaultGuard.h
        Source/BridgedPluginWatch.h
        Source/PluginFaultGuard.cpp
        Source/Export/MixdownExportJob.h
        Source/Export/MixdownExportJob.cpp
        Source/Keymap.h
        Source/AI/Job.h
        Source/AI/OnnxRuntime.h
        Source/AI/OnnxRuntime.cpp
        Source/AI/InferenceService.h
        Source/AI/InferenceService.cpp
        Source/AI/ModelRegistry.h
        Source/AI/ModelRegistry.cpp
        Source/AI/AudioAnalysis.h
        Source/AI/AudioAnalysis.cpp
        Source/AI/AnalysisCache.h
        Source/AI/AnalysisCache.cpp
        Source/AI/ClipAnalysis.h
        Source/AI/ClipAnalysis.cpp
        Source/AI/BasicPitch.h
        Source/AI/BasicPitch.cpp
        Source/AI/ClipToMidi.h
        Source/AI/ClipToMidi.cpp
        Source/AI/StemSeparator.h
        Source/AI/StemSeparator.cpp
        Source/AI/ClipStems.h
        Source/AI/ClipStems.cpp
        Source/AI/SongBreakdown.h
        Source/AI/SongBreakdown.cpp
        Source/AI/PitchTracker.cpp
        Source/AI/ClipPitch.cpp
        Source/Updates/Downloader.h
        Source/Updates/Downloader.cpp
        Source/Tests/LocalAITests.cpp
        Source/Tests/AssistantTests.cpp
        Source/Assistant/AssistantTools.cpp
        Source/Assistant/MixMeasurement.cpp
        Source/Assistant/PluginStates.cpp
        Source/Assistant/PluginWindowUse.cpp
        Source/Assistant/KeyStore.cpp
        Source/Assistant/Conversation.cpp
        Source/Assistant/Assistant.cpp
        Source/Assistant/ChatStore.cpp
        Source/Tests/AudioAnalysisTests.cpp
        Source/Tests/ConvertToMidiTests.cpp
        Source/Tests/StemSeparationTests.cpp
        Source/Tests/SongBreakdownTests.cpp
        Source/Tests/ChordDetectionTests.cpp
        Source/Tests/ScaleTests.cpp
        Source/Tests/PitchTests.cpp
        Source/Tests/AutoSaveTests.cpp
        Source/Tests/MacroTests.cpp
        Source/Tests/MetronomeBusTests.cpp
        Source/Tests/ProcessExitTests.cpp
        Source/Tests/ActionTests.cpp
        Source/Tests/LayoutTests.cpp
        Source/Tests/DeviceTests.cpp
        Source/Tests/MessagePump.cpp
        Source/Tests/MidiImportTests.cpp
        Source/Tests/TimecodeTests.cpp
    )
    aerion_use_local_ai(AerionTests TRUE)

    # AudioEngine.cpp hosts VST3 the same way the app does; without this the
    # format manager is empty and engine construction differs from the real app.
    target_compile_definitions(AerionTests PRIVATE
        JUCE_PLUGINHOST_VST3=1
        AERION_SOUNDS_DIR="${AERION_SOUNDS_DIR}"
        $<$<PLATFORM_ID:Darwin>:JUCE_PLUGINHOST_AU=1>
    )

    # The plugin tests keep many plugins, with their display buffers, on the stack.
if(MSVC)
    target_link_options(AerionTests PRIVATE /STACK:16777216)
endif()

target_link_libraries(AerionTests PRIVATE
        juce::juce_core
        juce::juce_data_structures
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_cryptography
        tracktion_core
        tracktion_graph
        tracktion_engine
        AerionDawResources
    )

    target_compile_features(AerionTests PRIVATE cxx_std_20)

    add_test(NAME AerionSmokeTests COMMAND AerionTests)
    set_tests_properties(AerionSmokeTests PROPERTIES TIMEOUT 2700)   # a stuck test ends CI instead of holding it for hours

    # --- Headless paint benchmark ----------------------------------------------
    # Renders the real Timeline offscreen so paint cost is measurable without a
    # display. Deliberately NOT registered with add_test: timings are machine
    # dependent, so this is a tool you run and read, not a pass/fail gate.
    #
    #   .\build\AerionBench_artefacts\Release\AerionBench.exe --tracks=32 --clips=20
    juce_add_console_app(AerionBench PRODUCT_NAME "AerionBench")
    juce_generate_juce_header(AerionBench)

    target_sources(AerionBench PRIVATE
        Source/Tests/PaintBenchmark.cpp
        Source/Views/ScoreEditor.cpp
        Source/Views/ScoreTechniques.cpp
        Source/Views/ScorePedal.cpp
        Source/Views/ScoreSong.cpp
        Source/Views/ScoreFiles.cpp
        Source/Views/ScorePractice.cpp
        Source/Tests/KeyGrabCheck.cpp
        Source/UI/GlobalKeys.cpp
        Source/Tests/MessagePump.cpp
        Source/Assistant/AssistantTools.cpp
        Source/Assistant/MixMeasurement.cpp
        Source/Assistant/PluginStates.cpp
        Source/Assistant/PluginWindowUse.cpp
        Source/Assistant/KeyStore.cpp
        Source/Assistant/Conversation.cpp
        Source/Assistant/Assistant.cpp
        Source/Assistant/ChatStore.cpp
        Source/Tests/AudioBenchmark.cpp
        Source/Tests/BenchBaseline.h
        Source/ProjectData.cpp
        Source/AudioEngine.cpp
        Source/Audio/LoudnessMeter.cpp
        Source/Audio/OutputAnalysers.cpp
        Source/ScannerProcesses.cpp
        Source/ProcessExit.cpp
        Source/Actions/ActionRegistry.cpp
        Source/Actions/Macros.cpp
        Source/AI/AudioAnalysis.cpp
        Source/Workspace/LayoutModel.cpp
    Source/Workspace/Profile.cpp
    Source/Score/Notation.cpp
    Source/Score/Technique.cpp
    Source/Score/Form.cpp
    Source/Score/ChordShapes.cpp
    Source/Score/Performance.cpp
    Source/Score/GuitarPro.cpp
    Source/Score/GuitarPro7.cpp
    Source/Score/GuitarProImport.cpp
    Source/Score/MusicXml.cpp
    Source/Score/AsciiTab.cpp
    Source/Score/MidiExport.cpp
    Source/Score/PdfPages.cpp
    Source/Devices/Device.cpp
    Source/Devices/Capture.cpp
    Source/Devices/DeviceEditor.cpp
    Source/Devices/Help.cpp
    Source/Devices/Mastering.cpp
    Source/Devices/Riffs.cpp
    Source/Devices/UserPresets.cpp
        Source/Updates/UpdateChecker.cpp
        Source/Updates/Downloader.cpp
        Source/AI/OnnxRuntime.cpp
        Source/AI/ModelRegistry.cpp
        Source/AI/InferenceService.cpp
        Source/AI/AnalysisCache.cpp
        Source/AI/BasicPitch.cpp
        Source/AI/ClipToMidi.cpp
        Source/AI/StemSeparator.cpp
        Source/AI/ClipStems.cpp
        Source/AI/SongBreakdown.cpp
        Source/AI/AudioAnalysis.cpp
        Source/AI/ClipAnalysis.cpp
        Source/AI/PitchTracker.cpp
        Source/AI/ClipPitch.cpp
        Source/PluginFaultGuard.cpp
        Source/GoogleDriveClient.cpp
        Source/AerionTooltipWindow.cpp
        Source/Export/MixdownExportJob.cpp
        Source/UI/WindowFrame.cpp
        Source/Tests/TitleBarCheck.cpp
        Source/UI/ThemeTypefaces.cpp
    )

    target_link_libraries(AerionBench PRIVATE
        juce::juce_core
        juce::juce_data_structures
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_cryptography
        tracktion_core
        tracktion_graph
        tracktion_engine
        AerionDawResources
    )

    target_compile_features(AerionBench PRIVATE cxx_std_20)
    aerion_use_local_ai(AerionBench FALSE)

    target_compile_definitions(AerionBench PRIVATE
        JUCE_PLUGINHOST_VST3=1
        AERION_SOUNDS_DIR="${AERION_SOUNDS_DIR}"
        $<$<PLATFORM_ID:Darwin>:JUCE_PLUGINHOST_AU=1>
    )

    if (AERION_ENABLE_PROFILING)
        target_compile_definitions(AerionBench PRIVATE AERION_ENABLE_PROFILING=1)
    endif()

    # --- Stem Separation spike (Milestone 7, A0) ----------------------------------
    # Separates a WAV with HTDemucs through Aerion's own STFT and ONNX Runtime and
    # prints time, memory and accuracy. A tool to run and read, not a test.
    #
    #   .\build\AerionStemSpike_artefacts\Release\AerionStemSpike.exe --model htdemucs.onnx --in song.wav --out stems
    if (AERION_ENABLE_LOCAL_AI)
        juce_add_console_app(AerionStemSpike PRODUCT_NAME "AerionStemSpike")
        juce_generate_juce_header(AerionStemSpike)
        target_sources(AerionStemSpike PRIVATE
            Source/Tests/StemSpike.cpp
            Source/AI/StemSeparator.cpp
            Source/AI/OnnxRuntime.cpp
        )
        target_link_libraries(AerionStemSpike PRIVATE
            juce::juce_core
            juce::juce_events
            juce::juce_audio_basics
            juce::juce_audio_formats
            juce::juce_dsp
        )
        target_compile_features(AerionStemSpike PRIVATE cxx_std_20)
        target_compile_definitions(AerionStemSpike PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
        aerion_use_local_ai(AerionStemSpike TRUE)
    endif()
endif()

# --- Pitch and time rendering spike (Milestone 8, step 2) --------------------------
# Compares SoundTouch, Rubber Band and Aerion's own renderer, and writes a blind
# listening set. A tool to run and read, not a test. Off by default: Rubber Band
# (GPL v2 or later) is only downloaded for it and is not part of Aerion.
option(AERION_BUILD_PITCH_SPIKE "Build the AerionPitchSpike comparison tool" OFF)

if (AERION_BUILD_PITCH_SPIKE)
    FetchContent_Declare(
        rubberband
        GIT_REPOSITORY https://github.com/breakfastquay/rubberband.git
        GIT_TAG        1d95888bec3ae0a17c0c4af791810d5a63f6bc35   # v4.0.0
    )
    FetchContent_MakeAvailable(rubberband)   # no CMakeLists.txt of its own: download only

    set(_aerion_soundtouch "${tracktion_engine_SOURCE_DIR}/modules/tracktion_engine/3rd_party/soundtouch")
    file(GLOB _aerion_soundtouch_sources "${_aerion_soundtouch}/source/SoundTouch/*.cpp")

    juce_add_console_app(AerionPitchSpike PRODUCT_NAME "AerionPitchSpike")
    juce_generate_juce_header(AerionPitchSpike)
    target_sources(AerionPitchSpike PRIVATE
        Source/Tests/PitchSpike.cpp
        "${rubberband_SOURCE_DIR}/single/RubberBandSingle.cpp"
        ${_aerion_soundtouch_sources}
    )
    target_include_directories(AerionPitchSpike PRIVATE "${rubberband_SOURCE_DIR}" "${_aerion_soundtouch}/include")
    target_link_libraries(AerionPitchSpike PRIVATE
        juce::juce_core
        juce::juce_audio_basics
        juce::juce_audio_formats
        juce::juce_dsp
    )
    if (APPLE)
        target_link_libraries(AerionPitchSpike PRIVATE "-framework Accelerate")
    endif()
    target_compile_features(AerionPitchSpike PRIVATE cxx_std_20)
    target_compile_options(AerionPitchSpike PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/fp:fast,-ffast-math>)
    target_compile_definitions(AerionPitchSpike PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 _USE_MATH_DEFINES NOMINMAX)
endif()

# --- Amp captures ------------------------------------------------------------------
# Neural Amp Modeler Core (MIT, Steven Atkinson), with Eigen (MPL 2) and JSON for
# Modern C++ (MIT): plays .nam files in the Aetheris Suite's guitar amp. An object
# library, because its model types sign themselves up when the program starts and
# a linker leaves unused files of a static library out.
FetchContent_Declare(
    nam_core
    GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git
    GIT_TAG        c52bc01c510fefeb466b674a6f4441719f690177   # v0.6.2
    GIT_SUBMODULES Dependencies/eigen
    SOURCE_SUBDIR  none   # its CMakeLists.txt builds tools: only the files are wanted
)
FetchContent_MakeAvailable(nam_core)
file(GLOB_RECURSE _aerion_nam_sources "${nam_core_SOURCE_DIR}/NAM/*.cpp")
add_library(AerionNam OBJECT ${_aerion_nam_sources})
set_target_properties(AerionNam PROPERTIES POSITION_INDEPENDENT_CODE ON)   # it goes into the VST3 plugins
target_compile_features(AerionNam PUBLIC cxx_std_20)
# Hidden, or macOS shares NAM's list of model types between Aerion and every suite plugin
# in the process: the second to load signs its types up again, and NAM ends the host.
set_target_properties(AerionNam PROPERTIES VISIBILITY_INLINES_HIDDEN ON CXX_VISIBILITY_PRESET hidden)
target_include_directories(AerionNam SYSTEM PUBLIC "${nam_core_SOURCE_DIR}" "${nam_core_SOURCE_DIR}/NAM" "${nam_core_SOURCE_DIR}/Dependencies/eigen" "${nam_core_SOURCE_DIR}/Dependencies/nlohmann")
target_compile_definitions(AerionNam PUBLIC NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST NOMINMAX EIGEN_MPL2_ONLY)
target_compile_options(AerionNam PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/w /bigobj $<$<CONFIG:Release>:/O2>> $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-w $<$<CONFIG:Release>:-O3>>)
set(_aerion_capture_json "${CMAKE_CURRENT_SOURCE_DIR}/Source/Devices/CaptureJson.h")
if (MSVC)
    target_compile_options(AerionNam PRIVATE "/FI${_aerion_capture_json}")
else()
    target_compile_options(AerionNam PRIVATE "SHELL:-include \"${_aerion_capture_json}\"")
endif()
foreach (_aerion_target AerionDaw AerionTests AerionBench)
    if (TARGET ${_aerion_target})
        target_link_libraries(${_aerion_target} PRIVATE AerionNam)
    endif()
endforeach()
if (TARGET AerionTests)
    target_compile_definitions(AerionTests PRIVATE AERION_NAM_EXAMPLES="${nam_core_SOURCE_DIR}/example_models")
endif()

# --- Pictures of the Aetheris Suite -------------------------------------------------
# Renders Resources/Suite (Tools/SuiteArt). Only needed when the pictures change.
option(AERION_BUILD_SUITE_ART "Build the AerionSuiteArt picture renderer" OFF)

if (AERION_BUILD_SUITE_ART)
    juce_add_console_app(AerionSuiteArt PRODUCT_NAME "AerionSuiteArt")
    target_sources(AerionSuiteArt PRIVATE Tools/SuiteArt/SuiteArt.cpp)
    target_link_libraries(AerionSuiteArt PRIVATE juce::juce_core juce::juce_events juce::juce_graphics juce::juce_gui_basics)
    target_compile_features(AerionSuiteArt PRIVATE cxx_std_20)
    target_compile_options(AerionSuiteArt PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/fp:fast /arch:AVX2>)
    target_compile_definitions(AerionSuiteArt PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 NOMINMAX
        AERION_SUITE_PICTURES="${CMAKE_CURRENT_SOURCE_DIR}/Resources/Suite")
endif()

# Linked as a file: Source/Devices/Art.h declares the one function it needs.
foreach (_aerion_target AerionDaw AerionTests AerionBench)
    if (TARGET ${_aerion_target})
        add_dependencies(${_aerion_target} AerionSuitePictures)
        target_link_libraries(${_aerion_target} PRIVATE "$<TARGET_FILE:AerionSuitePictures>")
    endif()
endforeach()

include(CMake/AetherisPlugins.cmake)

# --- Packaging ----------------------------------------------------------------
# Shared CPack metadata for both NSIS (Windows) and DragNDrop (macOS). The
# version is AERION_PACKAGE_VERSION, set at the top of this file.

# The update check compares GitHub's releases with the exact tag this build was
# packaged from, and the About dialog and crash reports show the same version
# (Source/Updates/UpdateChecker.cpp).
target_compile_definitions(AerionDaw PRIVATE AERION_BUILD_VERSION="${AERION_PACKAGE_VERSION}")
foreach (_aerion_target AerionTests AerionBench)
    if (TARGET ${_aerion_target})
        target_compile_definitions(${_aerion_target} PRIVATE AERION_BUILD_VERSION="${AERION_PACKAGE_VERSION}")
    endif()
endforeach()

set(CPACK_PACKAGE_NAME             "Aerion DAW")
set(CPACK_PACKAGE_VENDOR           "Aethos Studio Ltd.")
set(CPACK_PACKAGE_VERSION          "${AERION_PACKAGE_VERSION}")
set(CPACK_PACKAGE_VERSION_MAJOR    "${PROJECT_VERSION_MAJOR}")
set(CPACK_PACKAGE_VERSION_MINOR    "${PROJECT_VERSION_MINOR}")
set(CPACK_PACKAGE_VERSION_PATCH    "${PROJECT_VERSION_PATCH}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Aerion DAW ${AERION_RELEASE_STAGE} (v${AERION_PACKAGE_VERSION})")
set(CPACK_PACKAGE_INSTALL_DIRECTORY   "Aerion DAW")
if (APPLE)
    set(AERION_PACKAGE_PLATFORM "macOS")
else()
    set(AERION_PACKAGE_PLATFORM "${CMAKE_SYSTEM_NAME}")
endif()
set(CPACK_PACKAGE_FILE_NAME           "AerionDAW-${AERION_PACKAGE_VERSION}-${AERION_PACKAGE_PLATFORM}")
set(CPACK_PACKAGE_HOMEPAGE_URL        "https://aethos.studio")

# Whitelist only the AerionDaw sub-project for the installer payload. By
# default CPack runs install() rules for every CMake project under the build
# tree, which would drag in juceaide.exe, the full JUCE + Tracktion module
# headers, and a lot of test source. Restricting CPACK_INSTALL_CMAKE_PROJECTS
# to "AerionDaw / ALL / /" handles most of that; the pre-build script below
# scrubs anything that still slips through (the FetchContent sub-projects
# attach their install() rules to the parent build tree, so they bypass the
# whitelist).
set(CPACK_INSTALL_CMAKE_PROJECTS
    "${CMAKE_BINARY_DIR}" "AerionDaw" "ALL" "/")
set(CPACK_PRE_BUILD_SCRIPTS
    "${CMAKE_CURRENT_SOURCE_DIR}/CMake/CPackPruneStaging.cmake")

if (WIN32)
    # JUCE wires the AerionDaw target's output to
    # <build>/AerionDaw_artefacts/<CFG>/Aerion DAW.exe via OUTPUT_NAME, so a
    # vanilla install(TARGETS) rule lands the .exe at the install root. CPack
    # then picks it up for the NSIS payload.
    #
    # JUCE marks the generated icon.ico as a RESOURCE of the target. On Windows
    # it is already compiled into the .exe, so clear the property: otherwise
    # install(TARGETS) warns that RESOURCE files have no RESOURCE DESTINATION.
    set_target_properties(AerionDaw PROPERTIES RESOURCE "")
    install(TARGETS AerionDaw RUNTIME DESTINATION . COMPONENT core)
    if (AERION_ENABLE_LOCAL_AI)
        install(FILES ${AERION_ORT_RUNTIME_FILES} DESTINATION . COMPONENT local_ai)
    endif()

    # Bundle only the small VC++ runtime DLLs (msvcp140.dll, vcruntime140.dll
    # etc.) that ship with the VC++ redistributable - users without it will
    # otherwise see a missing-DLL error on first launch. We deliberately do NOT
    # ship the UCRT (api-ms-win-*.dll) since those are guaranteed to be present
    # on Windows 10+ and adding them ~doubles the installer size.
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ".")
    set(CMAKE_INSTALL_UCRT_LIBRARIES FALSE)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT core)
    include(InstallRequiredSystemLibraries)

    set(CPACK_GENERATOR "NSIS")
    set(CPACK_NSIS_DISPLAY_NAME       "Aerion DAW")
    set(CPACK_NSIS_PACKAGE_NAME       "Aerion DAW")
    set(CPACK_NSIS_URL_INFO_ABOUT     "https://aethos.studio")
    set(CPACK_NSIS_HELP_LINK          "https://aethos.studio")
    set(CPACK_NSIS_CONTACT            "support@aethos.studio")
    set(CPACK_NSIS_MODIFY_PATH        ON)
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)

    # Wait for a running Aerion to close before replacing or deleting its
    # files; the in-app updater starts the installer while Aerion shuts down.
    # NSIS's !include does not find a path with forward slashes. CPack reads its
    # config back as CMake code, so each backslash is doubled here, and it drops
    # escaped double quotes, so the path is in single quotes.
    set(_aerion_wait_nsh "${CMAKE_CURRENT_SOURCE_DIR}/Packaging/Windows/WaitForAerionToClose.nsh")
    string(REPLACE "/" "\\\\" _aerion_wait_nsh "${_aerion_wait_nsh}")
    set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS  "!include '${_aerion_wait_nsh}'\n  !insertmacro AERION_REMOVE_SUITE")

    # Updates started by Aerion run the installer silently (/S) and may ask it
    # to keep the desktop shortcut (/DESKTOP) and to open Aerion again
    # (/RELAUNCH); see AerionUpdate.nsh. Its functions go at the top level of
    # the script, the calls into the install section. AerionInstaller.nsh brings
    # it in with Aerion's look (AerionLook.nsh: colours, words, the Open box)
    # and the components (AerionComponents.nsh). It goes in the icon's slot:
    # with components CPack replaces CPACK_NSIS_DEFINES with its own, and the
    # icon code is the next place at the top level, before the pages.
    set(_aerion_installer_nsh "${CMAKE_CURRENT_SOURCE_DIR}/Packaging/Windows/AerionInstaller.nsh")
    string(REPLACE "/" "\\\\" _aerion_installer_nsh "${_aerion_installer_nsh}")
    set(CPACK_NSIS_INSTALLER_MUI_ICON_CODE "!include '${_aerion_installer_nsh}'")
    # The artwork from make_installer_art.py, and Aerion's name where NSIS puts its own.
    set(_aerion_art "${CMAKE_CURRENT_SOURCE_DIR}/Packaging/Windows")
    string(REPLACE "/" "\\\\" _aerion_art "${_aerion_art}")
    set(CPACK_NSIS_MUI_WELCOMEFINISHPAGE_BITMAP   "${_aerion_art}\\\\InstallerWelcome.bmp")
    set(CPACK_NSIS_MUI_UNWELCOMEFINISHPAGE_BITMAP "${_aerion_art}\\\\InstallerWelcome.bmp")
    set(CPACK_NSIS_MUI_HEADERIMAGE                "${_aerion_art}\\\\InstallerHeader.bmp")
    set(CPACK_NSIS_MUI_FINISHPAGE_RUN             "Aerion DAW.exe")
    set(CPACK_NSIS_BRANDING_TEXT                  "Aerion DAW - Aethos Studio")
    # The licence page shows Aerion's licence (GPLv3), not CPack's placeholder.
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE")
    set(CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS "!include '${_aerion_wait_nsh}'\n  Call AerionReadUpdateOptions")
    set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS "Call AerionInstallSuite\n  Call AerionRememberComponents\n  Call AerionRelaunchIfAsked")

    # Start-menu + desktop shortcuts pointing at the installed exe.
    set(CPACK_NSIS_EXECUTABLES_DIRECTORY ".")
    set(CPACK_NSIS_MENU_LINKS         "Aerion DAW.exe" "Aerion DAW")
    set(CPACK_PACKAGE_EXECUTABLES     "Aerion DAW" "Aerion DAW")
    set(CPACK_CREATE_DESKTOP_LINKS    "Aerion DAW")

    # Installer + uninstaller icon: AerionInstaller.nsh defines them (see above).
    set(CPACK_NSIS_INSTALLED_ICON_NAME "Aerion DAW.exe")

    # What the installer offers. Refract (local AI) and the VST3 versions of the
    # Aetheris Suite are opt-in: unticked unless this computer chose them before
    # (AerionComponents.nsh remembers the choices across updates). Only these
    # components are packaged, so nothing else a sub-project installs reaches
    # the installer.
    set(CPACK_COMPONENTS_ALL core local_ai)
    if (AERION_BUILD_SUITE_PLUGINS)
        # Installed next to Aerion, then moved to Windows' VST3 folder by
        # AerionInstallSuite, which also tells the plugins where the sounds are.
        list(APPEND CPACK_COMPONENTS_ALL plugins_aetheris)
        install(DIRECTORY "${AETHERIS_FOLDER}" DESTINATION . COMPONENT plugins_aetheris PATTERN "Sounds.txt" EXCLUDE)
    endif()
    # Every page in Theme's colours (AerionLook.nsh): CPack's own NSIS template,
    # copied with AERION_DARK_PAGE before each page so a function themes the
    # page as it is shown. CPack looks for templates in CPACK_MODULE_PATH first.
    set(_aerion_nsis_stock "${CMAKE_ROOT}/Modules/Internal/CPack/NSIS.template.in")
    file(READ "${_aerion_nsis_stock}" _aerion_nsis)
    string(REGEX REPLACE "\n([ \t]*)!insertmacro MUI_PAGE_" "\n\\1!insertmacro AERION_DARK_PAGE\n\\1!insertmacro MUI_PAGE_" _aerion_nsis "${_aerion_nsis}")
    string(REGEX REPLACE "\n([ \t]*)!insertmacro MUI_UNPAGE_" "\n\\1!insertmacro AERION_DARK_UNPAGE\n\\1!insertmacro MUI_UNPAGE_" _aerion_nsis "${_aerion_nsis}")
    # CPack's own Install Options page (PATH, desktop icon) is not a Modern UI
    # page: it is themed between building and showing it.
    string(REPLACE "!insertmacro MUI_INSTALLOPTIONS_DISPLAY \"NSIS.InstallOptions.ini\""
                   "Push $0\n  !insertmacro MUI_INSTALLOPTIONS_INITDIALOG \"NSIS.InstallOptions.ini\"\n  Pop $0\n  StrCpy $AerionDarkTarget $0\n  Call AerionDarkPage\n  Pop $0\n  !insertmacro MUI_INSTALLOPTIONS_SHOW"
                   _aerion_nsis "${_aerion_nsis}")
    string(REPLACE "@CPACK_NSIS_LICENSE_PAGE@" "!insertmacro AERION_DARK_PAGE\n  @CPACK_NSIS_LICENSE_PAGE@" _aerion_nsis "${_aerion_nsis}")
    string(REPLACE "@CPACK_NSIS_PAGE_COMPONENTS@" "!insertmacro AERION_DARK_PAGE\n  @CPACK_NSIS_PAGE_COMPONENTS@" _aerion_nsis "${_aerion_nsis}")
    if(NOT _aerion_nsis MATCHES "AERION_DARK_PAGE\n[ \t]*!insertmacro MUI_PAGE_FINISH")
        message(WARNING "CPack's NSIS template changed: the installer pages keep Windows' colours")
    endif()
    file(WRITE "${CMAKE_BINARY_DIR}/CPackTemplates/NSIS.template.in" "${_aerion_nsis}")
    set(CPACK_MODULE_PATH "${CMAKE_BINARY_DIR}/CPackTemplates" ${CMAKE_MODULE_PATH})
    include(CPack)
    cpack_add_component(core
        DISPLAY_NAME "Aerion DAW"
        DESCRIPTION "The DAW itself. Tempo, key and chord detection are part of it."
        REQUIRED)
    cpack_add_component(local_ai
        DISPLAY_NAME "Refract"   # Aerion's AI tools; AerionComponents.nsh finds the section by this name
        DESCRIPTION "Convert to MIDI, Separate Stems and Break Down Song, which run only on this computer (about 200 MB), and the Refract chat, which goes online with your own API key. Off until you use them. Your audio never leaves this computer."
        DISABLED)
    if (AERION_BUILD_SUITE_PLUGINS)
        cpack_add_component(plugins_aetheris
            DISPLAY_NAME "Aetheris Suite VST3"   # longer names are cut off in the list; AerionComponents.nsh finds the section by this name
            DESCRIPTION "The 23 Aetheris plugins as VST3 plugins, for use in other music programs (about 145 MB). Aerion does not need this: it has them built in."
            DISABLED)
    endif()
endif()

if (NOT WIN32 AND NOT APPLE)
    include(CMake/LinuxPackages.cmake)
endif()

if (APPLE)
    # JUCE produces a "${PRODUCT_NAME}.app" bundle. install(TARGETS ... BUNDLE)
    # is the canonical CMake pattern - CPack's DragNDrop wraps whatever lands at
    # the install root into the .dmg payload.
    install(TARGETS AerionDaw BUNDLE DESTINATION .)
    if (AERION_BUILD_SUITE_PLUGINS)
        install(DIRECTORY "${AETHERIS_FOLDER}" DESTINATION . USE_SOURCE_PERMISSIONS PATTERN "Sounds.txt" EXCLUDE)
        install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/Packaging/macOS/Aetheris Suite - Read Me.txt" DESTINATION .)
    endif()

    set(CPACK_GENERATOR "DragNDrop")
    set(CPACK_DMG_VOLUME_NAME "Aerion DAW ${AERION_PACKAGE_VERSION}")

    include(CPack)
endif()

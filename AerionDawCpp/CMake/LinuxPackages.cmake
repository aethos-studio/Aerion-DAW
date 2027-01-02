# The .deb (Ubuntu, Debian) and .rpm (Fedora) packages. cpack -G DEB, cpack -G RPM.
#
#   aerion-daw           /opt/aerion-daw, a menu entry, an icon and the command aerion-daw
#   aetheris-suite-vst3  /usr/lib/vst3/Aetheris Suite, for other music programs. It takes
#                        its recorded sounds from Aerion's folder (Shared.cpp).
include(GNUInstallDirs)

install(PROGRAMS "$<TARGET_FILE:AerionDaw>" DESTINATION "${AERION_LINUX_FOLDER}" COMPONENT aerion)
if (AERION_ENABLE_LOCAL_AI)
    install(PROGRAMS ${AERION_ORT_RUNTIME_FILES} DESTINATION "${AERION_LINUX_FOLDER}" COMPONENT aerion RENAME "libonnxruntime.so")
endif()

file(WRITE "${CMAKE_BINARY_DIR}/linux/aerion-daw" "#!/bin/sh\nexec \"/${AERION_LINUX_FOLDER}/Aerion DAW\" \"$@\"\n")
install(PROGRAMS "${CMAKE_BINARY_DIR}/linux/aerion-daw" DESTINATION "usr/bin" COMPONENT aerion)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/Packaging/Linux/aerion-daw.desktop" DESTINATION "usr/share/applications" COMPONENT aerion)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/Resources/aerion_logo.svg" DESTINATION "usr/share/icons/hicolor/scalable/apps" COMPONENT aerion RENAME "aerion-daw.svg")

# What software centres show about Aerion.
string(REPLACE "-" "~" AERION_METAINFO_VERSION "${AERION_PACKAGE_VERSION}")
string(TIMESTAMP AERION_METAINFO_DATE "%Y-%m-%d" UTC)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/Packaging/Linux/studio.aethos.aerion-daw.metainfo.xml.in"
               "${CMAKE_BINARY_DIR}/linux/studio.aethos.aerion-daw.metainfo.xml" @ONLY)
install(FILES "${CMAKE_BINARY_DIR}/linux/studio.aethos.aerion-daw.metainfo.xml" DESTINATION "usr/share/metainfo" COMPONENT aerion)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/Packaging/Linux/copyright" DESTINATION "usr/share/doc/aerion-daw" COMPONENT aerion)

# Updates from inside Aerion: what installs them, and what the password window says.
install(PROGRAMS "${CMAKE_CURRENT_SOURCE_DIR}/Packaging/Linux/install-update" DESTINATION "${AERION_LINUX_FOLDER}" COMPONENT aerion)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/Packaging/Linux/studio.aethos.aerion-daw.policy" DESTINATION "usr/share/polkit-1/actions" COMPONENT aerion)

if (AERION_BUILD_SUITE_PLUGINS)
    install(DIRECTORY "${AETHERIS_FOLDER}" DESTINATION "usr/lib/vst3" COMPONENT suite USE_SOURCE_PERMISSIONS PATTERN "Sounds.txt" EXCLUDE)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/Packaging/Linux/copyright" DESTINATION "usr/share/doc/aetheris-suite-vst3" COMPONENT suite)
endif()

set(CPACK_GENERATOR "DEB;RPM")
# Paths in install() are relative: with absolute ones CPack puts all components into one package.
set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};AerionDaw;ALL;/")
set(CPACK_COMPONENTS_ALL aerion)
if (AERION_BUILD_SUITE_PLUGINS)
    list(APPEND CPACK_COMPONENTS_ALL suite)
endif()
set(CPACK_COMPONENTS_GROUPING ONE_PER_GROUP)
set(CPACK_DEB_COMPONENT_INSTALL ON)
set(CPACK_RPM_COMPONENT_INSTALL ON)
set(CPACK_PACKAGING_INSTALL_PREFIX "/")
set(CPACK_STRIP_FILES ON)

# 0.8.0-alpha.2 comes before 0.8.0: both package systems write that with a tilde.
string(REPLACE "-" "~" _version "${AERION_PACKAGE_VERSION}")
set(CPACK_DEBIAN_PACKAGE_VERSION "${_version}")
set(CPACK_RPM_PACKAGE_VERSION "${_version}")

# What the packages say about themselves. Each has its own summary, so the one
# for all installers must be empty: CPack would put it in front of these.
unset(CPACK_PACKAGE_DESCRIPTION_SUMMARY)
set(_aerion_summary "Record, edit and mix music")
set(_aerion_description
"Aerion is a free, open-source music studio for writing, recording, mixing and
finishing whole songs. Projects are single files on your own computer, and
there is no account to make.

It records audio and MIDI, and has a Timeline, a Piano Roll, a Mixer and
automation. Its Score shows notes and tablature, and opens Guitar Pro and
MusicXML files. The Aetheris Suite adds 24 instruments and effects, among them
drums, bass, guitar amps, piano and reverbs. Your own VST3 plugins work too.

Refract, its AI tools, is optional. It turns a recording into notes or splits
a song into stems on your own computer, and has a chat that uses your own API
key.

This is an alpha. You can finish a song with it, but it is young, so keep
backups of your projects.")
set(_suite_summary "Aerion's instruments and effects as VST3 plugins")
set(_suite_description
"The Aetheris Suite is the set of plugins that comes with Aerion DAW, for use in
other music programs: 24 instruments and effects, among them drums, bass,
guitar amps, piano and reverbs.

Aerion itself does not need this package. Install Aerion too to hear the
recorded sounds: the plugins take them from its folder.")
set(CPACK_DEBIAN_AERION_DESCRIPTION "${_aerion_summary}\n${_aerion_description}")
set(CPACK_DEBIAN_SUITE_DESCRIPTION "${_suite_summary}\n${_suite_description}")
set(CPACK_RPM_AERION_PACKAGE_SUMMARY "${_aerion_summary}")
set(CPACK_RPM_AERION_PACKAGE_DESCRIPTION "${_aerion_description}")
set(CPACK_RPM_SUITE_PACKAGE_SUMMARY "${_suite_summary}")
set(CPACK_RPM_SUITE_PACKAGE_DESCRIPTION "${_suite_description}")

set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Aethos Studio Ltd. <https://github.com/aethos-studio/Aerion-DAW/issues>")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_AERION_PACKAGE_NAME "aerion-daw")
set(CPACK_DEBIAN_AERION_FILE_NAME "AerionDAW-${AERION_PACKAGE_VERSION}-Linux-x86_64.deb")
set(CPACK_DEBIAN_AERION_PACKAGE_SECTION "sound")
# Loaded or started only when needed, so not found by looking at the program.
set(CPACK_DEBIAN_AERION_PACKAGE_DEPENDS "libcurl4t64 | libcurl4, libsecret-tools, procps, xdg-utils, pkexec | policykit-1, libx11-6, libxext6, libxrandr2, libxinerama1, libxcursor1, libxrender1")
set(CPACK_DEBIAN_SUITE_PACKAGE_NAME "aetheris-suite-vst3")
set(CPACK_DEBIAN_SUITE_FILE_NAME "AetherisSuite-${AERION_PACKAGE_VERSION}-Linux-x86_64.deb")
set(CPACK_DEBIAN_SUITE_PACKAGE_SECTION "sound")
set(CPACK_DEBIAN_SUITE_PACKAGE_RECOMMENDS "aerion-daw")

set(CPACK_RPM_PACKAGE_LICENSE "GPL-3.0-only")
set(CPACK_RPM_PACKAGE_GROUP "Applications/Multimedia")
set(CPACK_RPM_AERION_PACKAGE_NAME "aerion-daw")
set(CPACK_RPM_AERION_FILE_NAME "AerionDAW-${AERION_PACKAGE_VERSION}-Linux-x86_64.rpm")
set(CPACK_RPM_AERION_PACKAGE_REQUIRES "libcurl.so.4()(64bit), libsecret, procps-ng, xdg-utils, polkit, libX11, libXext, libXrandr, libXinerama, libXcursor, libXrender")
# The ONNX Runtime beside the program is Aerion's own business, not something the system offers.
set(CPACK_RPM_SPEC_MORE_DEFINE "%global __provides_exclude_from ^(/${AERION_LINUX_FOLDER}|/usr/lib/vst3)/.*\n%global __requires_exclude ^libonnxruntime.*\n%global _build_id_links none")
set(CPACK_RPM_SUITE_PACKAGE_NAME "aetheris-suite-vst3")
set(CPACK_RPM_SUITE_FILE_NAME "AetherisSuite-${AERION_PACKAGE_VERSION}-Linux-x86_64.rpm")
set(CPACK_RPM_SUITE_PACKAGE_SUGGESTS "aerion-daw")
set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION /opt /usr/lib/vst3 /usr/share/applications /usr/share/icons /usr/share/icons/hicolor /usr/share/icons/hicolor/scalable /usr/share/icons/hicolor/scalable/apps /usr/share/metainfo /usr/share/doc /usr/share/polkit-1 /usr/share/polkit-1/actions)

include(CPack)

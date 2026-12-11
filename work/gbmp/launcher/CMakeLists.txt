# gbmp_launcher - settings and profile launcher for GBReconnected.exe (Dear ImGui on SDL3 + Direct3D 11).
#
# Standalone project: uses the SDL3 package installed with the SDK and the Dear ImGui, toml++ and
# stb sources from the SDK's thirdparty directory. No other dependencies (Windows SDK libraries and
# the Vulkan headers only).
#
#   cmake -G Ninja -B out -DCMAKE_BUILD_TYPE=Release -DREXSDK_SOURCE_DIR=<rexglue-sdk>
#         -DCMAKE_PREFIX_PATH=<rexglue-sdk>/out/install/win-amd64
# (launcher_build.bat in the repository root does this.)

cmake_minimum_required(VERSION 3.25)
project(gbmp_launcher LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(REXSDK_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../rexglue-sdk" CACHE PATH "rexglue-sdk source tree")
set(THIRD "${REXSDK_SOURCE_DIR}/thirdparty")
set(MSPACK "${THIRD}/libmspack/cabextract/mspack")
set(PODX "${CMAKE_CURRENT_SOURCE_DIR}/../../../tools/nr/podx")
# XenosRecomp (deps/XenosRecomp, tools/nr/build_xenosrecomp.bat): copied to shadercompiler\ next to the
# launcher when built, for the "Compile shaders" step.
set(XENOSRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../deps/XenosRecomp" CACHE PATH "XenosRecomp checkout")

find_package(SDL3 CONFIG REQUIRED)
find_package(Vulkan REQUIRED)  # headers only: the loader is opened at run time

set(UI_SOURCES
  src/main.cpp
  src/settings.cpp
  src/game_files.cpp
  src/dlc.cpp
  src/i18n.cpp
  src/lzx_mem.cpp
  ${PODX}/lzxd_xmem.c
  ${MSPACK}/system.c
  src/launcher.rc
  ${THIRD}/imgui/imgui.cpp
  ${THIRD}/imgui/imgui_draw.cpp
  ${THIRD}/imgui/imgui_tables.cpp
  ${THIRD}/imgui/imgui_widgets.cpp
  ${THIRD}/imgui/backends/imgui_impl_sdl3.cpp
  ${THIRD}/imgui/backends/imgui_impl_dx11.cpp)

add_executable(gbmp_launcher WIN32
  ${UI_SOURCES}
  src/ui.cpp
  src/system_info.cpp
  src/profile.cpp
  src/shader_cache.cpp
  src/update_check.cpp
  src/mostwanted.cpp
  src/nvidia_profile.cpp)

# The installer of the game files (disc image or files + Title Update 2): same window code, GBMP_SETUP.
add_executable(gbmp_setup WIN32
  ${UI_SOURCES}
  src/setup.cpp
  src/install.cpp)
target_compile_definitions(gbmp_setup PRIVATE GBMP_SETUP)

# Fonts (fonts/, SIL Open Font License 1.1), embedded: IBM Plex Sans Regular (IBM's own file, unchanged) for the
# text of the launcher and the setup; Oswald Medium / Bold (static instances) for the launcher's header.
set(FONT_OUT "${CMAKE_CURRENT_BINARY_DIR}/fonts")
foreach(_font Oswald-Medium:g_font_oswald_medium:launcher Oswald-Bold:g_font_oswald_bold:launcher
              IBMPlexSans-Regular:g_font_plex:both)
  string(REPLACE ":" ";" _parts "${_font}")
  list(GET _parts 0 _file)
  list(GET _parts 1 _symbol)
  list(GET _parts 2 _targets)
  set(_cpp "${FONT_OUT}/${_file}.cpp")
  add_custom_command(
    OUTPUT "${_cpp}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${FONT_OUT}"
    COMMAND ${CMAKE_COMMAND} -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/fonts/${_file}.ttf -DOUTPUT=${_cpp} -DNAME=${_symbol}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_file.cmake"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/fonts/${_file}.ttf" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_file.cmake"
    COMMENT "Embedding ${_file}.ttf"
    VERBATIM)
  target_sources(gbmp_launcher PRIVATE "${_cpp}")
  if (_targets STREQUAL "both")
    target_sources(gbmp_setup PRIVATE "${_cpp}")
  endif ()
endforeach()

# The icon of achievement 141, "Who You Gonna Call?" (art/make_platinum_icon.py draws it), embedded in both
# programs: written to metadata/icons/141.png with the entry (src/achievements_text.h).
set(_icon_cpp "${FONT_OUT}/platinum_141.cpp")
add_custom_command(
  OUTPUT "${_icon_cpp}"
  COMMAND ${CMAKE_COMMAND} -E make_directory "${FONT_OUT}"
  COMMAND ${CMAKE_COMMAND} -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/art/platinum_141.png -DOUTPUT=${_icon_cpp}
          -DNAME=g_icon_141 -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_file.cmake"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/art/platinum_141.png" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_file.cmake"
  COMMENT "Embedding platinum_141.png"
  VERBATIM)
target_sources(gbmp_launcher PRIVATE "${_icon_cpp}")
target_sources(gbmp_setup PRIVATE "${_icon_cpp}")

# The program files: GBReconnected_Launcher.exe, GBReconnected_Setup.exe (targets stay; src/gbmp_names.h).
set_target_properties(gbmp_launcher PROPERTIES OUTPUT_NAME GBReconnected_Launcher)
set_target_properties(gbmp_setup PROPERTIES OUTPUT_NAME GBReconnected_Setup)
# The program icon, when work/picture/app_icon.ico is there (not in git: someone else's artwork).
set(GBR_ICON "${CMAKE_CURRENT_SOURCE_DIR}/../../picture/app_icon.ico")
if (EXISTS "${GBR_ICON}")
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/gbr_icon.rc" "101 ICON \"${GBR_ICON}\"\n")
  set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/gbr_icon.rc" PROPERTIES OBJECT_DEPENDS "${GBR_ICON}")
  target_sources(gbmp_launcher PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gbr_icon.rc")
  target_sources(gbmp_setup PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gbr_icon.rc")
else ()
  message(STATUS "no ${GBR_ICON}: the launcher and setup get no icon")
endif ()

foreach(t gbmp_launcher gbmp_setup)
  target_include_directories(${t} PRIVATE
    src
    ${MSPACK}
    ${THIRD}/imgui
    ${THIRD}/imgui/backends
    ${THIRD}/tomlplusplus
    ${THIRD}/stb)
  target_compile_definitions(${t} PRIVATE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS VK_NO_PROTOTYPES)
  target_link_libraries(${t} PRIVATE
    SDL3::SDL3 Vulkan::Headers
    d3d11 d3dcompiler dxgi iphlpapi ws2_32 ole32 oleaut32 shell32 bcrypt winhttp)
endforeach()

# SDL3.dll next to the launcher (GBReconnected.exe uses the same one).
add_custom_command(TARGET gbmp_launcher POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:gbmp_launcher>)

# (the resource compiler's includes aren't tracked: without this a new version left the old one in the exes)
set_source_files_properties(src/launcher.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../src/gbmp_version.h")

# The shader compiler for the native renderer's cache (XenosRecomp + DXC, MIT / NCSA licences).
set(XR_BIN "${XENOSRECOMP_DIR}/build/XenosRecomp")
if(EXISTS "${XR_BIN}/XenosRecomp.exe")
  # (a target of its own, run on every build: as a POST_BUILD step of the launcher it ran only when the
  # launcher was linked again, and a rebuilt XenosRecomp stayed behind)
  add_custom_target(gbmp_shadercompiler ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:gbmp_launcher>/shadercompiler
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${XR_BIN}/XenosRecomp.exe" "${XR_BIN}/dxcompiler.dll"
            "${XR_BIN}/fmt.dll" "${XENOSRECOMP_DIR}/XenosRecomp/shader_common.h" "${XENOSRECOMP_DIR}/LICENSE.md"
            $<TARGET_FILE_DIR:gbmp_launcher>/shadercompiler)
  add_dependencies(gbmp_shadercompiler gbmp_launcher)
else()
  message(WARNING "XenosRecomp not built (tools/nr/build_xenosrecomp.bat): no shadercompiler folder")
endif()

# Console checks of the profile code on a copy of a user folder (not shipped).
add_executable(gbmp_launcher_tests tests/profile_test.cpp src/profile.cpp src/settings.cpp src/system_info.cpp)
target_include_directories(gbmp_launcher_tests PRIVATE src ${THIRD}/tomlplusplus)
target_compile_definitions(gbmp_launcher_tests PRIVATE
  UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS VK_NO_PROTOTYPES)
target_link_libraries(gbmp_launcher_tests PRIVATE Vulkan::Headers dxgi iphlpapi ws2_32 ole32 oleaut32 shell32 bcrypt)

# gbmp_launcher - settings and profile launcher for gbmp.exe (Dear ImGui on SDL3 + Direct3D 11).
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

find_package(SDL3 CONFIG REQUIRED)
find_package(Vulkan REQUIRED)  # headers only: the loader is opened at run time

add_executable(gbmp_launcher WIN32
  src/main.cpp
  src/ui.cpp
  src/settings.cpp
  src/system_info.cpp
  src/profile.cpp
  src/game_files.cpp
  src/i18n.cpp
  src/launcher.rc
  ${THIRD}/imgui/imgui.cpp
  ${THIRD}/imgui/imgui_draw.cpp
  ${THIRD}/imgui/imgui_tables.cpp
  ${THIRD}/imgui/imgui_widgets.cpp
  ${THIRD}/imgui/backends/imgui_impl_sdl3.cpp
  ${THIRD}/imgui/backends/imgui_impl_dx11.cpp)

target_include_directories(gbmp_launcher PRIVATE
  src
  ${THIRD}/imgui
  ${THIRD}/imgui/backends
  ${THIRD}/tomlplusplus
  ${THIRD}/stb)

target_compile_definitions(gbmp_launcher PRIVATE
  UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS VK_NO_PROTOTYPES)

target_link_libraries(gbmp_launcher PRIVATE
  SDL3::SDL3 Vulkan::Headers
  d3d11 d3dcompiler dxgi iphlpapi ws2_32 ole32 oleaut32 shell32 bcrypt)

# SDL3.dll next to the launcher (gbmp.exe uses the same one).
add_custom_command(TARGET gbmp_launcher POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:gbmp_launcher>)

# Console checks of the profile code on a copy of a user folder (not shipped).
add_executable(gbmp_launcher_tests tests/profile_test.cpp src/profile.cpp src/settings.cpp src/system_info.cpp)
target_include_directories(gbmp_launcher_tests PRIVATE src ${THIRD}/tomlplusplus)
target_compile_definitions(gbmp_launcher_tests PRIVATE
  UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS VK_NO_PROTOTYPES)
target_link_libraries(gbmp_launcher_tests PRIVATE Vulkan::Headers dxgi iphlpapi ws2_32 ole32 oleaut32 shell32 bcrypt)

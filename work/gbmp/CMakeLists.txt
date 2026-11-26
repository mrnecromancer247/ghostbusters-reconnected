# gbmp - ReXGlue Recompiled Project
#
# The SDK package provides rexglue_project and the rexglue_setup_* functions.

cmake_minimum_required(VERSION 3.25)
project(gbmp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (REXSDK_DIR)
  add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
else ()
  find_package(rexglue 0.11.0 REQUIRED CONFIG)
endif ()
rexglue_project(gbmp OUTPUT_DIR generated/default)

# Host sources. src/main.cpp stays on the executable.
set(GBMP_HOST_SOURCES src/gbmp_hooks.cpp src/gbmp_trace.cpp src/gbmp_settings.cpp src/gbmp_transport.cpp src/gbmp_stats.cpp src/gbmp_hotkeys.cpp src/gbmp_framelog.cpp src/gbmp_d3dtrace.cpp src/nr/nr_window.cpp)

# OBJECT and never STATIC, an archive drops the REX_EXPORT symbols.
add_library(gbmp_common OBJECT ${GBMP_HOST_SOURCES})
rexglue_setup_host_library(gbmp_common)

# Native renderer (src/nr): plume (gamboozino's ng2 fork, deps/plume) and xxHash (header only, from
# deps/XenosRecomp). See README: Native renderer dependencies.
set(GBMP_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/../../deps")
# plume needs newer Vulkan headers than its bundled ones (VK_EXT_present_timing): ng2recomp's pin.
set(PLUME_VULKAN_HEADERS "${GBMP_DEPS}/Vulkan-Headers/include")
add_subdirectory("${GBMP_DEPS}/plume" plume EXCLUDE_FROM_ALL)
target_link_libraries(gbmp_common PUBLIC plume)
target_include_directories(gbmp_common PRIVATE "${GBMP_DEPS}/XenosRecomp/thirdparty/xxHash")
if (WIN32)
  # gbmp_transport: session directory socket (Winsock), adapter list (IP Helper)
  target_link_libraries(gbmp_common PUBLIC ws2_32 iphlpapi)
endif ()

if (WIN32)
  add_executable(gbmp WIN32 src/main.cpp)
else ()
  add_executable(gbmp src/main.cpp)
endif ()

rexglue_setup_target(gbmp)
target_link_libraries(gbmp PRIVATE gbmp_common)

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

# CPU baseline of the game's own code (recompiled guest code, hooks, native renderer); set before
# rexglue_project, which creates gbmp_recompiled. The SDK libraries keep their x86-64-v2 floor.
# x86-64-v3 = AVX2, BMI1/2, FMA, MOVBE (Haswell / Zen 1 and newer): every big-endian guest memory
# access can become one MOVBE and the VMX128 emulation AVX. Measured 2026-11-28 (reports/perf.md):
# 2-5% on the game's main thread, not shipped; step4_gbmp_v3.bat builds it.
# -ffp-contract=off: no fused multiply-add, so float results stay bit-identical to the SSE build and
# players on a v2 and a v3 build simulate the same. Empty = SDK default (SSE4.1).
set(GBMP_CPU_ARCH "" CACHE STRING "-march for the game code, e.g. x86-64-v3 (empty = SDK default)")
if (GBMP_CPU_ARCH AND CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
  add_compile_options(-march=${GBMP_CPU_ARCH} -ffp-contract=off)
endif ()

# Profile-guided optimization (reports/perf.md): with pgo/gbmp.profdata present every build of the game's code
# uses it, except the instrumented one (step4_gbmp_pgo.bat gen; its flags carry -fprofile-instr-generate).
# Float results do not change (no fast math, no contraction). Ninja does not see a new profile: build from
# scratch after one (step4_gbmp_pgo.bat use).
set(GBMP_PGO_PROFILE "${CMAKE_CURRENT_SOURCE_DIR}/pgo/gbmp.profdata" CACHE FILEPATH
    "Clang instrumentation profile for profile-guided optimization, used when it exists")
if (EXISTS "${GBMP_PGO_PROFILE}" AND CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT CMAKE_CXX_FLAGS MATCHES "profile-instr")
  add_compile_options(-fprofile-instr-use=${GBMP_PGO_PROFILE} -Wno-profile-instr-unprofiled
                      -Wno-profile-instr-out-of-date -Wno-backend-plugin)
  message(STATUS "PGO profile: ${GBMP_PGO_PROFILE}")
endif ()

rexglue_project(gbmp OUTPUT_DIR generated/default)

# Host sources. src/main.cpp stays on the executable.
set(GBMP_HOST_SOURCES src/gbmp_hooks.cpp src/gbmp_trace.cpp src/gbmp_settings.cpp src/gbmp_transport.cpp src/gbmp_stats.cpp
    src/gbmp_frame.cpp src/gbmp_camera.cpp src/gbmp_objects.cpp src/gbmp_netupdates.cpp src/gbmp_ghostmove.cpp src/gbmp_animfix.cpp src/gbmp_aspect.cpp src/gbmp_hunteraim.cpp src/gbmp_physsend.cpp src/gbmp_soundguard.cpp src/gbmp_starttrace.cpp src/gbmp_effects.cpp src/gbmp_buttons.cpp src/gbmp_text.cpp src/gbmp_keyboard.cpp src/gbmp_menu_exit.cpp src/gbmp_waves.cpp src/gbmp_golemfix.cpp src/gbmp_hitlog.cpp src/gbmp_shotaim.cpp src/gbmp_discerror.cpp src/gbmp_xctdfix.cpp src/gbmp_memfast.cpp
    src/gbmp_hotkeys.cpp src/gbmp_dlc.cpp src/gbmp_achievements.cpp src/gbmp_framelog.cpp src/gbmp_d3dtrace.cpp src/nr/nr_window.cpp src/nr/shader_cache_file.cpp src/nr/guest_alloc.cpp src/nr/toast_bitmap.cpp src/nr/screenshot.cpp src/nr/peck_badge.cpp src/gbmp_pgo.cpp
    src/nr/ng2/gpu/video.cpp src/nr/ng2/gpu/fsr.cpp src/nr/ng2/gpu/dlss.cpp src/nr/ng2/gpu/interp.cpp src/nr/ng2/gpu/win_display.cpp src/nr/ng2/stubs.cpp)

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
# NVIDIA DLSS: none of NVIDIA's code in the game. plume's own DLSS_ENABLED hooks enable the Vulkan extensions
# NGX asks for (plume_dlss/render/plume_dlss.h); dlss.cpp asks the DLSS plugin for them and loads it at run
# time when it is next to the executable. The plugin, gbmp_dlss.dll (src/nr/dlss_plugin, MIT), is built here
# apart from the GPL-3 game and linked with nvsdk_ngx_d.lib from deps/DLSS (the DLSS SDK 310.9.16 from
# github.com/NVIDIA/DLSS, NVIDIA RTX SDKs license); it is not in the player package (tools/make_package.ps1):
# released as its own file, the launcher downloads it with NVIDIA's nvngx_dlss.dll.
set(GBMP_DLSS "${GBMP_DEPS}/DLSS")
target_compile_definitions(plume PRIVATE DLSS_ENABLED=1)
target_include_directories(plume PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/nr/ng2/gpu/plume_dlss")
add_library(gbmp_dlss SHARED src/nr/dlss_plugin/gbmp_dlss_plugin.cpp)
target_include_directories(gbmp_dlss PRIVATE "${GBMP_DLSS}/include" "${PLUME_VULKAN_HEADERS}")
target_compile_definitions(gbmp_dlss PRIVATE VK_NO_PROTOTYPES NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(gbmp_dlss PRIVATE "${GBMP_DLSS}/lib/Windows_x86_64/x64/nvsdk_ngx_d.lib")
set_target_properties(gbmp_dlss PROPERTIES OUTPUT_NAME gbmp_dlss)
target_include_directories(gbmp_common PRIVATE "${GBMP_DEPS}/XenosRecomp/thirdparty/xxHash")

# ng2recomp's renderer (src/nr/ng2, GPL-3.0-or-later) also needs zstd and smol-v (from deps/XenosRecomp's
# third-party tree) and SDL3 (from the SDK install).
set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ZSTD_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(ZSTD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${GBMP_DEPS}/XenosRecomp/thirdparty/zstd/build/cmake" zstd EXCLUDE_FROM_ALL)
target_link_libraries(gbmp_common PUBLIC libzstd_static)
target_include_directories(gbmp_common PRIVATE "${GBMP_DEPS}/XenosRecomp/thirdparty/zstd/lib")
set(GBMP_SMOLV "${GBMP_DEPS}/XenosRecomp/thirdparty/smol-v/source")
target_sources(gbmp_common PRIVATE "${GBMP_SMOLV}/smolv.cpp")
target_include_directories(gbmp_common PRIVATE "${GBMP_SMOLV}" "${CMAKE_CURRENT_SOURCE_DIR}/src/nr/ng2")
# SMAA's precomputed area and search textures (deps/smaa, MIT)
target_include_directories(gbmp_common PRIVATE "${GBMP_DEPS}/smaa/Textures")
# Reading the player's .PODLZX archives (src/nr/peck_badge.cpp): the launcher's LZX decoder
# (launcher/src/lzx_mem.cpp, tools/nr/podx/lzxd_xmem.c) and libmspack's system.c from the SDK tree.
enable_language(C)
set(GBMP_MSPACK "${CMAKE_CURRENT_SOURCE_DIR}/../../rexglue-sdk/thirdparty/libmspack/cabextract/mspack")
add_library(gbmp_lzx STATIC launcher/src/lzx_mem.cpp "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/nr/podx/lzxd_xmem.c"
    "${GBMP_MSPACK}/system.c")
target_include_directories(gbmp_lzx PRIVATE "${GBMP_MSPACK}")
target_link_libraries(gbmp_common PUBLIC gbmp_lzx)
# AMD FSR 3.1 (deps/FidelityFX-SDK, FSR SDK 2.4.0; ffx-api headers and the two Vulkan DLLs are MIT): headers
# here, amd_fidelityfx_loader_vk.dll + amd_fidelityfx_upscaler_vk.dll copied next to gbmp.exe (loaded at run time).
set(GBMP_FFX "${GBMP_DEPS}/FidelityFX-SDK/Kits/FidelityFX")
target_include_directories(gbmp_common PRIVATE "${GBMP_FFX}/api/include" "${GBMP_FFX}/upscalers/include")
find_package(SDL3 REQUIRED CONFIG)
target_link_libraries(gbmp_common PUBLIC SDL3::SDL3 dxgi)
target_compile_definitions(gbmp_common PRIVATE NOMINMAX)

# The renderer's own shaders (present, copies, rect lists): HLSL to SPIR-V with the DXC that ships with
# XenosRecomp, embedded in the executable (as ng2recomp's CMakeLists.txt does).
set(GBMP_DXC "${GBMP_DEPS}/XenosRecomp/thirdparty/dxc-bin/bin/x64/dxc.exe")
set(GBMP_NR_SHADER_DIR "${CMAKE_CURRENT_BINARY_DIR}/nr_shaders")
foreach(_entry fullscreen_vs:vs_6_0 present_ps:ps_6_0 rect_list_gs:gs_6_0 copy_ps:ps_6_0 copy_7e3_ps:ps_6_0
               copy_7e3_ms_ps:ps_6_0 scale_ps:ps_6_0 stretch_ps:ps_6_0 depth_copy_ps:ps_6_0 depth_copy_ms_ps:ps_6_0 debug_ps:ps_6_0 ao_debug_ps:ps_6_0
               ao_ps:ps_6_0 ao_apply_ps:ps_6_0 cas_ps:ps_6_0 fxaa_ps:ps_6_0
               smaa_edge_ps:ps_6_0 smaa_weight_low_ps:ps_6_0 smaa_weight_medium_ps:ps_6_0 smaa_weight_high_ps:ps_6_0
               smaa_blend_ps:ps_6_0 fsr_motion_ps:ps_6_0 fsr_object_ps:ps_6_0 fsr_effects_ps:ps_6_0)
  string(REPLACE ":" ";" _parts "${_entry}")
  list(GET _parts 0 _name)
  list(GET _parts 1 _profile)
  set(_hlsl "${CMAKE_CURRENT_SOURCE_DIR}/src/nr/ng2/gpu/shaders/${_name}.hlsl")
  set(_spv "${GBMP_NR_SHADER_DIR}/${_name}.spv")
  set(_cpp "${GBMP_NR_SHADER_DIR}/${_name}.cpp")
  add_custom_command(
    OUTPUT "${_cpp}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${GBMP_NR_SHADER_DIR}"
    COMMAND "${GBMP_DXC}" -T ${_profile} -E main -spirv -fvk-use-dx-layout -HV 2021 -Qstrip_debug -I "${GBMP_DEPS}/smaa" -Fo "${_spv}" "${_hlsl}"
    COMMAND ${CMAKE_COMMAND} -DINPUT=${_spv} -DOUTPUT=${_cpp} -DNAME=g_${_name} -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spirv.cmake"
    DEPENDS "${_hlsl}" "${CMAKE_CURRENT_SOURCE_DIR}/src/nr/ng2/gpu/shaders/ao_common.hlsli"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/nr/ng2/gpu/shaders/smaa_common.hlsli"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/nr/ng2/gpu/shaders/smaa_weight.hlsli" "${GBMP_DEPS}/smaa/SMAA.hlsl"
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_spirv.cmake"
    COMMENT "Compiling ${_name}.hlsl"
    VERBATIM)
  target_sources(gbmp_common PRIVATE "${_cpp}")
endforeach()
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
# The program file: GBReconnected.exe (the target stays gbmp; src/gbmp_names.h).
set_target_properties(gbmp PROPERTIES OUTPUT_NAME GBReconnected)
if (WIN32)
  target_sources(gbmp PRIVATE src/gbmp.rc)  # version resource (src/gbmp_version.h)
  # (the resource compiler's includes aren't tracked: without this a new version left the old one in it)
  set_source_files_properties(src/gbmp.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/gbmp_version.h")
  # The program icon, when work/picture/app_icon.ico is there (not in git: someone else's artwork).
  set(GBR_ICON "${CMAKE_CURRENT_SOURCE_DIR}/../picture/app_icon.ico")
  if (EXISTS "${GBR_ICON}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/gbr_icon.rc" "101 ICON \"${GBR_ICON}\"\n")
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/gbr_icon.rc" PROPERTIES OBJECT_DEPENDS "${GBR_ICON}")
    target_sources(gbmp PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gbr_icon.rc")
  else ()
    message(STATUS "no ${GBR_ICON}: GBReconnected.exe gets no icon")
  endif ()
endif ()
target_link_libraries(gbmp PRIVATE gbmp_common)
# (the DLSS plugin and NVIDIA's DLL next to the build's executable, for testing; not packaged)
add_dependencies(gbmp gbmp_dlss)
add_custom_command(TARGET gbmp POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:gbmp_dlss>"
          "${GBMP_DLSS}/lib/Windows_x86_64/rel/nvngx_dlss.dll" "$<TARGET_FILE_DIR:gbmp>"
  VERBATIM)
add_custom_command(TARGET gbmp POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${GBMP_FFX}/signedbin/amd_fidelityfx_loader_vk.dll"
          "${GBMP_FFX}/signedbin/amd_fidelityfx_upscaler_vk.dll"
          "$<TARGET_FILE_DIR:gbmp>"
  VERBATIM)

cmake_minimum_required(VERSION 3.20)

# ============================================================================
# Turok Evolution (USA) - Static Recompilation
#
# Copy this template to your game project root and customize:
#   1. Change the project name below
#   2. Set XBOXRECOMP_DIR to where you cloned xboxrecomp
#   3. Adjust source file lists as you add game-specific code
#   4. Add any game-specific compile definitions or link libraries
# ============================================================================

project(turok_evolution C)
if(XBOXRECOMP_GPU_NATIVE AND NOT WIN32)
    enable_language(CXX)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Common definitions
add_compile_definitions(
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)

# ── xboxrecomp toolkit ──────────────────────────────────────────
#
# Option A: xboxrecomp as a subdirectory (simplest)
#   Place xboxrecomp/ next to your game project and use a relative path.
#
# Option B: find_package (if you install xboxrecomp system-wide)
#   find_package(xboxrecomp REQUIRED)
#
# Adjust this path to point to your xboxrecomp clone:
set(XBOXRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../xboxrecomp_fork" CACHE PATH
    "Path to the xboxrecomp toolkit root directory")

# The runtime must be MarkPremier/xboxrecomp, branch turok-evolution. The
# upstream sp00nznet/xboxrecomp clone is only used for its disassembler: built
# against, the game boots but has static for sound, no input and broken 3D.
if(NOT EXISTS "${XBOXRECOMP_DIR}/src/kernel/nv2a_gpu.cpp")
    message(FATAL_ERROR
        "XBOXRECOMP_DIR (${XBOXRECOMP_DIR}) is not the turok-evolution toolkit.
"
        "Clone it with
"
        "  git clone -b turok-evolution https://github.com/MarkPremier/xboxrecomp.git xboxrecomp_fork
"
        "and configure with -DXBOXRECOMP_DIR=../xboxrecomp_fork (see docs/BUILDING.md, Setup).")
endif()

# Add xboxrecomp as a subdirectory -- this builds all 6 runtime libraries
# and provides the 'xboxrecomp' umbrella target to link against.
add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

# ── Recompiled game executable ──────────────────────────────────

# Collect generated recompiled code.
# The recomp pipeline outputs files into src/recomp/gen/.
# With --split 1000, you get gen_0000.c, gen_0001.c, etc.
# CONFIGURE_DEPENDS so re-running the recompiler picks up added/removed files
# without a manual re-configure. A plain GLOB is evaluated once at configure
# time, so a newly generated file (an extra chunk, recomp_stubs_unresolved.c)
# is silently left out of the build and shows up as unresolved externals.
file(GLOB RECOMP_GEN_SOURCES CONFIGURE_DEPENDS "src/recomp/gen/*.c")

# Core game sources
set(GAME_SOURCES
    src/main.c
    src/recomp_manual.c
    src/d3d_wait.c
    src/native_d3d.c
    src/vy_watch.c
    src/game_files.c
    src/bodies.c
    # Add game-specific sources here, e.g.:
    # src/asset_loader.c
    # src/custom_renderer.c
)

# The enhanced Options menu drives the fork's D3D11 renderer: Windows, and the
# Linux GPU build (Vulkan). The CPU renderer keeps the console's menus.
if(WIN32 OR XBOXRECOMP_GPU_NATIVE)
    list(APPEND GAME_SOURCES src/video_settings.c src/weapon_wheel.c src/weapon_pictures.c src/pad_pictures.c src/subtitles.c src/texture_pack.c src/shadow_level.c src/shader_seed.c src/quick_save.c)
    if(MSVC)
        set_source_files_properties(src/subtitles.c PROPERTIES COMPILE_OPTIONS /utf-8)    # its text's letters
    endif()
else()
    list(APPEND GAME_SOURCES src/video_settings_cpu.c)
endif()

# The recomp pipeline also generates a dispatch header and function declarations.
# These are included by the generated .c files:
#   src/recomp/gen/recomp_funcs.h    - extern declarations for all recompiled functions
#   src/recomp/recomp_dispatch.h     - binary search dispatch table
#   src/recomp/recomp_types.h        - register model, ICALL macros, MEM helpers

# Functions lifted again from the game's own code by tools/x86_lift.py (and
# their traced copies, tools/lift_trace.py): like src/recomp/gen, made from the
# XBE and not kept in the repository. Without them the generated code runs.
set(RECOMP_LIFTED_DEFINITIONS)
set(RECOMP_MISSING_LIFTS)
option(RECOMP_REQUIRE_LIFTED "Require all native functions (generate with tools/generate_native.py)" OFF)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/native/sub_00036D00.c)
    list(APPEND GAME_SOURCES src/native/sub_00036D00.c)
    list(APPEND RECOMP_LIFTED_DEFINITIONS RECOMP_HAVE_LIFTED_LIGHTING)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/native/sub_00036D00_tracegen.c)
        list(APPEND GAME_SOURCES src/native/sub_00036D00_tracelift.c src/native/sub_00036D00_tracegen.c)
        list(APPEND RECOMP_LIFTED_DEFINITIONS RECOMP_HAVE_LIFT_TRACE)
    endif()
else()
    list(APPEND RECOMP_MISSING_LIFTS 00036D00)
endif()

# Hot leaf functions lifted the same way (recomp_manual.c, "Lifted leaves"):
# each is used when its file is there.
foreach(LIFTED_LEAF 00070930 00022ED0 0002FD10 00070DF0
        0008E1D0 00020B50 000223F0 000725F0 000213E0 000ED210 000200C0 00022AE0 00039220 000E7F70 00072FA0 00030280 0008DD10
        00032230 000EEB10 0003CFB0 000E8260 000EE850 000E80F0 00082F70
        00076760 000448D0 0003C9E0
        00047470 0001FFB0 000ED070 000B5EE0 00044460 0001A7C0 000382B0 00016000 00070D90 000D0100 00038580 000EEE60 0001BE80
        0002FCB0 00069940 00035330 00022D30 000671F0 000712B0 0003D2C0 0003CF30 00051940 000387B0 00088F00 000F3410
        00021A90 0003B110 0017F940 0001A980 00015DE0
        000CF3B0 000E7880 0008DFB0 00052140 0002FA30 0008DBD0 000F3350 00072C60 00045970 00031740 000F02F0 0008F240 00067690
        00038B90 00038480 00039C60 000E8850 00070AB0 00067D10 000CFF30 000E92B0 00053B90 0001A820 000412F0 000F2060 00100C90
        0003F900 0002FBC0 000F2000 0008DB20 0019A230 0019B360 001975E0 00195170 001973B0 00197B60 001975A0 0019B2E0 00194980
        001924B0 00192C00 00196340 00192EF0 00192540 001930B0 0019B0E0)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/native/sub_${LIFTED_LEAF}.c)
        list(APPEND GAME_SOURCES src/native/sub_${LIFTED_LEAF}.c)
        list(APPEND RECOMP_LIFTED_DEFINITIONS RECOMP_HAVE_LIFTED_${LIFTED_LEAF})
    else()
        list(APPEND RECOMP_MISSING_LIFTS ${LIFTED_LEAF})
    endif()
endforeach()
# Those tools/find_lifts.py found, several to a file: all of them or none.
file(GLOB LIFTED_SHARED CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/native/shared_*.c)
if(LIFTED_SHARED)
    list(APPEND GAME_SOURCES ${LIFTED_SHARED})
    list(APPEND RECOMP_LIFTED_DEFINITIONS RECOMP_HAVE_LIFTED_SHARED)
else()
    list(APPEND RECOMP_MISSING_LIFTS shared)
endif()
list(LENGTH RECOMP_MISSING_LIFTS RECOMP_MISSING_LIFT_COUNT)
if(RECOMP_REQUIRE_LIFTED AND RECOMP_MISSING_LIFT_COUNT)
    message(FATAL_ERROR "Missing ${RECOMP_MISSING_LIFT_COUNT} native functions. Run your recompiler Python environment's python tools/generate_native.py /path/to/default.xbe before configuring.")
endif()
list(LENGTH RECOMP_LIFTED_DEFINITIONS RECOMP_LIFT_COUNT)
message(STATUS "Native function lifts enabled: ${RECOMP_LIFT_COUNT}; missing: ${RECOMP_MISSING_LIFT_COUNT}")

add_executable(${PROJECT_NAME} WIN32
    ${GAME_SOURCES}
    ${RECOMP_GEN_SOURCES}
)

# Link against the xboxrecomp umbrella target (all 6 runtime libraries)
target_link_libraries(${PROJECT_NAME} PRIVATE xboxrecomp)
target_compile_definitions(${PROJECT_NAME} PRIVATE ${RECOMP_LIFTED_DEFINITIONS})
if(WIN32 OR XBOXRECOMP_GPU_NATIVE)
    # The weapon wheel is drawn by the GPU renderer. One file's, so that the rest is not built again for it.
    set_property(SOURCE src/recomp_manual.c APPEND PROPERTY COMPILE_DEFINITIONS RECOMP_WEAPON_WHEEL)
endif()

# Include paths for generated recomp headers
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/recomp
    ${XBOXRECOMP_DIR}/include
)

if(WIN32)
    # Windows SDK libraries needed at link time
    target_link_libraries(${PROJECT_NAME} PRIVATE
        d3d11
        dxgi
        dxguid
        $<IF:$<BOOL:${MINGW}>,xinput1_4,xinput>   # see src/input/CMakeLists.txt
        winmm
        # Lets the fault handler resolve the host RIP back to the generated
        # function's symbol, i.e. to the guest function that faulted.
        dbghelp
    )
else()
    find_package(OpenSSL REQUIRED)
    target_link_libraries(${PROJECT_NAME} PRIVATE ${CMAKE_DL_LIBS} m OpenSSL::Crypto)
    if(XBOXRECOMP_GPU_NATIVE)
        # video_settings_posix.h: the monitor's mode.
        find_package(SDL2 REQUIRED)
        target_link_libraries(${PROJECT_NAME} PRIVATE SDL2::SDL2)
    endif()
    set_target_properties(${PROJECT_NAME} PROPERTIES ENABLE_EXPORTS ON)
    if(XBOXRECOMP_DXC_DIR)
        # The Vulkan renderer opens libdxcompiler.so at run time; a release has it in lib/.
        set_property(TARGET ${PROJECT_NAME} APPEND PROPERTY BUILD_RPATH "${XBOXRECOMP_DXC_DIR}/lib")
    endif()
endif()

# MSVC-specific: large address aware, increase section limit for big generated files
if(MSVC)
    target_link_options(${PROJECT_NAME} PRIVATE
        /LARGEADDRESSAWARE
        # A linker map plus a fixed image base, so a [CRASH] RIP can be fed
        # straight to xboxrecomp's tools/symbolize.py without rebasing.
        /MAP
        /DYNAMICBASE:NO
    )
    # The generated code files can be very large. Increase object file section limit.
    target_compile_options(${PROJECT_NAME} PRIVATE /bigobj)
    # Whole-program optimisation for Release: the generated functions call
    # each other across hundreds of files, and only link-time code
    # generation can inline the small ones into their callers.
    # The PC release's icon for the program and its window, and its mouse
    # arrow (data/Textures/cursor.dds, resource PC_CURSOR, used in the menus
    # when no PC install is named at run time), taken from the builder's own
    # copy (-DRECOMP_PC_EXE=.../Turok4.exe): neither is in this repository.
    # Without them the program has Windows' icon and arrow.
    set(RECOMP_PC_EXE "" CACHE FILEPATH "Turok4.exe of the PC release, whose icon and cursor the program takes")
    if(RECOMP_PC_EXE AND EXISTS "${RECOMP_PC_EXE}")
        find_package(Python3 COMPONENTS Interpreter)
        set(icon "${CMAKE_CURRENT_BINARY_DIR}/turok_icon.ico")
        set(resources "")
        if(Python3_FOUND)
            execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/extract_icon.py"
                                    "${RECOMP_PC_EXE}" "${icon}"
                            RESULT_VARIABLE icon_result)
        endif()
        if(Python3_FOUND AND icon_result EQUAL 0)
            string(APPEND resources "1 ICON \"${icon}\"\n")
        else()
            message(WARNING "RECOMP_PC_EXE: could not take the icon from ${RECOMP_PC_EXE}")
        endif()
        get_filename_component(pc_dir "${RECOMP_PC_EXE}" DIRECTORY)
        if(EXISTS "${pc_dir}/data/Textures/cursor.dds")
            string(APPEND resources "PC_CURSOR RCDATA \"${pc_dir}/data/Textures/cursor.dds\"\n")
        else()
            message(WARNING "RECOMP_PC_EXE: no data/Textures/cursor.dds beside ${RECOMP_PC_EXE}")
        endif()
        if(resources)
            file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/turok_icon.rc" "${resources}")
            target_sources(${PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/turok_icon.rc")
        endif()
    endif()
    # Microsoft's HLSL compiler beside the program as d3dcompiler_ms.dll
    # (the renderer prefers it): Proton's own d3dcompiler_47 rejects the
    # shaders, and under that name Wine cannot substitute its builtin. The
    # Windows SDK's redistributable copy, when the SDK is installed.
    set(RECOMP_D3DCOMPILER "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/Redist/D3D/x64/d3dcompiler_47.dll"
        CACHE FILEPATH "Redistributable d3dcompiler_47.dll to ship beside the program as d3dcompiler_ms.dll")
    if(EXISTS "${RECOMP_D3DCOMPILER}")
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                           COMMAND ${CMAKE_COMMAND} -E copy_if_different "${RECOMP_D3DCOMPILER}"
                                   "$<TARGET_FILE_DIR:${PROJECT_NAME}>/d3dcompiler_ms.dll")
    else()
        message(WARNING "RECOMP_D3DCOMPILER: ${RECOMP_D3DCOMPILER} not found; Proton (Steam Deck) will not draw")
    endif()
    # Microsoft's DXC beside the program, for the Vulkan renderer (Video
    # Options > Renderer): it makes the shaders' SPIR-V. From the toolkit's
    # XBOXRECOMP_DEPS_DIR (docs/BUILDING.md, "What you need to build it"); without it
    # the program starts on Direct3D 11 when Vulkan is chosen.
    foreach(dxc_dll dxcompiler.dll dxil.dll)
        if(EXISTS "${XBOXRECOMP_DEPS_DIR}/dxc/bin/x64/${dxc_dll}")
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                               COMMAND ${CMAKE_COMMAND} -E copy_if_different
                                       "${XBOXRECOMP_DEPS_DIR}/dxc/bin/x64/${dxc_dll}"
                                       "$<TARGET_FILE_DIR:${PROJECT_NAME}>/${dxc_dll}")
        endif()
    endforeach()
    # NVIDIA DLSS, the Temporal AA setting's "dlaa": dlss_bridge.dll,
    # which the renderer loads only when DLSS is chosen. Built only when
    # NVIDIA's DLSS SDK is found -- it is NVIDIA's, under NVIDIA's license,
    # and not part of this repository (docs/BUILDING.md, "NVIDIA DLSS"). NVIDIA's
    # runtime, nvngx_dlss.dll, is copied beside the program.
    set(DLSS_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/dlss/v310.9.16"
        CACHE PATH "NVIDIA DLSS SDK: include/, lib/nvsdk_ngx_d.lib, bin/nvngx_dlss.dll")
    if(EXISTS "${DLSS_SDK_DIR}/include/nvsdk_ngx_helpers_d3d.h" AND EXISTS "${DLSS_SDK_DIR}/lib/nvsdk_ngx_d.lib")
        enable_language(CXX)
        add_library(dlss_bridge SHARED src/dlss_bridge.cpp)
        target_include_directories(dlss_bridge PRIVATE "${DLSS_SDK_DIR}/include")
        target_link_libraries(dlss_bridge PRIVATE "${DLSS_SDK_DIR}/lib/nvsdk_ngx_d.lib" d3d11 d3d12 dxgi)
        # DLSS on the toolkit's Vulkan renderer too, given the SDK's Vulkan
        # headers (nvsdk_ngx*_vk.h) and Khronos's.
        set(DLSS_VULKAN_HEADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../deps/Vulkan-Headers/include"
            CACHE PATH "Khronos Vulkan-Headers include/, for DLSS on Vulkan")
        if(EXISTS "${DLSS_SDK_DIR}/include/nvsdk_ngx_helpers_vk.h" AND
           EXISTS "${DLSS_VULKAN_HEADERS_DIR}/vulkan/vulkan.h")
            target_include_directories(dlss_bridge PRIVATE "${DLSS_VULKAN_HEADERS_DIR}")
            target_compile_definitions(dlss_bridge PRIVATE DLSS_BRIDGE_VULKAN)
        endif()
        # nvsdk_ngx_d.lib is built for the DLL C runtime.
        set_target_properties(dlss_bridge PROPERTIES MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
        add_dependencies(${PROJECT_NAME} dlss_bridge)
        if(EXISTS "${DLSS_SDK_DIR}/bin/nvngx_dlss.dll")
            add_custom_command(TARGET dlss_bridge POST_BUILD
                               COMMAND ${CMAKE_COMMAND} -E copy_if_different "${DLSS_SDK_DIR}/bin/nvngx_dlss.dll"
                                       "$<TARGET_FILE_DIR:dlss_bridge>/nvngx_dlss.dll")
        endif()
    else()
        message(STATUS "DLSS SDK not found at ${DLSS_SDK_DIR}: the DLSS option will fall back to TAA")
    endif()
    option(RECOMP_LTCG "Link-time code generation for Release builds" ON)
    if(RECOMP_LTCG)
        target_compile_options(${PROJECT_NAME} PRIVATE $<$<CONFIG:Release>:/GL>)
        target_link_options(${PROJECT_NAME} PRIVATE $<$<CONFIG:Release>:/LTCG>)
    endif()
    # A build laid out for what the game really runs: build one that counts (generate),
    # play it, and build again (use). docs/BUILDING.md, "Profile-guided build".
    set(RECOMP_PROFILE "" CACHE STRING "Profile-guided Release build: generate, use or nothing")
    set(RECOMP_PROFILE_DATA "${CMAKE_BINARY_DIR}/turok_evolution.pgd" CACHE FILEPATH "Its counts")
    if(RECOMP_PROFILE AND NOT RECOMP_LTCG)
        message(FATAL_ERROR "RECOMP_PROFILE needs RECOMP_LTCG")
    elseif(RECOMP_PROFILE STREQUAL "generate")
        target_link_options(${PROJECT_NAME} PRIVATE "$<$<CONFIG:Release>:/GENPROFILE:PGD=${RECOMP_PROFILE_DATA}>")
    elseif(RECOMP_PROFILE STREQUAL "use")
        target_link_options(${PROJECT_NAME} PRIVATE "$<$<CONFIG:Release>:/USEPROFILE:PGD=${RECOMP_PROFILE_DATA}>")
    endif()
endif()

# ── Game-specific additions ─────────────────────────────────────
#
# Add any game-specific libraries, loaders, or custom renderers below.
# Examples:
#
# # Custom texture loader for your game's format
# target_sources(${PROJECT_NAME} PRIVATE src/texture_loader.c)
#
# # If your game uses RenderWare, you may need a RW bridge layer
# target_sources(${PROJECT_NAME} PRIVATE src/rw_bridge.c)
#
# # Additional compile definitions for debugging
# target_compile_definitions(${PROJECT_NAME} PRIVATE
#     ENABLE_ICALL_TRACE=1
#     VERBOSE_KERNEL_LOG=1
# )

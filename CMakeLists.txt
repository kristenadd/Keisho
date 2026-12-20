cmake_minimum_required(VERSION 3.24)

# ██╗  ██╗███████╗██╗███████╗██╗  ██╗ ██████╗
# ██║ ██╔╝██╔════╝██║██╔════╝██║  ██║██╔═══██╗
# █████╔╝ █████╗  ██║███████╗███████║██║   ██║
# ██╔═██╗ ██╔══╝  ██║╚════██║██╔══██║██║   ██║
# ██║  ██╗███████╗██║███████║██║  ██║╚██████╔╝
# ╚═╝  ╚═╝╚══════╝╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝
#            継 承  ( k e i s h ō )
#
# A Sega Model 1, 2 & 3 arcade emulator.
# Copyright (c) 2025+ Daniel Martin (dmanlfc)
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This header must not be removed. Keisho is licensed under the GNU General
# Public License, version 3 or later, with additional terms under section 7 of
# that licence. See LICENSE and NOTICE.
#

project(keisho
    VERSION     0.9.64
    DESCRIPTION "Sega Model 1, 2 & 3 arcade emulator"
    LANGUAGES   C CXX
)

# ---------------------------------------------------------------------------
# Project-wide settings
# ---------------------------------------------------------------------------

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Objective-C++ for the Apple glue (macOS menu, iOS folder picker); enabled
# here, at the top, as CMake requires.
if(APPLE)
    enable_language(OBJCXX)
endif()
# Swift for Apple Vision Pro's stereo layer, whose RealityKit APIs have no
# Objective-C form (src/osd/vision_stereo.swift).
if(CMAKE_SYSTEM_NAME STREQUAL "visionOS")
    # CMake does not derive swiftc's target from the visionOS sysroot.
    set(sm2_xros_min "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    if(NOT sm2_xros_min)
        set(sm2_xros_min "26.5")
    endif()
    if(CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
        set(CMAKE_Swift_COMPILER_TARGET "arm64-apple-xros${sm2_xros_min}-simulator")
    else()
        set(CMAKE_Swift_COMPILER_TARGET "arm64-apple-xros${sm2_xros_min}")
    endif()
    enable_language(Swift)
endif()

# Apple's ld warns on every static library CMake repeats for link order.
if(APPLE)
    include(CheckLinkerFlag)
    check_linker_flag(CXX "LINKER:-no_warn_duplicate_libraries" SM2_LD_NO_DUP_WARN)
    if(SM2_LD_NO_DUP_WARN)
        add_link_options(LINKER:-no_warn_duplicate_libraries)
    endif()
endif()
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Keep binaries in one predictable place; the emulator resolves data files
# relative to the executable.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
        Debug Release RelWithDebInfo MinSizeRel)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------

# Default validation on for Debug builds. Spelled as a plain conditional
# because option() stores its default verbatim and would keep a generator
# expression as a literal string.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(SM2_VALIDATION_DEFAULT ON)
else()
    set(SM2_VALIDATION_DEFAULT OFF)
endif()
option(SM2_ENABLE_VALIDATION
    "Request Vulkan validation layers at runtime by default"
    ${SM2_VALIDATION_DEFAULT})
option(SM2_WERROR       "Treat compiler warnings as errors"        OFF)
option(SM2_SHADER_WERROR "Treat shader compiler warnings as errors" ON)
option(SM2_BUILD_TESTS  "Build unit tests"                          OFF)

# The Arcade1Up Ridge Racer cabinet: MediaTek MT8168, four Cortex-A53s,
# 32-bit-only Android 10, Mali-G52 on an r20 GLES driver. Works around that
# driver in the GL shaders and runs the Model 2 sound board on its own core.
# Every other build is unaffected.
option(SM2_ARCADE1UP "Build for the Arcade1Up (MT8168) cabinet" OFF)
if(SM2_ARCADE1UP)
    add_compile_definitions(SM2_ARCADE1UP=1)
    if(ANDROID)
        # Bind calls inside libmain.so directly instead of through the PLT:
        # 6-7% of the emulation thread on the cabinet went to PLT stubs.
        add_link_options(-Wl,-Bsymbolic-functions)

        # The cabinet's cores are Cortex-A53s, which run ARMv8 code in 32-bit
        # mode: hardware divide, and scheduling for its in-order pipeline.
        add_compile_options(-march=armv8-a -mtune=cortex-a53 -mfpu=neon-fp-armv8 -fno-stack-protector)

        # Profile-guided builds: "generate" instruments the build (main.cpp
        # writes the profile to the app's files folder on exit); a path to a
        # merged .profdata builds with it.
        set(SM2_PGO "" CACHE STRING "Arcade1Up: generate, or a merged .profdata")
        if(SM2_PGO STREQUAL "generate")
            add_compile_options(-fprofile-generate)
            add_link_options(-fprofile-generate)
            add_compile_definitions(SM2_PGO_GENERATE=1)
        elseif(NOT SM2_PGO STREQUAL "")
            add_compile_options(-fprofile-use=${SM2_PGO} -Wno-profile-instr-unprofiled
                                -Wno-profile-instr-out-of-date -Wno-backend-plugin)
        endif()
    endif()
endif()

# Dependencies come from the system where available, falling back to the copies
# under 3rdparty/, so a recursive checkout builds offline. See
# cmake/Dependencies.cmake.

# Software rendering is always built. Vulkan defaults off so a bare build needs
# no Vulkan driver. SM2_BUILD_OPENGL_DESKTOP and SM2_BUILD_OPENGL_ES are mutually
# exclusive; GLES is for ARM targets.
if(ANDROID)
    # Required by Android 15+ devices with 16 KB page sizes.
    add_link_options(-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384)
    set(SM2_DEFAULT_GL_DESKTOP OFF)
    set(SM2_DEFAULT_GL_ES      ON)
else()
    set(SM2_DEFAULT_GL_DESKTOP ON)
    set(SM2_DEFAULT_GL_ES      OFF)
endif()
option(SM2_BUILD_VULKAN         "Build the Vulkan backend"                 OFF)
option(SM2_BUILD_OPENGL_DESKTOP "Build the OpenGL 4.3 core desktop backend" ${SM2_DEFAULT_GL_DESKTOP})
option(SM2_BUILD_OPENGL_ES      "Build the OpenGL ES 3.1 backend (ARM)"    ${SM2_DEFAULT_GL_ES})

# Per-device light guns on Linux via evdev and libudev: SDL merges all mice into
# one pointer, so this is the only way to tell two guns apart. ON makes a missing
# libudev an error. Windows uses Raw Input, which is always built.
set(SM2_EVDEV "AUTO" CACHE STRING "evdev light guns via libudev: AUTO, ON or OFF")
set_property(CACHE SM2_EVDEV PROPERTY STRINGS AUTO ON OFF)

# ---------------------------------------------------------------------------
# Platform identification
# ---------------------------------------------------------------------------
# Linux is the primary target. macOS is supported for development and runs
# Vulkan through MoltenVK, which is why the portability-subset extensions are
# requested opportunistically rather than gated on the platform.

if(ANDROID)
    set(SM2_PLATFORM_ANDROID TRUE)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(SM2_PLATFORM_LINUX TRUE)
elseif(CMAKE_SYSTEM_NAME STREQUAL "iOS" OR CMAKE_SYSTEM_NAME STREQUAL "visionOS")
    # iPhone and iPad. Vulkan through a statically linked MoltenVK is the only
    # renderer that can present (iOS's OpenGL ES stops at 3.0), and there is no
    # JIT: the PowerPC runs on its interpreter. See BUILDING.md.
    #
    # Apple Vision Pro shares all of that, and the UIKit code with it, so it is
    # SM2_PLATFORM_IOS too; SM2_PLATFORM_VISIONOS adds its window and stereo.
    set(SM2_PLATFORM_IOS TRUE)
    if(CMAKE_SYSTEM_NAME STREQUAL "visionOS")
        set(SM2_PLATFORM_VISIONOS TRUE)
    endif()
    set(SM2_BUILD_VULKAN         ON  CACHE BOOL "Build the Vulkan backend" FORCE)
    set(SM2_BUILD_OPENGL_DESKTOP OFF CACHE BOOL "Build the OpenGL 4.3 core desktop backend" FORCE)
    set(SM2_BUILD_OPENGL_ES      OFF CACHE BOOL "Build the OpenGL ES 3.1 backend (ARM)" FORCE)
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        if(SM2_PLATFORM_VISIONOS)
            # MoltenVK 1.4.2's visionOS slices are built for 26.5. (RealityKit's
            # LowLevelTexture, which carries the stereo frame, needs only 2.0.)
            set(CMAKE_OSX_DEPLOYMENT_TARGET "26.5" CACHE STRING "Minimum visionOS version" FORCE)
        else()
            set(CMAKE_OSX_DEPLOYMENT_TARGET "16.0" CACHE STRING "Minimum iOS version" FORCE)
        endif()
    endif()
    # Simulator or device decides which MoltenVK slice is linked.
    if(CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
        set(SM2_IOS_SIMULATOR TRUE)
    else()
        set(SM2_IOS_SIMULATOR FALSE)
    endif()
elseif(APPLE)
    set(SM2_PLATFORM_MACOS TRUE)
elseif(WIN32)
    set(SM2_PLATFORM_WINDOWS TRUE)
    # <windows.h>, pulled in by some vendored deps, defines min/max macros that
    # break std::min/std::max.
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
    # Source files are UTF-8 (the file banner); MSVC otherwise reads them in
    # the system code page.
    if(MSVC)
        add_compile_options(/utf-8)
    endif()
else()
    message(WARNING "Keisho has not been tested on ${CMAKE_SYSTEM_NAME}")
endif()

set(SM2_HAVE_EVDEV FALSE)
if(NOT SM2_EVDEV STREQUAL "OFF" AND SM2_PLATFORM_LINUX)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(UDEV IMPORTED_TARGET libudev)
    endif()
    if(UDEV_FOUND)
        set(SM2_HAVE_EVDEV TRUE)
    elseif(SM2_EVDEV STREQUAL "ON")
        message(FATAL_ERROR
            "SM2_EVDEV=ON but libudev was not found. Install libudev-dev "
            "(Debian/Ubuntu), systemd-devel (Fedora) or systemd-libs (Arch), "
            "or configure with -DSM2_EVDEV=OFF.")
    endif()
elseif(SM2_EVDEV STREQUAL "ON")
    message(FATAL_ERROR "SM2_EVDEV=ON is only supported on Linux.")
endif()

include(Optimization)
include(CompilerWarnings)
include(Dependencies)
include(EmbedShaders)

add_subdirectory(shaders)
add_subdirectory(src)

if(SM2_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ---------------------------------------------------------------------------
# Configuration summary
# ---------------------------------------------------------------------------

message(STATUS "")
message(STATUS "Keisho ${PROJECT_VERSION}")
message(STATUS "  system          : ${CMAKE_SYSTEM_NAME} / ${CMAKE_SYSTEM_PROCESSOR}")
if(SM2_PLATFORM_IOS)
    message(STATUS "  ${CMAKE_SYSTEM_NAME} target  : ${CMAKE_OSX_DEPLOYMENT_TARGET}, simulator=${SM2_IOS_SIMULATOR}")
endif()
message(STATUS "  build type      : ${CMAKE_BUILD_TYPE}")
message(STATUS "  compiler        : ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
if(SM2_BUILD_OPENGL_ES)
    set(SM2_GL_BACKEND_SUMMARY "OpenGL ES 3.1")
elseif(SM2_BUILD_OPENGL_DESKTOP)
    set(SM2_GL_BACKEND_SUMMARY "OpenGL 4.3 core")
else()
    set(SM2_GL_BACKEND_SUMMARY "no")
endif()
message(STATUS "  backends        : software, ${SM2_GL_BACKEND_SUMMARY} GL, Vulkan=${SM2_BUILD_VULKAN}")
if(SM2_BUILD_VULKAN)
    message(STATUS "  Vulkan target   : 1.3 core (dynamic rendering, synchronization2)")
    message(STATUS "  Vulkan headers  : ${Vulkan_VERSION}")
    message(STATUS "  validation      : ${SM2_ENABLE_VALIDATION}")
endif()
message(STATUS "  glslc           : ${SM2_GLSLC}")
message(STATUS "  SDL3            : ${SM2_SDL3_ORIGIN}")
message(STATUS "  HarfBuzz        : ${SM2_HARFBUZZ_ORIGIN}")
message(STATUS "")

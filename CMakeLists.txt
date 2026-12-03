cmake_minimum_required(VERSION 3.21)
project(FFChan VERSION 0.2.0 LANGUAGES CXX)

# Application display version. Local/dev builds intentionally show v.dev;
# deployment/packaging jobs should pass -DFFCHAN_VERSION=vYY.MM.DD.N via
# `tools/version.sh` (or VERSION=... on the Makefile command line).
set(FFCHAN_VERSION "v.dev" CACHE STRING "Application version string (local: v.dev; deploy: vYY.MM.DD.N)")
if(FFCHAN_VERSION STREQUAL "")
  set(FFCHAN_VERSION "v.dev" CACHE STRING "Application version string" FORCE)
endif()
if(NOT FFCHAN_VERSION MATCHES "^v[0-9A-Za-z._+-]+$")
  message(FATAL_ERROR "Invalid FFCHAN_VERSION '${FFCHAN_VERSION}' (expected v.dev or vYY.MM.DD.N)")
endif()

# clang-cl uses the MSVC ABI/Qt libraries but has CMAKE_CXX_COMPILER_ID=Clang.
set(FFCHAN_MSVC_LIKE FALSE)
if(MSVC OR (CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC"))
  set(FFCHAN_MSVC_LIKE TRUE)
endif()

if(WIN32)
  enable_language(RC)
endif()

# Vendored third-party C code (third_party/miniz) is compiled as plain C, not C++.
enable_language(C)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type (Release, MinSizeRel, Debug, RelWithDebInfo)" FORCE)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

option(FFCHAN_ENABLE_LTO "Enable Link-Time Optimization (IPO/LTO) in Release/MinSizeRel builds" ON)
option(FFCHAN_BUILD_TESTS "Build the FFChan unit / integration test suite" OFF)
option(FFCHAN_STRICT_WARNINGS "Compile with -Wall -Wextra -Wpedantic (GCC/Clang)" OFF)

if(NOT CMAKE_EXPORT_COMPILE_COMMANDS)
  set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE BOOL "Export compile_commands.json for clang-tidy" FORCE)
endif()

# Silence Qt6 QML policy noise and disable unnecessary QML tooling overhead
find_package(Qt6 COMPONENTS Quick QuickControls2 Widgets Qml Multimedia ShaderTools REQUIRED)
find_package(Qt6 COMPONENTS Pdf QUIET)
find_package(Qt6 COMPONENTS Test QUIET)

find_program(FFMPEG_EXECUTABLE NAMES ffmpeg)
if(NOT FFMPEG_EXECUTABLE)
  set(FFMPEG_EXECUTABLE "ffmpeg")
endif()

include(FetchContent)

# ZLIB: prefer system package, fallback to FetchContent (handy for clean Windows CI builds)
find_package(ZLIB QUIET)
if(NOT ZLIB_FOUND)
  set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(SKIP_INSTALL_ALL ON CACHE BOOL "" FORCE)
  FetchContent_Declare(
    zlib
    GIT_REPOSITORY https://github.com/madler/zlib.git
    GIT_TAG        v1.3.1
    GIT_SHALLOW    TRUE
  )
  FetchContent_MakeAvailable(zlib)
  if(TARGET zlibstatic AND NOT TARGET ZLIB::ZLIB)
    add_library(ZLIB::ZLIB ALIAS zlibstatic)
  endif()
endif()

# yaml-cpp: link it statically so the portable Linux tarball does not depend on
# the build machine's libyaml-cpp soname (Ubuntu ships 0.8, Arch 0.9, etc.).
# Set -DFFCHAN_BUNDLE_YAMLCPP=OFF to use a system package instead.
option(FFCHAN_BUNDLE_YAMLCPP "Build and link yaml-cpp statically (portable artifacts)" ON)

set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_CONTRIB OFF CACHE BOOL "" FORCE)
set(YAML_CPP_INSTALL OFF CACHE BOOL "" FORCE)
set(YAML_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

if(FFCHAN_BUNDLE_YAMLCPP)
  FetchContent_Declare(
    yaml-cpp
    GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
    # 0.8.0 declares cmake_minimum_required(VERSION 3.4); CMake 4.x refuses
    # to configure it ("Compatibility with CMake < 3.5 has been removed").
    # 0.9.0 declares 3.5...3.30 and configures cleanly on CMake 4.x.
    GIT_TAG        yaml-cpp-0.9.0
    GIT_SHALLOW    TRUE
  )
  FetchContent_MakeAvailable(yaml-cpp)
else()
  find_package(yaml-cpp QUIET)
  if(NOT yaml-cpp_FOUND)
    FetchContent_Declare(
      yaml-cpp
      GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
      GIT_TAG        yaml-cpp-0.9.0
      GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(yaml-cpp)
  endif()
endif()

# QtAwesome (Font Awesome vector icon provider)
FetchContent_Declare(
  QtAwesome
  GIT_REPOSITORY https://github.com/gamecreature/QtAwesome.git
  GIT_TAG        main
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(QtAwesome)

add_subdirectory(src)

if(FFCHAN_BUILD_TESTS)
  if(NOT TARGET Qt6::Test)
    message(FATAL_ERROR "FFCHAN_BUILD_TESTS=ON requires the Qt6 Test module (install qt6-base-dev / Qt Test).")
  endif()
  enable_testing()
  add_subdirectory(tests)
endif()

cmake_minimum_required(VERSION 3.21)
project(FFChan VERSION 0.2.0 LANGUAGES CXX)

# GNU-style install directories (bin / share / ...) used by the Linux
# distribution packages in packaging/linux. Defined early so src/ can use them.
include(GNUInstallDirs)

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

# The macOS floating widget needs AppKit (transparent NSWindow + native window
# level); that lives in src/app/MacWindowTweaks.mm. Only enabled on Apple hosts
# so a Linux/Windows build never needs an Objective-C++ compiler.
if(APPLE)
  enable_language(OBJCXX)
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
option(FFCHAN_ENABLE_CCACHE "Use ccache for GCC/Clang builds when available" ON)

# Launcher properties must be initialized before creating any targets, including
# FetchContent dependencies. Keep explicit launchers (even empty ones) intact.
# MSVC/clang-cl debug information needs a separate cache-compatible setup.
if(FFCHAN_ENABLE_CCACHE AND CMAKE_GENERATOR MATCHES "Ninja|Makefiles" AND NOT FFCHAN_MSVC_LIKE)
  find_program(FFCHAN_CCACHE_EXECUTABLE NAMES ccache)
  if(FFCHAN_CCACHE_EXECUTABLE)
    foreach(lang IN ITEMS C CXX)
      if(CMAKE_${lang}_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$"
          AND NOT DEFINED CMAKE_${lang}_COMPILER_LAUNCHER)
        set(CMAKE_${lang}_COMPILER_LAUNCHER "${FFCHAN_CCACHE_EXECUTABLE}")
        message(STATUS "ccache enabled for ${lang}: ${FFCHAN_CCACHE_EXECUTABLE}")
      endif()
    endforeach()
  else()
    message(STATUS "ccache not found; building without compiler cache")
  endif()
endif()

if(NOT CMAKE_EXPORT_COMPILE_COMMANDS)
  set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE BOOL "Export compile_commands.json for clang-tidy" FORCE)
endif()

# Silence Qt6 QML policy noise and disable unnecessary QML tooling overhead
find_package(Qt6 COMPONENTS Quick QuickControls2 Widgets Qml Multimedia ShaderTools REQUIRED)
find_package(Qt6 COMPONENTS Pdf QUIET)
find_package(Qt6 COMPONENTS Test QUIET)
if(UNIX)
  # Legacy text encodings (GB18030/GBK/Big5/Shift_JIS/...) go through iconv.
  # Windows builds use the Win32 code-page API instead.
  find_package(Iconv QUIET)
endif()
if(UNIX AND NOT APPLE)
  find_package(KF6WindowSystem QUIET)
  find_package(LayerShellQt QUIET)
  # Optional: Linux taskbar progress uses the Unity LauncherEntry D-Bus API.
  find_package(Qt6 COMPONENTS DBus QUIET)
endif()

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

# Third-party code is not ours to fix, so keep its warnings out of our build log.
# yaml-cpp compiles itself at /W3 on MSVC and then reports C4267 (size_t -> int)
# from src/fptostring.cpp and contrib/dragonbox.h, each with pages of template
# instantiation notes. Appending /W0 after yaml-cpp's own /W3 lets the later
# flag win. System-package (IMPORTED) targets refuse compile options, so skip
# those; -DFFCHAN_BUNDLE_YAMLCPP=OFF users keep the distro's own flags.
if(TARGET yaml-cpp AND FFCHAN_MSVC_LIKE)
  get_target_property(FFCHAN_YAMLCPP_IMPORTED yaml-cpp IMPORTED)
  if(NOT FFCHAN_YAMLCPP_IMPORTED)
    target_compile_options(yaml-cpp PRIVATE /W0)
  endif()
endif()

# QtAwesome (Font Awesome vector icon provider)
# QtAwesome ships unconditional install() rules for its own static library and
# headers. EXCLUDE_FROM_ALL (CMake >= 3.28) keeps them out of `cmake --install`
# so a system install only contains FFChan itself; older CMake versions keep the
# previous behaviour. QtAwesome is still built because FFChan links it.
set(FFCHAN_QTAWESOME_EXCLUDE "")
if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.28")
  set(FFCHAN_QTAWESOME_EXCLUDE EXCLUDE_FROM_ALL)
endif()
FetchContent_Declare(
  QtAwesome
  GIT_REPOSITORY https://github.com/gamecreature/QtAwesome.git
  GIT_TAG        main
  GIT_SHALLOW    TRUE
  ${FFCHAN_QTAWESOME_EXCLUDE}
)
FetchContent_MakeAvailable(QtAwesome)

add_subdirectory(src)

# ---------------------------------------------------------------------------
# Linux install layout for distribution packages (deb / rpm / pacman).
#
# `packaging/linux/build-packages.sh` stages these files with
# `cmake --install` and feeds them to nFPM, so this is the single source of
# truth for the package payload. Keep the paths in sync with
# packaging/linux/nfpm.yaml when adding/removing installed data files.
# ---------------------------------------------------------------------------
if(UNIX AND NOT APPLE)
  install(FILES "${CMAKE_SOURCE_DIR}/packaging/ffchan.desktop"
          DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
  install(FILES "${CMAKE_SOURCE_DIR}/icon.png"
          DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/128x128/apps"
          RENAME ffchan.png)
  install(FILES "${CMAKE_SOURCE_DIR}/LICENSE.md"
          DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/ffchan")
  install(FILES "${CMAKE_SOURCE_DIR}/packaging/FFMPEG_BUNDLE.md"
          DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/ffchan")
endif()

if(FFCHAN_BUILD_TESTS)
  if(NOT TARGET Qt6::Test)
    message(FATAL_ERROR "FFCHAN_BUILD_TESTS=ON requires the Qt6 Test module (install qt6-base-dev / Qt Test).")
  endif()
  enable_testing()
  add_subdirectory(tests)
endif()

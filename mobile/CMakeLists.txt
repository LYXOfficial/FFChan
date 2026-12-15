cmake_minimum_required(VERSION 3.21)
project(FFChanMobile VERSION 0.2.0 LANGUAGES CXX)

# Mobile fork of FFChan. The desktop target lives in ../CMakeLists.txt and is
# intentionally left alone; this project selects only the portable services it
# needs and never links Qt Widgets.
set(FFCHAN_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE PATH "FFChan source root")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Svg QuickDialogs2)
find_package(ZLIB REQUIRED)
qt_standard_project_setup(REQUIRES 6.12)

set(FFCHAN_TEXTCODEC_SOURCES
  "${FFCHAN_ROOT}/src/services/TextCodecService.cpp"
  "${FFCHAN_ROOT}/src/services/textcodec/TextCodecBase.cpp"
  "${FFCHAN_ROOT}/src/services/textcodec/TextCodecBase85.cpp"
  "${FFCHAN_ROOT}/src/services/textcodec/TextCodecCharset.cpp"
  "${FFCHAN_ROOT}/src/services/textcodec/TextCodecEscapes.cpp"
  "${FFCHAN_ROOT}/src/services/textcodec/TextCodecExtra.cpp"
  "${FFCHAN_ROOT}/src/services/textcodec/TextCodecHash.cpp"
  "${FFCHAN_ROOT}/src/services/textcodec/TextCodecRepresentations.cpp"
  "${FFCHAN_ROOT}/src/services/textcodec/TextCodecText.cpp"
)
set(FFCHAN_CORE_SOURCES
  "${FFCHAN_ROOT}/src/core/Localization.cpp"
  "${FFCHAN_ROOT}/src/core/Translator.cpp"
  "${FFCHAN_ROOT}/src/core/ThemeManager.cpp"
)

# Reuse the desktop image and media services rather than reimplementing their
# pipelines. ImageService is fully usable on mobile; FFmpegService supplies the
# probe/argument builders and (for Android now) its QProcess runner.
file(GLOB FFCHAN_IMAGE_SOURCES CONFIGURE_DEPENDS "${FFCHAN_ROOT}/src/services/image/*.cpp")
list(APPEND FFCHAN_IMAGE_SOURCES "${FFCHAN_ROOT}/src/services/ImageService.cpp")
file(GLOB FFCHAN_FFMPEG_SOURCES CONFIGURE_DEPENDS "${FFCHAN_ROOT}/src/services/ffmpeg/*.cpp")
list(APPEND FFCHAN_FFMPEG_SOURCES "${FFCHAN_ROOT}/src/services/FFmpegService.cpp")

qt_add_executable(FFChanMobile
  src/main.cpp
  src/MobileFileBridge.cpp
  src/MobileFileBridge.h
  src/MobileSettingsStub.cpp
  resources.qrc
  ${FFCHAN_CORE_SOURCES}
  ${FFCHAN_TEXTCODEC_SOURCES}
  ${FFCHAN_IMAGE_SOURCES}
  ${FFCHAN_FFMPEG_SOURCES}
)

target_include_directories(FFChanMobile PRIVATE "${FFCHAN_ROOT}/src")
target_compile_definitions(FFChanMobile PRIVATE FFCHAN_MOBILE=1)
target_compile_definitions(FFChanMobile PRIVATE FFCHAN_MOBILE_VERSION="${PROJECT_VERSION}")
target_compile_definitions(FFChanMobile PRIVATE FFCHAN_VERSION_STRING="${PROJECT_VERSION}")

target_link_libraries(FFChanMobile PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Qml
  Qt6::Quick
  Qt6::QuickControls2
  Qt6::QuickDialogs2
  Qt6::Svg
  ZLIB::ZLIB
)

if(NOT ANDROID)
  # glibc provides iconv. The Android NDK declares the iconv interface in
  # bionic's libc, so no extra library is linked there.
  find_package(Iconv QUIET)
  if(Iconv_FOUND)
    target_link_libraries(FFChanMobile PRIVATE Iconv::Iconv)
  endif()
endif()

qt_add_qml_module(FFChanMobile
  URI FFChan.Mobile
  VERSION 1.0
  QML_FILES
    Main.qml
    components/MobileIcon.qml
    components/MobileRail.qml
    components/MobileBottomNav.qml
    components/MobileButton.qml
    components/MobileCard.qml
    components/MobileToggle.qml
    components/MobileSegmented.qml
    components/MobileChoiceField.qml
    components/MobilePageHeader.qml
    components/MobileTextField.qml
    components/ToolCard.qml
    pages/HomePage.qml
    pages/PicturesPage.qml
    pages/VideoPage.qml
    pages/TextCodecPage.qml
    pages/SettingsPage.qml
    pages/TextCodecFormats.qml
)

if(ANDROID)
  # FFmpeg/FFprobe are regular executables. Android only lets us run files in
  # the read-only native library directory (extracted from the APK), so they
  # are packaged under lib*.so names and published through the env variables
  # read by FFmpegService/ImageService.
  set(FFMPEG_ANDROID_DIR "${FFCHAN_ROOT}/dist/ffmpeg/android/${CMAKE_ANDROID_ARCH_ABI}")
  set(FFMPEG_ANDROID_TOOLS
    "${FFMPEG_ANDROID_DIR}/libffmpeg.so"
    "${FFMPEG_ANDROID_DIR}/libffprobe.so")
  foreach(tool IN LISTS FFMPEG_ANDROID_TOOLS)
    if(NOT EXISTS "${tool}")
      message(FATAL_ERROR
        "Missing ${tool}. Run mobile/tools/build-android-ffmpeg.sh with ABI=${CMAKE_ANDROID_ARCH_ABI} first.")
    endif()
  endforeach()
  set_target_properties(FFChanMobile PROPERTIES
    QT_ANDROID_EXTRA_LIBS "${FFMPEG_ANDROID_TOOLS}"
    # Extract native libraries instead of loading them from the APK, so the
    # bundled FFmpeg/FFprobe executables can actually be executed.
    QT_ANDROID_LEGACY_PACKAGING TRUE
  )
endif()

set_target_properties(FFChanMobile PROPERTIES
  QT_ANDROID_PACKAGE_NAME "com.ffchan.mobile"
  QT_ANDROID_APP_NAME "FFChan Mobile"
  QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}"
  QT_ANDROID_VERSION_CODE 2
  QT_ANDROID_TARGET_SDK_VERSION 37
  QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
)

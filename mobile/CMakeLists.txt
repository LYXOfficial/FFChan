cmake_minimum_required(VERSION 3.21)
project(FFChanMobile VERSION 0.1.0 LANGUAGES CXX)

# Mobile fork of FFChan. The desktop target lives in ../CMakeLists.txt and is
# intentionally left alone; this project selects only the portable services it
# needs and never links Qt Widgets.
set(FFCHAN_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE PATH "FFChan source root")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Svg)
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

qt_add_executable(FFChanMobile
  src/main.cpp
  resources.qrc
  ${FFCHAN_CORE_SOURCES}
  ${FFCHAN_TEXTCODEC_SOURCES}
)

target_include_directories(FFChanMobile PRIVATE "${FFCHAN_ROOT}/src")
target_compile_definitions(FFChanMobile PRIVATE FFCHAN_MOBILE=1)
target_compile_definitions(FFChanMobile PRIVATE FFCHAN_MOBILE_VERSION="${PROJECT_VERSION}")

target_link_libraries(FFChanMobile PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Qml
  Qt6::Quick
  Qt6::QuickControls2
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
    components/ToolCard.qml
    pages/HomePage.qml
    pages/TextCodecPage.qml
    pages/SettingsPage.qml
    pages/TextCodecFormats.qml
)

set_target_properties(FFChanMobile PROPERTIES
  QT_ANDROID_PACKAGE_NAME "com.ffchan.mobile"
  QT_ANDROID_APP_NAME "FFChan Mobile"
  QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}"
  QT_ANDROID_VERSION_CODE 1
  QT_ANDROID_TARGET_SDK_VERSION 37
  QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
)

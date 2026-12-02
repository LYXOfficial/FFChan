set(FFCHAN_CORE_SOURCES
  app/Loader.cpp
  app/Loader.h
  app/Settings.cpp
  app/Settings.h
  app/SettingsBridge.cpp
  app/SettingsBridge.h
  core/AppPaths.cpp
  core/AppPaths.h
  core/Sysfetch.cpp
  core/Sysfetch.h
  core/TaskQueueManager.cpp
  core/TaskQueueManager.h
  core/ThemeManager.cpp
  core/ThemeManager.h
  core/Translator.cpp
  core/Translator.h
  core/ZipMini.h
  services/AudioPreviewEngine.cpp
  services/AudioPreviewEngine.h
  services/DocumentService.cpp
  services/DocumentService.h
  services/FFmpegService.cpp
  services/FFmpegService.h
  services/ImageService.cpp
  services/ImageService.h
  services/LinuxFFmpegSetup.cpp
  services/LinuxFFmpegSetup.h
)

# Reusable static library with every application component except main().
# The executable and every test binary link against this so tested code is
# byte-for-byte the code that ships.
add_library(ffchan_core STATIC ${FFCHAN_CORE_SOURCES})

target_include_directories(ffchan_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(ffchan_core PUBLIC
  Qt6::Quick
  Qt6::QuickControls2
  Qt6::Qml
  Qt6::Widgets
  Qt6::Multimedia
  ZLIB::ZLIB
)

if(TARGET Qt6::Pdf)
  target_link_libraries(ffchan_core PUBLIC Qt6::Pdf)
  target_compile_definitions(ffchan_core PUBLIC FFCHAN_HAS_QT_PDF=1)
endif()

if(TARGET QtAwesome::QtAwesome)
  target_link_libraries(ffchan_core PUBLIC QtAwesome::QtAwesome)
elseif(TARGET QtAwesome)
  target_link_libraries(ffchan_core PUBLIC QtAwesome)
endif()

if(TARGET yaml-cpp::yaml-cpp)
  target_link_libraries(ffchan_core PUBLIC yaml-cpp::yaml-cpp)
elseif(TARGET yaml-cpp)
  target_link_libraries(ffchan_core PUBLIC yaml-cpp)
endif()

if(WIN32)
  target_link_libraries(ffchan_core PUBLIC dxgi)
endif()

target_compile_definitions(ffchan_core PUBLIC
  FFCHAN_VERSION_STRING="${FFCHAN_VERSION}")

if(FFCHAN_STRICT_WARNINGS)
  if(FFCHAN_MSVC_LIKE)
    target_compile_options(ffchan_core PRIVATE /W4)
  else()
    target_compile_options(ffchan_core PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endif()

# Size & Performance Optimizations for Release / MinSizeRel builds
if(MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  target_compile_options(ffchan_core PRIVATE
    $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:/Gy /Gw /DNDEBUG>
  )
elseif(FFCHAN_MSVC_LIKE)
  # clang-cl accepts the MSVC codegen flags but not /Gw on every version.
  target_compile_options(ffchan_core PRIVATE
    $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:/Gy /DNDEBUG>
  )
else()
  target_compile_options(ffchan_core PRIVATE
    $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:-ffunction-sections -fdata-sections -fvisibility=hidden -DNDEBUG>
  )
endif()

set(FFCHAN_EXE_SOURCES main.cpp)

if(WIN32 AND EXISTS "${CMAKE_SOURCE_DIR}/icon.ico")
  message(STATUS "Embedding Windows application icon from icon.ico")
  list(APPEND FFCHAN_EXE_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/icon.rc")
endif()

qt_add_executable(FFChan
  ${FFCHAN_EXE_SOURCES}
  qml.qrc
)

qt_add_shaders(FFChan "ffchan_shaders"
  PREFIX "/shaders"
  BASE "${CMAKE_SOURCE_DIR}/shaders"
  FILES "${CMAKE_SOURCE_DIR}/shaders/video_fx.frag"
)

set_target_properties(FFChan PROPERTIES
  OUTPUT_NAME "FFChan"
  WIN32_EXECUTABLE TRUE
  MACOSX_BUNDLE TRUE
)

target_link_libraries(FFChan PRIVATE ffchan_core)

if(FFCHAN_STRICT_WARNINGS)
  if(FFCHAN_MSVC_LIKE)
    target_compile_options(FFChan PRIVATE /W4)
  else()
    target_compile_options(FFChan PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endif()

if(FFCHAN_MSVC_LIKE)
  target_link_options(FFChan PRIVATE
    $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:/OPT:REF /OPT:ICF /INCREMENTAL:NO>
  )
else()
  target_link_options(FFChan PRIVATE
    $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:-Wl,--gc-sections -Wl,--as-needed -s>
  )
endif()

# Enable LTO/IPO when supported in Release/MinSizeRel
if(FFCHAN_ENABLE_LTO)
  include(CheckIPOSupported)
  check_ipo_supported(RESULT ipo_supported OUTPUT ipo_error)
  if(ipo_supported)
    set_property(TARGET ffchan_core PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    set_property(TARGET ffchan_core PROPERTY INTERPROCEDURAL_OPTIMIZATION_MINSIZEREL TRUE)
    set_property(TARGET FFChan PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    set_property(TARGET FFChan PROPERTY INTERPROCEDURAL_OPTIMIZATION_MINSIZEREL TRUE)
  endif()
endif()

set(SOURCES
  main.cpp
  app/Loader.cpp
  app/Loader.h
  app/Settings.cpp
  app/Settings.h
  app/SettingsBridge.cpp
  app/SettingsBridge.h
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
)

if(WIN32 AND EXISTS "${CMAKE_SOURCE_DIR}/icon.ico")
  message(STATUS "Embedding Windows application icon from icon.ico")
  list(APPEND SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/icon.rc")
endif()

qt_add_executable(FFChan
  ${SOURCES}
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

target_include_directories(FFChan PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(FFChan PRIVATE
  Qt6::Quick
  Qt6::QuickControls2
  Qt6::Qml
  Qt6::Widgets
  Qt6::Multimedia
  ZLIB::ZLIB
)

if(TARGET Qt6::Pdf)
  target_link_libraries(FFChan PRIVATE Qt6::Pdf)
  target_compile_definitions(FFChan PRIVATE FFCHAN_HAS_QT_PDF=1)
endif()

if(TARGET QtAwesome::QtAwesome)
  target_link_libraries(FFChan PRIVATE QtAwesome::QtAwesome)
elseif(TARGET QtAwesome)
  target_link_libraries(FFChan PRIVATE QtAwesome)
endif()

if(TARGET yaml-cpp::yaml-cpp)
  target_link_libraries(FFChan PRIVATE yaml-cpp::yaml-cpp)
elseif(TARGET yaml-cpp)
  target_link_libraries(FFChan PRIVATE yaml-cpp)
endif()

if(WIN32)
  target_link_libraries(FFChan PRIVATE dxgi)
endif()

# Size & Performance Optimizations for Release / MinSizeRel builds
if(MSVC)
  target_compile_options(FFChan PRIVATE
    $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:/Gy /Gw /DNDEBUG>
  )
  target_link_options(FFChan PRIVATE
    $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:/OPT:REF /OPT:ICF /INCREMENTAL:NO>
  )
else()
  target_compile_options(FFChan PRIVATE
    $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:-ffunction-sections -fdata-sections -fvisibility=hidden -DNDEBUG>
  )
  target_link_options(FFChan PRIVATE
    $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:-Wl,--gc-sections -Wl,--as-needed -s>
  )
endif()

# Enable LTO/IPO when supported in Release/MinSizeRel
if(FFCHAN_ENABLE_LTO)
  include(CheckIPOSupported)
  check_ipo_supported(RESULT ipo_supported OUTPUT ipo_error)
  if(ipo_supported)
    set_property(TARGET FFChan PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    set_property(TARGET FFChan PROPERTY INTERPROCEDURAL_OPTIMIZATION_MINSIZEREL TRUE)
  endif()
endif()

target_compile_definitions(FFChan PRIVATE
  FFCHAN_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
  FFCHAN_VERSION_MINOR=${PROJECT_VERSION_MINOR})

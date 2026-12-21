set(FFCHAN_CORE_SOURCES
  app/AppShell.cpp
  app/AppShell.h
  app/AppShellLayerWidget.cpp
  app/AppShellWidget.cpp
  app/AppShellWidgetInternal.h
  app/FaIconRegistry.cpp
  app/FaIconRegistry.h
  app/Loader.cpp
  app/Loader.h
  app/Settings.cpp
  app/Settings.h
  app/settings/SettingsInternals.h
  app/settings/SettingsStore.h
  app/settings/SettingsYaml.cpp
  app/SettingsBridge.cpp
  app/SettingsBridge.h
  app/TaskbarProgress.cpp
  app/TaskbarProgress.h
  app/WindowShadow.cpp
  app/WindowShadow.h
  core/AppPaths.cpp
  core/AppPaths.h
  core/Localization.cpp
  core/Localization.h
  core/ShellIntegration.cpp
  core/ShellIntegration.h
  core/shell/ShellCli.cpp
  core/shell/ShellCli.h
  core/shell/LinuxContextMenu.cpp
  core/shell/LinuxContextMenu.h
  core/shell/LinuxMenuFiles.cpp
  core/shell/LinuxMenuFiles.h
  core/shell/DesktopShortcut.cpp
  core/shell/OpenWithRegistry.cpp
  core/shell/OpenWithRegistry.h
  core/shell/OpenWithRegistryInternal.h
  core/shell/ShellRegistry.cpp
  core/shell/ShellRegistry.h
  core/shell/Win11ShellPackage.cpp
  core/shell/Win11ShellPackage.h
  core/Sysfetch.cpp
  core/Sysfetch.h
  core/sysfetch/FFmpegDiscovery.cpp
  core/sysfetch/OutputNaming.cpp
  core/sysfetch/SystemAppearance.cpp
  core/TaskQueueManager.cpp
  core/TaskQueueManager.h
  core/queue/QueueApi.cpp
  core/queue/QueueHistory.cpp
  core/queue/QueueJobs.cpp
  core/queue/QueueLimits.h
  core/queue/QueueOutput.cpp
  core/ThemeManager.cpp
  core/ThemeManager.h
  core/Translator.cpp
  core/Translator.h
  core/ZipMini.h
  services/AudioPreviewEngine.cpp
  services/AudioPreviewEngine.h
  services/CodeShotService.cpp
  services/CodeShotService.h
  services/codeshot/CodeFileTypes.cpp
  services/codeshot/CodeFonts.cpp
  services/codeshot/CodeHighlightLibrary.cpp
  services/codeshot/CodeLanguage.cpp
  services/codeshot/CodeLayout.cpp
  services/codeshot/CodeLexer.cpp
  services/codeshot/CodeLexerGeneric.cpp
  services/codeshot/CodePaging.cpp
  services/codeshot/CodeRender.cpp
  services/codeshot/CodeShotInternal.h
  services/codeshot/CodeTheme.cpp
  services/DocumentService.cpp
  services/DocumentService.h
  services/document/DocumentConvert.cpp
  services/document/DocumentConvertEngines.cpp
  services/document/DocumentCompose.h
  services/document/DocumentComposeCommon.cpp
  services/document/DocumentEngineInstall.cpp
  services/document/DocumentEngineProbe.cpp
  services/document/DocumentEnginesCli.cpp
  services/document/DocumentEnginesWineWps.cpp
  services/document/DocumentFormats.cpp
  services/document/DocumentImageToPdf.cpp
  services/document/DocumentInternals.h
  services/document/DocumentMatrixHandout.cpp
  services/document/DocumentComposePreview.cpp
  services/document/DocumentNative.cpp
  services/document/DocumentMobi.cpp
  services/document/DocumentOdfEpub.cpp
  services/document/DocumentOfd.cpp
  services/document/ofd/OfdExport.cpp
  services/document/ofd/OfdModel.h
  services/document/ofd/OfdPackage.cpp
  services/document/ofd/OfdPackage.h
  services/document/ofd/OfdPackageInternal.h
  services/document/ofd/OfdPackageRes.cpp
  services/document/ofd/OfdPathUtil.cpp
  services/document/ofd/OfdRenderer.cpp
  services/document/ofd/OfdRenderer.h
  services/document/ofd/OfdTextExtractor.cpp
  services/document/ofd/OfdTextExtractor.h
  services/document/ofd/OfdWriter.cpp
  services/document/ofd/OfdWriter.h
  services/document/DocumentOoxml.cpp
  services/document/DocumentOoxmlSheet.cpp
  services/document/DocumentPdf.cpp
  services/document/DocumentPdfMetadata.cpp
  services/document/DocumentPdfMetadata.h
  services/document/DocumentPdfMetadataInternal.h
  services/document/DocumentPdfMetadataParse.cpp
  services/document/DocumentPdfMetadataWrite.cpp
  services/document/DocumentPdfStitch.cpp
  services/document/DocumentPdfExport.cpp
  services/document/DocumentPdfPageRender.cpp
  services/document/DocumentPdfPageRender.h
  services/document/DocumentPreview.cpp
  services/document/DocumentRtfLegacy.cpp
  services/document/DocumentServiceCore.cpp
  services/document/DocumentStaging.cpp
  services/document/DocumentTableUtil.cpp
  services/document/DocumentTextUtil.cpp
  services/document/DocumentXps.cpp
  services/ffmpeg/FfmpegAudioArgs.cpp
  services/ffmpeg/FfmpegCapabilities.cpp
  services/ffmpeg/FfmpegCapabilityProbe.cpp
  services/ffmpeg/FfmpegCapture.cpp
  services/ffmpeg/FfmpegCodecMatrix.cpp
  services/ffmpeg/FfmpegCodecMeta.cpp
  services/ffmpeg/FfmpegCompatProxy.cpp
  services/ffmpeg/FfmpegFilters.cpp
  services/ffmpeg/FfmpegHwAccel.cpp
  services/ffmpeg/FfmpegMuxArgs.cpp
  services/ffmpeg/FfmpegPathResolver.cpp
  services/ffmpeg/FfmpegPreviewClip.cpp
  services/ffmpeg/FfmpegProbe.cpp
  services/ffmpeg/FfmpegRetroTune.cpp
  services/ffmpeg/FfmpegRetroTune.h
  services/ffmpeg/FfmpegSubtitleStyle.cpp
  services/ffmpeg/FfmpegSubtitleStyle.h
  services/ffmpeg/FfmpegSubtitles.cpp
  services/ffmpeg/FfmpegTranscode.cpp
  services/ffmpeg/FfmpegTranscodeInternal.h
  services/ffmpeg/FfmpegUtils.cpp
  services/ffmpeg/FfmpegUtils.h
  services/ffmpeg/FfmpegValidation.cpp
  services/ffmpeg/FfmpegVideoArgs.cpp
  services/FFmpegService.cpp
  services/FFmpegService.h
  services/ImageService.cpp
  services/ImageService.h
  services/image/ImageAdjustments.cpp
  services/image/ImageContainer.cpp
  services/image/ImageContainer.h
  services/image/ImageDecode.cpp
  services/image/ImageExif.cpp
  services/image/ImageExif.h
  services/image/ImageExifAuxiliary.cpp
  services/image/ImageExifCommon.cpp
  services/image/ImageExifDocument.cpp
  services/image/ImageExifFormat.cpp
  services/image/ImageExifInternal.h
  services/image/ImageExifIo.cpp
  services/image/ImageExifIsobmff.cpp
  services/image/ImageExifIsobmffAux.cpp
  services/image/ImageExifIsobmffInternal.h
  services/image/ImageExifIsobmffWrite.cpp
  services/image/ImageExifJpeg.cpp
  services/image/ImageExifPng.cpp
  services/image/ImageExifRawEdit.cpp
  services/image/ImageExifTiffInject.cpp
  services/image/ImageExifWebp.cpp
  services/image/ImageExport.cpp
  services/image/ImageExportInternal.h
  services/image/ImageExportPlan.cpp
  services/image/ImageExportSupport.cpp
  services/image/ImageHeic.cpp
  services/image/ImageHeicMux.cpp
  services/image/ImageHeicMux.h
  services/image/ImageIco.cpp
  services/image/ImageInternal.cpp
  services/image/ImageInternal.h
  services/image/ImageMatting.cpp
  services/image/ImageMattingBrush.cpp
  services/image/ImagePipeline.cpp
  services/image/ImageResize.cpp
  services/image/ImageTransform.cpp
  services/LinuxFFmpegSetup.cpp
  services/LinuxFFmpegSetup.h
  services/TextCodecService.cpp
  services/TextCodecService.h
  services/textcodec/TextCodecBase.cpp
  services/textcodec/TextCodecBase85.cpp
  services/textcodec/TextCodecCharset.cpp
  services/textcodec/TextCodecCharset.h
  services/textcodec/TextCodecEscapes.cpp
  services/textcodec/TextCodecHash.cpp
  services/textcodec/TextCodecHelpers.h
  services/textcodec/TextCodecExtra.cpp
  services/textcodec/TextCodecInternal.h
  services/textcodec/TextCodecRepresentations.cpp
  services/textcodec/TextCodecText.cpp
  services/linuxsetup/SetupDetect.cpp
  services/linuxsetup/SetupDistro.cpp
  services/linuxsetup/SetupDownloadLinux.cpp
  services/linuxsetup/SetupDownloadWindows.cpp
  services/linuxsetup/SetupInstall.cpp
  services/linuxsetup/SetupInternal.h
  services/linuxsetup/SetupMac.cpp
  services/linuxsetup/SetupSources.cpp
  services/linuxsetup/SetupWinget.cpp
)

# Vendored, MIT-licensed ZIP implementation (miniz 3.0.2, third_party/miniz).
# Kept as real C sources: the lint C++ pass only inspects files under src/, and
# compiling them as C keeps the C++ warning strictness off third-party code.
set(FFCHAN_MINIZ_DIR "${CMAKE_SOURCE_DIR}/third_party/miniz")
set(FFCHAN_MINIZ_SOURCES
  "${FFCHAN_MINIZ_DIR}/miniz.c"
  "${FFCHAN_MINIZ_DIR}/miniz_tdef.c"
  "${FFCHAN_MINIZ_DIR}/miniz_tinfl.c"
  "${FFCHAN_MINIZ_DIR}/miniz_zip.c"
)
if(FFCHAN_MSVC_LIKE)
  set_source_files_properties(${FFCHAN_MINIZ_SOURCES} PROPERTIES
    COMPILE_OPTIONS "/w"
    COMPILE_DEFINITIONS "MINIZ_NO_STDIO")
else()
  set_source_files_properties(${FFCHAN_MINIZ_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-w"
    COMPILE_DEFINITIONS "MINIZ_NO_STDIO")
endif()

# Vendored QSourceHighlite (MIT) — syntax highlighting data/engine used by the
# code-shot renderer. Compiled with warnings off like other third-party code.
set(FFCHAN_QSOURCEHIGHLITE_DIR "${CMAKE_SOURCE_DIR}/third_party/qsourcehighlite")
set(FFCHAN_QSOURCEHIGHLITE_SOURCES
  "${FFCHAN_QSOURCEHIGHLITE_DIR}/qsourcehighliter.cpp"
  "${FFCHAN_QSOURCEHIGHLITE_DIR}/languagedata.cpp"
  "${FFCHAN_QSOURCEHIGHLITE_DIR}/qsourcehighliterthemes.cpp"
)
if(FFCHAN_MSVC_LIKE)
  set_source_files_properties(${FFCHAN_QSOURCEHIGHLITE_SOURCES} PROPERTIES COMPILE_OPTIONS "/w")
else()
  set_source_files_properties(${FFCHAN_QSOURCEHIGHLITE_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")
endif()

# Vendored, LGPL-3.0-or-later Kindle/MOBI parser (libmobi 0.12, third_party/libmobi).
# Its DRM module (encryption.c/sha1.c/randombytes.c) is not vendored: FFChan only reads
# DRM-free files. Compression uses the zlib we already link instead of libmobi's bundled
# miniz, which would clash with third_party/miniz on the mz_* symbols. See the README there.
set(FFCHAN_LIBMOBI_DIR "${CMAKE_SOURCE_DIR}/third_party/libmobi")
set(FFCHAN_LIBMOBI_SOURCES
  "${FFCHAN_LIBMOBI_DIR}/buffer.c"
  "${FFCHAN_LIBMOBI_DIR}/compression.c"
  "${FFCHAN_LIBMOBI_DIR}/debug.c"
  "${FFCHAN_LIBMOBI_DIR}/index.c"
  "${FFCHAN_LIBMOBI_DIR}/memory.c"
  "${FFCHAN_LIBMOBI_DIR}/meta.c"
  "${FFCHAN_LIBMOBI_DIR}/opf.c"
  "${FFCHAN_LIBMOBI_DIR}/parse_rawml.c"
  "${FFCHAN_LIBMOBI_DIR}/read.c"
  "${FFCHAN_LIBMOBI_DIR}/structure.c"
  "${FFCHAN_LIBMOBI_DIR}/util.c"
  "${FFCHAN_LIBMOBI_DIR}/write.c"
  "${FFCHAN_LIBMOBI_DIR}/xmlwriter.c"
)
if(FFCHAN_MSVC_LIKE)
  set_source_files_properties(${FFCHAN_LIBMOBI_SOURCES} PROPERTIES
    COMPILE_OPTIONS "/w"
    COMPILE_DEFINITIONS "USE_XMLWRITER")
else()
  set_source_files_properties(${FFCHAN_LIBMOBI_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-w"
    COMPILE_DEFINITIONS "USE_XMLWRITER")
endif()

# Reusable static library with every application component except main().
# The executable and every test binary link against this so tested code is
# byte-for-byte the code that ships.
add_library(ffchan_core STATIC ${FFCHAN_CORE_SOURCES} ${FFCHAN_MINIZ_SOURCES} ${FFCHAN_QSOURCEHIGHLITE_SOURCES}
  ${FFCHAN_LIBMOBI_SOURCES})

if(APPLE)
  # AppKit bridge for the floating widget: transparent NSWindow + native window
  # level (see app/MacWindowTweaks.mm). Objective-C++ is only enabled on Apple
  # hosts, so this never affects a Linux or Windows build.
  target_sources(ffchan_core PRIVATE
    app/MacWindowTweaks.mm app/MacWindowTweaks.h
    app/MacTrayIcon.mm app/MacTrayIcon.h)
  target_link_libraries(ffchan_core PUBLIC "-framework Cocoa" "-framework CoreServices")
endif()

target_include_directories(ffchan_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${FFCHAN_MINIZ_DIR}
  ${FFCHAN_QSOURCEHIGHLITE_DIR}
  ${FFCHAN_LIBMOBI_DIR})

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
  # ole32/uuid: ITaskbarList3 (taskbar progress) COM class and GUIDs; shell32: SHOpenFolderAndSelectItems.
  target_link_libraries(ffchan_core PUBLIC dxgi ole32 shell32 uuid)
endif()

if(Iconv_FOUND)
  target_link_libraries(ffchan_core PUBLIC Iconv::Iconv)
  target_compile_definitions(ffchan_core PUBLIC FFCHAN_HAVE_ICONV=1)
endif()

if(TARGET Qt6::DBus)
  # Linux taskbar progress: com.canonical.Unity.LauncherEntry on the session bus.
  target_link_libraries(ffchan_core PUBLIC Qt6::DBus)
  target_compile_definitions(ffchan_core PUBLIC FFCHAN_HAVE_DBUS=1)
endif()

if(TARGET KF6::WindowSystem)
  target_link_libraries(ffchan_core PUBLIC KF6::WindowSystem)
  target_compile_definitions(ffchan_core PUBLIC FFCHAN_HAVE_KWINDOWSHADOW=1)
endif()

if(TARGET LayerShellQt::Interface)
  target_link_libraries(ffchan_core PUBLIC LayerShellQt::Interface)
  target_compile_definitions(ffchan_core PUBLIC FFCHAN_HAVE_LAYERSHELLQT=1)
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

# macOS: the icon has to live in FFChan.app/Contents/Resources, otherwise the
# bundle falls back to the generic application icon. The .icns is checked in
# (packaging/macos/FFChan.icns) so no icnsutil/iconutil step is needed at build
# time — a missing tool would otherwise break the whole build.
if(APPLE AND EXISTS "${CMAKE_SOURCE_DIR}/packaging/macos/FFChan.icns")
  message(STATUS "Bundling macOS app icon from packaging/macos/FFChan.icns")
  list(APPEND FFCHAN_EXE_SOURCES "${CMAKE_SOURCE_DIR}/packaging/macos/FFChan.icns")
  set_source_files_properties("${CMAKE_SOURCE_DIR}/packaging/macos/FFChan.icns" PROPERTIES
    MACOSX_PACKAGE_LOCATION "Resources")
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

# macOS bundle metadata (see packaging/macos/README.md).
# CFBundleVersion must stay numeric, so it uses the CMake project version
# (0.2.0) rather than FFCHAN_VERSION, which is "v.dev" for local builds.
if(APPLE)
  set_target_properties(FFChan PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/packaging/macos/Info.plist.in"
    MACOSX_BUNDLE_BUNDLE_NAME "FFChan"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.ffchan.FFChan"
    MACOSX_BUNDLE_ICON_FILE "FFChan.icns"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_COPYRIGHT "MIT License"
  )
endif()

# Windows 11 context-menu handler. Explorer loads this in-process COM DLL for
# the modern menu (the classic menu uses plain registry verbs written by
# FFChan.exe). It runs inside explorer.exe, so it stays dependency-free: no Qt,
# a static runtime, and it lives next to FFChan.exe.
if(WIN32)
  add_library(ffchan_shell MODULE shell/FFChanShell.cpp shell/FFChanShell.def)
  set_target_properties(ffchan_shell PROPERTIES
    PREFIX ""
    OUTPUT_NAME "FFChanShell"
    SUFFIX ".dll"
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
  )
  target_link_libraries(ffchan_shell PRIVATE ole32 shell32 advapi32)
  if(NOT FFCHAN_MSVC_LIKE)
    target_compile_options(ffchan_shell PRIVATE -fno-exceptions -fno-rtti)
    target_link_options(ffchan_shell PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
  if(FFCHAN_STRICT_WARNINGS)
    if(FFCHAN_MSVC_LIKE)
      target_compile_options(ffchan_shell PRIVATE /W4)
    else()
      target_compile_options(ffchan_shell PRIVATE -Wall -Wextra -Wpedantic)
    endif()
  endif()
endif()

target_link_libraries(FFChan PRIVATE ffchan_core)

# System install rule used by the Linux distribution packages (see
# packaging/linux). Data files (desktop entry, icon, license, docs) are
# installed from the top-level CMakeLists.txt. On macOS RUNTIME covers the
# executable and BUNDLE the .app wrapper that has to be installed as a whole.
install(TARGETS FFChan
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
        BUNDLE DESTINATION "${CMAKE_INSTALL_BINDIR}")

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
elseif(APPLE)
  # ld64 has neither --gc-sections nor --as-needed (GNU ld only) and `-s` would
  # strip the symbol table out of crash reports; -dead_strip is the macOS
  # equivalent of the section garbage collection above.
  target_link_options(FFChan PRIVATE
    $<$<OR:$<CONFIG:Release>,$<CONFIG:MinSizeRel>>:-Wl,-dead_strip>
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

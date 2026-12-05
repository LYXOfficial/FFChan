# Test suite for FFChan.
#
# Layout
#   unit/tst_*.cpp   Qt Test binaries linking ffchan_core (no GUI required)
#   gui/tst_*.cpp    Qt Test binaries that boot the real QML engine (offscreen)
#   e2e/test_*.sh    End-to-end shell tests (real ffmpeg, real media files)
#
# Run everything with:  ctest --test-dir build-tests --output-on-failure

set(FFCHAN_TEST_FIXTURES_DIR "${CMAKE_BINARY_DIR}/test-fixtures")
set(FFCHAN_TEST_ENV
  "QT_QPA_PLATFORM=offscreen"
  "QT_QUICK_BACKEND=software"
  "QT_FORCE_STDERR_LOGGING=1"
  "QT_LOGGING_RULES=qt.qml.binding.removal.info=false"
  "FFCHAN_TEST_FIXTURES=${FFCHAN_TEST_FIXTURES_DIR}"
  "FFCHAN_FFMPEG=${FFMPEG_EXECUTABLE}"
  # Service-layer messages (Localization.h) load their catalogue from here.
  "FFCHAN_TRANSLATION_DIR=${CMAKE_SOURCE_DIR}/translations"
  # Never route test audio to the developer's real speakers.
  "PULSE_SERVER=unix:/nonexistent-ffchan-qa"
  "PIPEWIRE_REMOTE=ffchan-qa-no-audio"
  "ALSA_CONFIG_PATH=${CMAKE_CURRENT_SOURCE_DIR}/support/alsa-null.conf"
)

# ---------------------------------------------------------------------------
# Media fixtures (generated once, reused by every test through CTest fixtures)
# ---------------------------------------------------------------------------
if(NOT WIN32)
  add_test(NAME fixtures_setup
           COMMAND "${CMAKE_COMMAND}" -E env
                   "FFMPEG=${FFMPEG_EXECUTABLE}"
                   bash "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/generate_fixtures.sh"
                   "${FFCHAN_TEST_FIXTURES_DIR}")
  set_tests_properties(fixtures_setup PROPERTIES
    FIXTURES_SETUP ffchan_fixtures
    TIMEOUT 300
    LABELS "fixtures")
  set(FFCHAN_FIXTURE_PROPS "FIXTURES_REQUIRED;ffchan_fixtures")
else()
  set(FFCHAN_FIXTURE_PROPS "")
endif()
set(FFCHAN_TEST_TARGETS "")

# ---------------------------------------------------------------------------
# Unit tests: one executable per tests/unit/tst_*.cpp
# ---------------------------------------------------------------------------
file(GLOB FFCHAN_UNIT_TESTS CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/unit/tst_*.cpp")

foreach(test_src ${FFCHAN_UNIT_TESTS})
  get_filename_component(test_name "${test_src}" NAME_WE)
  add_executable(${test_name} "${test_src}")
  target_link_libraries(${test_name} PRIVATE ffchan_core Qt6::Test)
  target_include_directories(${test_name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
  target_compile_definitions(${test_name} PRIVATE
    FFCHAN_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    FFCHAN_TEST_FIXTURES_DIR="${FFCHAN_TEST_FIXTURES_DIR}"
    FFCHAN_TEST_QML_DIR="${CMAKE_SOURCE_DIR}/qml")
  add_test(NAME ${test_name} COMMAND ${test_name})
  set_tests_properties(${test_name} PROPERTIES
    ${FFCHAN_FIXTURE_PROPS}
    TIMEOUT 300
    ENVIRONMENT "${FFCHAN_TEST_ENV}"
    LABELS "unit")
  list(APPEND FFCHAN_TEST_TARGETS ${test_name})
endforeach()

# Real-ffmpeg format/document matrices legitimately take many minutes on slow
# hosts and were false-failing against the generic 300 s unit budget.
foreach(slow_test tst_codec_matrix tst_document_service)
  if(TARGET ${slow_test})
    set_tests_properties(${slow_test} PROPERTIES TIMEOUT 1800)
    # Qt Test's internal per-slot timer defaults to 300 s and aborts before CTest's 1800 s budget.
    set_property(TEST ${slow_test} APPEND PROPERTY ENVIRONMENT "QTEST_FUNCTION_TIMEOUT=1800000")
  endif()
endforeach()

# ---------------------------------------------------------------------------
# GUI/QML tests: one executable per tests/gui/tst_*.cpp (links the real qrc)
# ---------------------------------------------------------------------------
file(GLOB FFCHAN_GUI_TESTS CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/gui/tst_*.cpp")

foreach(test_src ${FFCHAN_GUI_TESTS})
  get_filename_component(test_name "${test_src}" NAME_WE)
  qt_add_executable(${test_name} "${test_src}" "${CMAKE_SOURCE_DIR}/src/qml.qrc")
  qt_add_shaders(${test_name} "${test_name}_shaders"
    PREFIX "/shaders"
    BASE "${CMAKE_SOURCE_DIR}/shaders"
    FILES "${CMAKE_SOURCE_DIR}/shaders/video_fx.frag")
  target_link_libraries(${test_name} PRIVATE ffchan_core Qt6::Test)
  target_include_directories(${test_name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
  target_compile_definitions(${test_name} PRIVATE
    FFCHAN_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    FFCHAN_TEST_FIXTURES_DIR="${FFCHAN_TEST_FIXTURES_DIR}"
    FFCHAN_TEST_QML_DIR="${CMAKE_SOURCE_DIR}/qml")
  add_test(NAME ${test_name} COMMAND ${test_name})
  set_tests_properties(${test_name} PROPERTIES
    ${FFCHAN_FIXTURE_PROPS}
    TIMEOUT 600
    ENVIRONMENT "${FFCHAN_TEST_ENV}"
    LABELS "gui")
  list(APPEND FFCHAN_TEST_TARGETS ${test_name})
endforeach()

# ---------------------------------------------------------------------------
# End-to-end shell tests: one CTest entry per tests/e2e/test_*.sh
# ---------------------------------------------------------------------------
if(NOT WIN32)
  file(GLOB FFCHAN_E2E_TESTS CONFIGURE_DEPENDS
       "${CMAKE_CURRENT_SOURCE_DIR}/e2e/test_*.sh")
  foreach(test_script ${FFCHAN_E2E_TESTS})
    get_filename_component(test_name "${test_script}" NAME_WE)
    add_test(NAME "e2e_${test_name}"
             COMMAND bash "${test_script}" "${FFCHAN_TEST_FIXTURES_DIR}")
    set_tests_properties("e2e_${test_name}" PROPERTIES
      ${FFCHAN_FIXTURE_PROPS}
      TIMEOUT 900
      ENVIRONMENT "FFCHAN_SOURCE_DIR=${CMAKE_SOURCE_DIR};FFCHAN_BINARY=$<TARGET_FILE:FFChan>;PULSE_SERVER=unix:/nonexistent-ffchan-qa;PIPEWIRE_REMOTE=ffchan-qa-no-audio;ALSA_CONFIG_PATH=${CMAKE_CURRENT_SOURCE_DIR}/support/alsa-null.conf"
      LABELS "e2e")
  endforeach()
endif()

# Convenience: `cmake --build <dir> --target check` builds all tests and runs ctest.
add_custom_target(check
  COMMAND "${CMAKE_CTEST_COMMAND}" --output-on-failure
  DEPENDS ffchan_core FFChan ${FFCHAN_TEST_TARGETS}
  COMMENT "Running the FFChan test suite (ctest)")

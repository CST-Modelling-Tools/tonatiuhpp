include(FetchContent)

find_package(GTest CONFIG QUIET)

if(NOT GTest_FOUND)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.14.0
    GIT_SHALLOW TRUE
  )
  FetchContent_MakeAvailable(googletest)
endif()

include(GoogleTest)

# All standard test families require these fixtures and the Python comparator.
# Missing prerequisites must fail configuration rather than silently drop CTests.
find_package(Python3 COMPONENTS Interpreter REQUIRED)
foreach(_tonatiuhpp_required_fixture IN ITEMS
    "${CMAKE_CURRENT_LIST_DIR}/../examples/benchmarks/cylinder.tnhpp"
    "${CMAKE_CURRENT_LIST_DIR}/scientific/fixtures/one-axis-tracker.tnhpp"
    "${CMAKE_CURRENT_LIST_DIR}/scientific/fixtures/specular-two-reflections.tnhpp"
    "${CMAKE_CURRENT_LIST_DIR}/../examples/benchmarks/benchmark_heliostat_field_v1.tnhpp"
    "${CMAKE_CURRENT_LIST_DIR}/../examples/benchmarks/benchmark_config_v2.example.json")
  if(NOT EXISTS "${_tonatiuhpp_required_fixture}")
    message(FATAL_ERROR "Required CTest fixture is missing: ${_tonatiuhpp_required_fixture}")
  endif()
endforeach()

add_subdirectory(unit/libraries/math)
add_subdirectory(unit/kernel/random)
add_subdirectory(scientific)

set(TONATIUHPP_ENABLE_HEADLESS_SMOKE_TESTS ON)

if(NOT "${TONATIUHPP_TEST_EXECUTABLE}" STREQUAL "")
  if(IS_ABSOLUTE "${TONATIUHPP_TEST_EXECUTABLE}")
    set(TONATIUHPP_TEST_EXE "${TONATIUHPP_TEST_EXECUTABLE}")
  else()
    get_filename_component(TONATIUHPP_TEST_EXE
      "${TONATIUHPP_TEST_EXECUTABLE}"
      ABSOLUTE
      BASE_DIR "${CMAKE_BINARY_DIR}"
    )
  endif()
  get_filename_component(TONATIUHPP_TEST_WORKING_DIR "${TONATIUHPP_TEST_EXE}" DIRECTORY)
  message(STATUS "Headless CTest smoke tests will use TONATIUHPP_TEST_EXECUTABLE: ${TONATIUHPP_TEST_EXE}")
else()
  if(NOT TARGET tonatiuhpp-cli)
    message(FATAL_ERROR "The tonatiuhpp-cli target must exist before enabling build-tree tests.")
  endif()

  # Generator expressions resolve the configured Release executable on
  # multi-config MSVC builds as well as Ninja/Linux/macOS builds.
  set(TONATIUHPP_TEST_EXE "$<TARGET_FILE:tonatiuhpp-cli>")
  set(TONATIUHPP_TEST_WORKING_DIR "$<TARGET_FILE_DIR:tonatiuhpp-cli>")
  message(STATUS "Headless CTest smoke tests use the build-tree tonatiuhpp-cli target.")
endif()

function(tonatiuhpp_set_headless_test_properties test_name)
  set_tests_properties("${test_name}" PROPERTIES
    LABELS "headless;smoke"
    TIMEOUT 120
    WORKING_DIRECTORY "${TONATIUHPP_TEST_WORKING_DIR}"
  )
endfunction()

# Included registrations share this directory's CMake scope, binary root and
# existing fixture paths. Included files use TONATIUHPP_TESTS_ROOT for
# source paths, not their own CMAKE_CURRENT_LIST_DIR.
set(TONATIUHPP_TESTS_ROOT "${CMAKE_CURRENT_LIST_DIR}")
if(TONATIUHPP_ENABLE_HEADLESS_SMOKE_TESTS)
  include("${TONATIUHPP_TESTS_ROOT}/integration/cli/CTest.cmake")
  include("${TONATIUHPP_TESTS_ROOT}/integration/scientific/CTest.cmake")
  # A deliberately small, measured quick-check tier; the existing "smoke"
  # label includes extended scientific regressions and is not equivalent.
  set_tests_properties(headless.help headless.invalid_arguments PROPERTIES
    LABELS "headless;smoke;fast")
endif()

include("${TONATIUHPP_TESTS_ROOT}/integration/cli/ProcessRepeatability.cmake")
include("${TONATIUHPP_TESTS_ROOT}/architecture/CTest.cmake")

add_test(NAME headless.update_commands
  COMMAND "${Python3_EXECUTABLE}"
    "${TONATIUHPP_TESTS_ROOT}/integration/cli/cli_update_smoke.py"
    --cli "${TONATIUHPP_TEST_EXE}")
set_tests_properties(headless.update_commands PROPERTIES
  LABELS "headless;fast;smoke" TIMEOUT 45)

# Exercise the shared updater against a controlled subprocess, without network
# access or a real installation. The regular app still discovers MaintenanceTool.
add_executable(tonatiuhpp_update_service_tests
  integration/cli/IfwUpdateServiceTests.cpp
  ../source/application/updater/IfwUpdateService.cpp
  ../source/application/updater/IfwUpdateService.h)
set_target_properties(tonatiuhpp_update_service_tests PROPERTIES AUTOMOC ON)
target_include_directories(tonatiuhpp_update_service_tests PRIVATE
  ../source/application/updater)
target_link_libraries(tonatiuhpp_update_service_tests PRIVATE Qt6::Core)
add_test(NAME headless.update_service COMMAND tonatiuhpp_update_service_tests)
set_tests_properties(headless.update_service PROPERTIES
  LABELS "headless;regression" TIMEOUT 120
  WORKING_DIRECTORY "$<TARGET_FILE_DIR:tonatiuhpp_update_service_tests>")

# Native desktop file-open event classification requires QtGui types only;
# no display, widgets, scientific kernel or SoQt initialization.
add_executable(tonatiuhpp_desktop_file_open_tests
  integration/desktop/DesktopFileOpenRequestsTests.cpp)
target_include_directories(tonatiuhpp_desktop_file_open_tests PRIVATE
  ../source/application/desktop)
target_link_libraries(tonatiuhpp_desktop_file_open_tests PRIVATE Qt6::Gui)
add_test(NAME desktop.file_open_requests COMMAND tonatiuhpp_desktop_file_open_tests)
set_tests_properties(desktop.file_open_requests PROPERTIES
  LABELS "regression" TIMEOUT 30
  WORKING_DIRECTORY "$<TARGET_FILE_DIR:tonatiuhpp_desktop_file_open_tests>")

# Real Qt/SoQt/OpenGL GUI workflows require an actual display. Keep the
# accepted 180/179 default build-tree CTest inventory stable until each runner
# has demonstrated native graphics support.
option(TONATIUHPP_ENABLE_NATIVE_GUI_ACCEPTANCE
  "Register real display-backed GUI scientific acceptance tests" OFF)
option(TONATIUHPP_GUI_ACCEPTANCE_USE_XVFB
  "Launch opt-in native GUI acceptance inside Linux xvfb-run (requires GLX)" OFF)
if(TONATIUHPP_ENABLE_NATIVE_GUI_ACCEPTANCE)
  include("${TONATIUHPP_TESTS_ROOT}/integration/gui/CTest.cmake")
endif()

# Opt-in M3.3.1 extraction experiment. No production binary or installer
# links this target; the normal CTest inventory remains unchanged.
option(TONATIUHPP_ENABLE_RENDERER_EXTRACTION
  "Build the experimental read-only scene snapshot exporter and tests" OFF)
if(TONATIUHPP_ENABLE_RENDERER_EXTRACTION)
  add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../experiments/renderer/native"
                   "${CMAKE_CURRENT_BINARY_DIR}/renderer-native")
endif()

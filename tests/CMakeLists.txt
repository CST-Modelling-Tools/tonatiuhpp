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


find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_subdirectory(unit/libraries/math)
add_subdirectory(unit/kernel/random)

add_executable(tonatiuhpp_prepared_aperture_test scientific/PreparedSunApertureTest.cpp)
target_include_directories(tonatiuhpp_prepared_aperture_test PRIVATE "${CMAKE_SOURCE_DIR}")
target_link_libraries(tonatiuhpp_prepared_aperture_test PRIVATE TonatiuhppLibraries Qt6::Core Qt6::Gui)
add_test(NAME scientific.prepared_sun_aperture COMMAND tonatiuhpp_prepared_aperture_test "${CMAKE_CURRENT_LIST_DIR}/..")
set_tests_properties(scientific.prepared_sun_aperture PROPERTIES LABELS "scientific;regression" TIMEOUT 120)

if(TARGET TonatiuhNativeApplication)
  add_executable(tonatiuhpp_native_scientific_tests
    scientific/NativeTestsMain.cpp scientific/RayEnergyBudgetTests.cpp
    scientific/RussianRouletteTests.cpp scientific/ScriptHostTests.cpp scientific/ApplicationDataPathsTests.cpp)
  target_link_libraries(tonatiuhpp_native_scientific_tests PRIVATE TonatiuhNativeApplication GTest::gtest)
  gtest_add_tests(TARGET tonatiuhpp_native_scientific_tests
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/scientific/RayEnergyBudgetTests.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/scientific/RussianRouletteTests.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/scientific/ScriptHostTests.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/scientific/ApplicationDataPathsTests.cpp"
    TEST_PREFIX scientific. TEST_LIST _native_scientific_cases)
  set_tests_properties(${_native_scientific_cases} PROPERTIES LABELS "scientific;regression" TIMEOUT 120)
  add_executable(tonatiuhpp_update_service_tests integration/cli/IfwUpdateServiceTests.cpp)
  target_include_directories(tonatiuhpp_update_service_tests PRIVATE ../source/application/updater)
  target_link_libraries(tonatiuhpp_update_service_tests PRIVATE TonatiuhNativeApplication)
  add_test(NAME headless.update_service COMMAND tonatiuhpp_update_service_tests)
  add_executable(tonatiuhpp_desktop_file_open_tests integration/desktop/DesktopFileOpenRequestsTests.cpp)
  target_include_directories(tonatiuhpp_desktop_file_open_tests PRIVATE ../source/application/desktop)
  target_link_libraries(tonatiuhpp_desktop_file_open_tests PRIVATE Qt6::Gui)
  add_test(NAME desktop.file_open_requests COMMAND tonatiuhpp_desktop_file_open_tests)
  add_test(NAME headless.update_commands COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_LIST_DIR}/integration/cli/cli_update_smoke.py" --cli "$<TARGET_FILE:tonatiuhpp-cli>")
  add_test(NAME scientific.native_workflows COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_LIST_DIR}/integration/scientific/native_workflows.py"
    --cli "$<TARGET_FILE:tonatiuhpp-cli>" --root "${CMAKE_CURRENT_LIST_DIR}/..")
  set_tests_properties(scientific.native_workflows PROPERTIES LABELS "scientific;headless;repeatability" TIMEOUT 480)
endif()

if(TARGET TonatiuhNativePresentation)
  add_executable(tonatiuhpp_native_presentation_test scientific/NativeGuiPresentationTest.cpp)
  target_link_libraries(tonatiuhpp_native_presentation_test PRIVATE TonatiuhNativePresentation)
  add_test(NAME scientific.native_gui_presentation COMMAND tonatiuhpp_native_presentation_test)
  set_tests_properties(scientific.native_gui_presentation PROPERTIES LABELS "scientific;regression")
endif()

# All tests, including subprocesses, use the configured Qt runtime on Windows,
# not a compatibility application's developer PATH or its third-party DLLs.
if(WIN32)
  function(native_test_runtime directory)
    get_property(_tests DIRECTORY "${directory}" PROPERTY TESTS)
    foreach(_test IN LISTS _tests)
      set_tests_properties("${_test}" DIRECTORY "${directory}" PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endforeach()
    get_property(_children DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
    foreach(_child IN LISTS _children)
      native_test_runtime("${_child}")
    endforeach()
  endfunction()
  native_test_runtime("${CMAKE_CURRENT_SOURCE_DIR}")
endif()

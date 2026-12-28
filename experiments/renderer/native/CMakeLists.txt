add_executable(tonatiuhpp-scene-snapshot main.cpp SceneExtraction.cpp SceneExtraction.h SnapshotExport.cpp SnapshotExport.h)
target_link_libraries(tonatiuhpp-scene-snapshot PRIVATE TonatiuhSimulation)
# Match the existing CLI's plugin discovery layout on non-Windows platforms;
# Windows inherits the central runtime directory and configuration.
if(NOT WIN32)
  set_target_properties(tonatiuhpp-scene-snapshot PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/application")
endif()
# Only the opt-in target participates; no install rule.
set(_repo "${CMAKE_CURRENT_LIST_DIR}/../../..")
add_test(NAME prototype.native_scene_extraction
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/verify_extraction.py"
    --exe "$<TARGET_FILE:tonatiuhpp-scene-snapshot>"
    --shared "${CMAKE_CURRENT_LIST_DIR}/shared-occurrences.tnhpp"
    --shadow "${CMAKE_CURRENT_LIST_DIR}/world-shadow.tnhpp"
    --sync-after "${CMAKE_CURRENT_LIST_DIR}/sync-after.tnhpp"
    --reflective "${CMAKE_CURRENT_LIST_DIR}/reflective-display.tnhpp"
    --cylinder "${_repo}/examples/benchmarks/cylinder.tnhpp")
set_tests_properties(prototype.native_scene_extraction PROPERTIES
  LABELS "experiment;regression" TIMEOUT 120
  WORKING_DIRECTORY "$<TARGET_FILE_DIR:tonatiuhpp-scene-snapshot>")

# The representative field uses the official SunBuie and MaterialSpecular
# plugins. Build those and the existing catalog CLI for the opt-in test.
add_dependencies(tonatiuhpp-scene-snapshot tonatiuhpp-cli SunBuie MaterialSpecular)
add_test(NAME prototype.native_heliostat_field_extraction
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/verify_field.py"
    --exe "$<TARGET_FILE:tonatiuhpp-scene-snapshot>"
    --cli "$<TARGET_FILE:tonatiuhpp-cli>"
    --frozen "${CMAKE_CURRENT_LIST_DIR}/frozen-trackers.tnhpp"
    --field "${_repo}/examples/benchmarks/benchmark_heliostat_field_v1.tnhpp")
set_tests_properties(prototype.native_heliostat_field_extraction PROPERTIES
  LABELS "experiment;regression" TIMEOUT 600
  WORKING_DIRECTORY "$<TARGET_FILE_DIR:tonatiuhpp-scene-snapshot>")


# Only this separately enabled, developer-only GUI build publishes snapshots.
# Keep the normal production configuration and Filament ABI entirely separate.
option(TONATIUHPP_ENABLE_LIVE_SNAPSHOT "Enable the experimental GUI live snapshot publisher" OFF)
if(TONATIUHPP_ENABLE_LIVE_SNAPSHOT)
  target_sources(tonatiuhpp-gui PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/SceneExtraction.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/SnapshotExport.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/LiveSnapshotPublisher.cpp")
  target_include_directories(tonatiuhpp-gui PRIVATE "${CMAKE_CURRENT_LIST_DIR}")
  target_compile_definitions(tonatiuhpp-gui PRIVATE TONATIUHPP_LIVE_SNAPSHOT)
endif()

add_executable(renderer-live-publication-test
    test_live_publisher.cpp SceneExtraction.cpp SnapshotExport.cpp LiveSnapshotPublisher.cpp)
target_link_libraries(renderer-live-publication-test PRIVATE TonatiuhSimulation)
if(NOT WIN32)
  set_target_properties(renderer-live-publication-test PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/application")
endif()
add_dependencies(renderer-live-publication-test tonatiuhpp-scene-snapshot)
add_test(NAME prototype.native_live_snapshot_publication
  COMMAND "$<TARGET_FILE:renderer-live-publication-test>"
    "${CMAKE_CURRENT_LIST_DIR}/world-shadow.tnhpp")
set_tests_properties(prototype.native_live_snapshot_publication PROPERTIES
  LABELS "experiment;regression" TIMEOUT 120
  WORKING_DIRECTORY "$<TARGET_FILE_DIR:renderer-live-publication-test>")

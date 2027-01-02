# Reuse the production GUI sources, including the actual startup entrypoint.
# A separate noninstallable executable links the automation and QtTest.
get_target_property(_gui_source_dir tonatiuhpp-gui SOURCE_DIR)
get_target_property(_gui_sources tonatiuhpp-gui SOURCES)
set(_sources)
foreach(_entry IN LISTS _gui_sources)
  if(IS_ABSOLUTE "${_entry}")
    list(APPEND _sources "${_entry}")
  else()
    list(APPEND _sources "${_gui_source_dir}/${_entry}")
  endif()
endforeach()
if(APPLE)
  add_executable(tonatiuhpp-gui-acceptance MACOSX_BUNDLE ${_sources})
elseif(WIN32)
  add_executable(tonatiuhpp-gui-acceptance WIN32 ${_sources})
else()
  add_executable(tonatiuhpp-gui-acceptance ${_sources})
endif()
target_sources(tonatiuhpp-gui-acceptance PRIVATE
  NativeGuiBootstrap.cpp NativeGuiAcceptance.cpp NativeGuiAcceptance.h
  NativeSceneUndoRegression.cpp NativeSceneUndoRegression.h)
get_target_property(_gui_includes tonatiuhpp-gui INCLUDE_DIRECTORIES)
get_target_property(_gui_definitions tonatiuhpp-gui COMPILE_DEFINITIONS)
target_include_directories(tonatiuhpp-gui-acceptance PRIVATE
  "${CMAKE_CURRENT_LIST_DIR}" ${_gui_includes})
target_compile_definitions(tonatiuhpp-gui-acceptance PRIVATE ${_gui_definitions})
get_target_property(_gui_libraries tonatiuhpp-gui LINK_LIBRARIES)
target_link_libraries(tonatiuhpp-gui-acceptance PRIVATE ${_gui_libraries} Qt6::Test)
if(NOT WIN32)
  set_target_properties(tonatiuhpp-gui-acceptance PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/application")
endif()
# The .icns source is not required by the test bundle.
if(APPLE)
  set_source_files_properties("${_gui_source_dir}/desktop/Tonatiuh.icns"
    PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
endif()
if(TONATIUHPP_ENABLE_GUI_BENCHMARK)
  target_compile_definitions(tonatiuhpp-gui-acceptance PRIVATE TONATIUHPP_GUI_BENCHMARK)
endif()
add_dependencies(tonatiuhpp-gui-acceptance tonatiuhpp-gui tonatiuhpp-cli)

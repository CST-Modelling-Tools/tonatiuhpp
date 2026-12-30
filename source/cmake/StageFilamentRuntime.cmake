# Package the existing separate C ABI module, not the SDK, viewer or tests.
# A single Release build of the bridge and its five materials is the input.
if(WIN32)
  set(_bridge_name tonatiuhpp-filament-bridge.dll)
elseif(APPLE)
  set(_bridge_name libtonatiuhpp-filament-bridge.dylib)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(_bridge_name libtonatiuhpp-filament-bridge.so)
else()
  message(FATAL_ERROR "No Filament runtime layout for this platform")
endif()

set(_filament_runtime_files)
foreach(_name IN ITEMS "${_bridge_name}" heliostat.filamat transparent.filamat
    grid.filamat mirror.filamat hud.filamat)
  set(_path "${TONATIUHPP_FILAMENT_RUNTIME_DIR}/${_name}")
  if(NOT EXISTS "${_path}" OR IS_DIRECTORY "${_path}")
    message(FATAL_ERROR "Missing Filament runtime file: ${_path}")
  endif()
  file(SIZE "${_path}" _size)
  if(_size EQUAL 0)
    message(FATAL_ERROR "Empty Filament runtime file: ${_path}")
  endif()
  list(APPEND _filament_runtime_files "${_path}")
endforeach()

# TARGET_FILE_DIR does not make the utility target depend on the GUI under
# CMP0112; the GUI depends on staging even for incremental/no-link builds.
set(_filament_build_dir "$<TARGET_FILE_DIR:tonatiuhpp-gui>/filament")
add_custom_target(tonatiuhpp_stage_filament_runtime
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${_filament_build_dir}"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${_filament_runtime_files} "${_filament_build_dir}"
  DEPENDS ${_filament_runtime_files}
  VERBATIM)
add_dependencies(tonatiuhpp-gui tonatiuhpp_stage_filament_runtime)

if(APPLE)
  set(_filament_install_dir "tonatiuhpp-gui.app/Contents/MacOS/filament")
else()
  set(_filament_install_dir "${CMAKE_INSTALL_BINDIR}/filament")
endif()
# Do not install an incomplete distribution silently. Developers can run the
# build-tree module before the redistribution notices have been collected.
if(NOT IS_DIRECTORY "${TONATIUHPP_FILAMENT_NOTICES_DIR}" OR
   NOT EXISTS "${TONATIUHPP_FILAMENT_NOTICES_DIR}/LICENSE")
  install(CODE [[message(FATAL_ERROR "Filament packaging needs a reviewed notices directory (including LICENSE): configure TONATIUHPP_FILAMENT_NOTICES_DIR.")]])
else()
  # A curated flat notice directory, not the SDK tree or its binaries.
  file(GLOB _filament_notices LIST_DIRECTORIES true "${TONATIUHPP_FILAMENT_NOTICES_DIR}/*")
  foreach(_notice IN LISTS _filament_notices)
    if(IS_DIRECTORY "${_notice}" OR IS_SYMLINK "${_notice}")
      message(FATAL_ERROR "Use a flat directory of reviewed Filament notice files: ${_notice}")
    endif()
  endforeach()
  install(FILES ${_filament_notices} DESTINATION "${_filament_install_dir}/notices")
endif()
install(FILES ${_filament_runtime_files} DESTINATION "${_filament_install_dir}")
# Release packaging collects the resolved Clang runtime as real SONAME
# files. Install privately next to the existing Qt/Coin libraries, where
# the Linux install-time RUNPATH relocation will find them.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  foreach(_name IN ITEMS libc++.so.1 libc++abi.so.1 libunwind.so.1)
    if(EXISTS "${TONATIUHPP_FILAMENT_RUNTIME_DIR}/${_name}")
      install(FILES "${TONATIUHPP_FILAMENT_RUNTIME_DIR}/${_name}"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}")
    endif()
  endforeach()
endif()

message(STATUS "Filament runtime staging: ${TONATIUHPP_FILAMENT_RUNTIME_DIR} -> ${_filament_install_dir}")

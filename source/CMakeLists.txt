# Component build files already require 3.28; declare the real minimum here.
cmake_minimum_required(VERSION 3.28)
project(TonatiuhPP VERSION 0.1.8.32 LANGUAGES CXX)

# Name of the main GUI target (used for install-time deployment; logical target name)
set(MAIN_APP_TARGET "tonatiuhpp-gui")

# Options
option(TONATIUHPP_BUNDLE_RUNTIME "Bundle Qt runtime on install" ON)

include(CTest)

# On Linux, force it ON in the cache so presets / old caches can't accidentally disable it
if(UNIX AND NOT APPLE)
  set(TONATIUHPP_BUNDLE_RUNTIME ON CACHE BOOL "Bundle Qt runtime on install" FORCE)
endif()

# Standard install dirs (no hard-coded 'bin', 'lib', etc.)
include(GNUInstallDirs)

# Keep legacy subdirectory install rules aligned with GNUInstallDirs.
set(GLOBAL_INSTALL_BIN_DIR
    "${CMAKE_INSTALL_BINDIR}"
    CACHE PATH "Install location for TonatiuhPP binaries"
)

# ------------------------------------------------------
# 🌍 Default install prefix (ALL platforms)
# ------------------------------------------------------
# Only change it when CMake was about to use its own default:
#  - /usr/local      on Unix-like
#  - C:/Program Files/<project> on Windows
if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
  if(DEFINED ENV{TonatiuhPPInstallDir} AND NOT "$ENV{TonatiuhPPInstallDir}" STREQUAL "")
    # 1) Explicit override from environment (works on all platforms)
    set(CMAKE_INSTALL_PREFIX "$ENV{TonatiuhPPInstallDir}" CACHE PATH "Install prefix" FORCE)
  elseif(WIN32)
    # 2) Windows: avoid C:\Program Files\ (admin rights) -> use %USERPROFILE%/tonatiuhpp
    if(DEFINED ENV{USERPROFILE} AND NOT "$ENV{USERPROFILE}" STREQUAL "")
      file(TO_CMAKE_PATH "$ENV{USERPROFILE}" _home)
      set(_default_prefix "${_home}/tonatiuhpp")
    else()
      # Fallback if USERPROFILE is somehow unset
      set(_default_prefix "C:/Users/Default/tonatiuhpp")
    endif()
    set(CMAKE_INSTALL_PREFIX "${_default_prefix}" CACHE PATH "Install prefix" FORCE)
  else()
    # 3) Unix-like (Linux, macOS, etc.): use $HOME/tonatiuhpp
    if(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
      set(CMAKE_INSTALL_PREFIX "$ENV{HOME}/tonatiuhpp" CACHE PATH "Install prefix" FORCE)
    else()
      # Very defensive fallback if HOME is missing
      set(CMAKE_INSTALL_PREFIX "${CMAKE_BINARY_DIR}/tonatiuhpp-install" CACHE PATH "Install prefix" FORCE)
    endif()
  endif()
endif()

message(STATUS "Install prefix: ${CMAKE_INSTALL_PREFIX}")

# Build type for single-config generators
if(NOT DEFINED CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# TONATIUHPP_P1_CENTRAL_WIN_RUNTIME: output policy
# Windows executables and *internal* shared DLLs share one directory per
# configuration for BOTH MSVC multi-config and Ninja single-config builds.
# The generator expression prevents an extra /Release suffix on MSVC.
if(WIN32)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
endif()


# ----------------------------
# 🔗 RPATH defaults (set BEFORE any targets are created)
# ----------------------------
if(UNIX AND NOT APPLE)
  # Make binaries look in the install bin dir and ../lib at runtime (ELF)
  set(CMAKE_INSTALL_RPATH "$ORIGIN;$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
  set(CMAKE_BUILD_RPATH   "$ORIGIN;$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
  set(CMAKE_BUILD_WITH_INSTALL_RPATH OFF)
  set(CMAKE_INSTALL_RPATH_USE_LINK_PATH OFF)
elseif(APPLE)
  # Enable modern macOS rpaths; we will extend them after Qt is located.
  set(CMAKE_MACOSX_RPATH ON)
  # Start with empty; we'll append later.
  set(CMAKE_BUILD_RPATH "")
  set(CMAKE_INSTALL_RPATH "")
  set(CMAKE_BUILD_WITH_INSTALL_RPATH OFF)
  set(CMAKE_INSTALL_RPATH_USE_LINK_PATH OFF)
endif()

# ----------------------------
# 🧭 Prefix bootstrap (no CLI args needed)
# ----------------------------
# ----------------------------
# 🎯 Prefer config packages when available
# ----------------------------
set(CMAKE_FIND_PACKAGE_PREFER_CONFIG TRUE)

# If LocalDepsHints.cmake defined Qt6_DIR, backfill component dirs
if(DEFINED Qt6_DIR)
  get_filename_component(_qt_libcmake "${Qt6_DIR}" DIRECTORY)     # …/lib/cmake
  get_filename_component(_qt_lib     "${_qt_libcmake}" DIRECTORY) # …/lib
  get_filename_component(_qt_prefix  "${_qt_lib}" DIRECTORY)      # <QtPrefix>
  foreach(_qtcomp Core Gui Widgets OpenGL OpenGLWidgets PrintSupport Qml Concurrent DBus Network Test)
    if(NOT DEFINED Qt6${_qtcomp}_DIR)
      set(_cand "${_qt_prefix}/lib/cmake/Qt6${_qtcomp}")
      if(EXISTS "${_cand}/Qt6${_qtcomp}Config.cmake")
        set(Qt6${_qtcomp}_DIR "${_cand}" CACHE PATH "" FORCE)
      endif()
    endif()
  endforeach()
endif()

# --- Eigen3 (robust: config -> module -> header-only fallback) ---
# Allow user to point to headers
if(DEFINED ENV{EIGEN3_ROOT} AND NOT DEFINED EIGEN3_INCLUDE_DIR)
  set(EIGEN3_INCLUDE_DIR "$ENV{EIGEN3_ROOT}" CACHE PATH "Eigen3 include root (must contain Eigen/Core)")
endif()

find_package(Eigen3 QUIET CONFIG)
if(NOT Eigen3_FOUND)
  find_package(Eigen3 QUIET) # module mode
endif()

if(NOT Eigen3_FOUND)
  if(NOT EIGEN3_INCLUDE_DIR)
    find_path(EIGEN3_INCLUDE_DIR
      NAMES Eigen/Core
      HINTS
        $ENV{EIGEN3_ROOT}
        ${CMAKE_PREFIX_PATH}/include/eigen3
        ${CMAKE_PREFIX_PATH}/eigen3
      PATHS
        "/usr/include/eigen3" "/usr/local/include/eigen3"
        "C:/eigen-3.4.1" "C:/eigen3"
    )
  endif()

  if(NOT EIGEN3_INCLUDE_DIR)
    message(FATAL_ERROR
      "Eigen3 headers not found.\n"
      "Place Eigen in a standard location or set EIGEN3_INCLUDE_DIR to the folder containing Eigen/Core.")
  endif()

  add_library(Eigen3::Eigen INTERFACE IMPORTED)
  set_target_properties(Eigen3::Eigen PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${EIGEN3_INCLUDE_DIR}"
  )
  set(Eigen3_FOUND TRUE)
endif()


# Native architecture is the only production target graph.
# Historical option names are accepted for existing scientific-only build trees.
option(TONATIUHPP_NUMERICAL_ONLY "Build only the numerical library" OFF)
option(TONATIUHPP_NATIVE_CLI_ONLY "Build only the native CLI (unless native GUI is explicitly enabled)" OFF)
if(TONATIUHPP_NATIVE_CLI_ONLY)
  set(_native_gui_default OFF)
else()
  set(_native_gui_default ON)
endif()
option(TONATIUHPP_NATIVE_GUI "Build the native scientific GUI" ${_native_gui_default})
set(TONATIUHPP_FILAMENT_RUNTIME_DIR "" CACHE PATH "Release Filament bridge and SDK-matched materials")
set(TONATIUHPP_FILAMENT_NOTICES_DIR "" CACHE PATH "Reviewed Filament redistribution notices")
find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml)
add_subdirectory(libraries)

if(NOT TONATIUHPP_NUMERICAL_ONLY)
  add_library(TonatiuhNativeApplication STATIC
    application/core/NativeScientificSession.cpp
    application/core/SurfacePowerFiles.cpp
    application/benchmark/BenchmarkRunner.cpp
    application/headless/HeadlessScriptHost.cpp
    application/headless/HeadlessScriptHost.h
    application/script/ScriptHost.cpp application/script/ScriptHost.h
    application/script/DataObject.cpp application/script/DataObject.h
    application/updater/IfwUpdateService.cpp application/updater/IfwUpdateService.h)
  target_include_directories(TonatiuhNativeApplication PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/application"
    "${CMAKE_CURRENT_SOURCE_DIR}/libraries")
  # The shared native branch is now the sole active implementation.
  target_compile_definitions(TonatiuhNativeApplication PUBLIC APP_VERSION="${CMAKE_PROJECT_VERSION}")
  target_link_libraries(TonatiuhNativeApplication PUBLIC TonatiuhppLibraries Qt6::Core Qt6::Gui Qt6::Qml)
  add_executable(tonatiuhpp-cli application/headless/CliMain.cpp application/headless/HeadlessCommandRunner.cpp)
  target_link_libraries(tonatiuhpp-cli PRIVATE TonatiuhNativeApplication)
  install(TARGETS tonatiuhpp-cli RUNTIME DESTINATION "${GLOBAL_INSTALL_BIN_DIR}")

  if(TONATIUHPP_NATIVE_GUI)
    find_package(Qt6 REQUIRED COMPONENTS Widgets)
    add_library(TonatiuhNativePresentation STATIC
      application/native_gui/NativePresentation.cpp ../experiments/filament/SnapshotFile.cpp)
    target_include_directories(TonatiuhNativePresentation PUBLIC
      "${CMAKE_CURRENT_SOURCE_DIR}/application/native_gui"
      "${CMAKE_CURRENT_SOURCE_DIR}/../experiments/renderer"
      "${CMAKE_CURRENT_SOURCE_DIR}/../experiments/filament")
    target_link_libraries(TonatiuhNativePresentation PUBLIC TonatiuhNativeApplication)
    add_executable(tonatiuhpp-gui WIN32 MACOSX_BUNDLE
      application/native_gui/main.cpp application/native_gui/resources.qrc
      application/main/CustomSplashScreen.cpp application/main/CustomSplashScreen.h
      application/native_gui/ComponentDialog.cpp application/native_gui/ComponentDialog.h
      application/native_gui/FluxDialog.cpp application/native_gui/FluxDialog.h
      application/native_gui/PowerDialog.cpp application/native_gui/PowerDialog.h
      application/native_gui/CurvePlot.cpp application/native_gui/CurvePlot.h
      application/native_gui/WorldDialogs.cpp application/native_gui/WorldDialogs.h
      application/calculator/WorldMap.cpp application/calculator/WorldMap.h
      application/native_gui/SurfaceSelector.cpp application/native_gui/SurfaceSelector.h
      application/native_gui/NativeRayTracingDialog.cpp application/native_gui/NativeRayTracingDialog.h
      application/run/RayTracingDialog.ui
      application/native_gui/ScriptEditorDialog.cpp application/native_gui/ScriptEditorDialog.h
      application/script/CodeEditor.cpp application/script/CodeEditor.h
      application/script/LineNumbers.cpp application/script/LineNumbers.h
      application/script/SyntaxHighlighter.cpp application/script/SyntaxHighlighter.h
      application/widgets/AboutDialog.cpp application/widgets/AboutDialog.h application/widgets/AboutDialog.ui
      application/updater/UpdateDialog.cpp application/updater/UpdateDialog.h application/updater/UpdateDialog.ui)
    target_link_libraries(tonatiuhpp-gui PRIVATE TonatiuhNativePresentation Qt6::Widgets)
    set_target_properties(tonatiuhpp-gui PROPERTIES
      AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/application/run"
      MACOSX_BUNDLE_GUI_IDENTIFIER "org.cst-modelling-tools.tonatiuhpp"
      MACOSX_BUNDLE_BUNDLE_NAME "TonatiuhPP"
      MACOSX_BUNDLE_SHORT_VERSION_STRING "${CMAKE_PROJECT_VERSION}"
      MACOSX_BUNDLE_BUNDLE_VERSION "${CMAKE_PROJECT_VERSION}")
    if(WIN32)
      enable_language(RC)
      set(TONATIUHPP_APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/application/images/about/Tonatiuh.ico")
      configure_file(application/tonatiuhpp.rc.in "${CMAKE_CURRENT_BINARY_DIR}/tonatiuhpp.rc" @ONLY)
      target_sources(tonatiuhpp-gui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/tonatiuhpp.rc")
    elseif(APPLE)
      target_sources(tonatiuhpp-gui PRIVATE application/desktop/Tonatiuh.icns)
      set_source_files_properties(application/desktop/Tonatiuh.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
      set_target_properties(tonatiuhpp-gui PROPERTIES
        MACOSX_BUNDLE_ICON_FILE "Tonatiuh.icns"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/application/desktop/Info.plist.in")
    elseif(UNIX)
      install(FILES application/desktop/Tonatiuh.png application/desktop/tonatiuhpp-mime.xml
        DESTINATION "${CMAKE_INSTALL_DATADIR}/tonatiuhpp/desktop")
      install(PROGRAMS application/desktop/register-linux-desktop.sh
        DESTINATION "${CMAKE_INSTALL_DATADIR}/tonatiuhpp/desktop")
    endif()
    if(APPLE)
      # The numerical shared library is installed to bin/, outside the app
      # bundle. Reference it by a relocatable bundle-relative directory.
      set_target_properties(tonatiuhpp-gui PROPERTIES INSTALL_RPATH "@executable_path/../../../${GLOBAL_INSTALL_BIN_DIR}")
    endif()
    install(TARGETS tonatiuhpp-gui BUNDLE DESTINATION "." RUNTIME DESTINATION "${GLOBAL_INSTALL_BIN_DIR}")
    if(TONATIUHPP_FILAMENT_RUNTIME_DIR)
      include(cmake/StageFilamentRuntime.cmake)
    else()
      message(STATUS "Native GUI: set TONATIUHPP_FILAMENT_RUNTIME_DIR or use TONATIUHPP_FILAMENT_BRIDGE at runtime.")
      install(CODE [[message(FATAL_ERROR "Native GUI installation requires a staged Filament runtime.")]])
    endif()
  endif()
endif()

if(APPLE)
  set_target_properties(TonatiuhppLibraries PROPERTIES INSTALL_NAME_DIR "@rpath")
  if(TARGET tonatiuhpp-cli)
    set_target_properties(tonatiuhpp-cli PROPERTIES INSTALL_RPATH "@executable_path")
  endif()
endif()

if(BUILD_TESTING)
  add_subdirectory(../tests "${CMAKE_BINARY_DIR}/tests")
endif()

# Record the build-tree Qt runtime path for local CTest and automation.
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/runtime_path_env.txt"
  CONTENT "PATH=$<TARGET_FILE_DIR:Qt6::Core>
")

# Preserve the existing application-data layout for the native CLI.
foreach(_data IN ITEMS examples help resources)
  if(IS_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/../${_data}")
    install(DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/../${_data}/" DESTINATION "${_data}")
  endif()
endforeach()

# Restore relocatable Qt/plugin and Filament ELF runtime deployment.
include(cmake/StageLinuxRuntime.cmake)

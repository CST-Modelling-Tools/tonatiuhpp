cmake_minimum_required(VERSION 3.28)
project(TonatiuhPPFilamentPrototype LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The viewport and its contract tests use ordinary headers, not C++ modules.
# Recent CMake/Clang combinations can otherwise synthesize standard-library
# module dependencies from GCC headers even when a target selects libc++.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_CXX_MODULE_STD OFF)

# Geometry tests can be built without any GUI or third-party graphics library.
enable_testing()
add_executable(filament-geometry-test test_geometry.cpp)
add_test(NAME prototype.filament_geometry COMMAND filament-geometry-test)
add_executable(renderer-scene-test test_scene.cpp)
add_test(NAME prototype.renderer_scene_contract COMMAND renderer-scene-test)
add_executable(renderer-backend-test test_backend.cpp)
add_test(NAME prototype.renderer_backend_contract COMMAND renderer-backend-test)
add_executable(renderer-snapshot-test test_snapshot.cpp)
add_test(NAME prototype.native_snapshot_view COMMAND renderer-snapshot-test)
add_executable(renderer-world-test test_world.cpp)
add_test(NAME prototype.native_world_presentation COMMAND renderer-world-test)
add_executable(renderer-reflections-test test_reflections.cpp)
add_test(NAME prototype.native_reflection_environment COMMAND renderer-reflections-test)
add_executable(renderer-synchronization-test test_synchronization.cpp)
add_test(NAME prototype.native_snapshot_synchronization COMMAND renderer-synchronization-test)
add_executable(renderer-saved-camera-test test_saved_camera.cpp)
add_test(NAME prototype.native_saved_camera COMMAND renderer-saved-camera-test)
add_executable(renderer-embedded-contract-test test_embedded_contract.cpp)
add_test(NAME prototype.embedded_camera_contract COMMAND renderer-embedded-contract-test)
add_executable(renderer-ray-overlay-test test_ray_overlay.cpp)
add_test(NAME prototype.native_ray_overlay_contract COMMAND renderer-ray-overlay-test)
add_executable(renderer-viewport-parity-test test_viewport_parity.cpp)
add_test(NAME prototype.native_viewport_parity COMMAND renderer-viewport-parity-test)
add_executable(renderer-scene-revision-test test_scene_revision.cpp)
add_test(NAME prototype.native_scene_revision COMMAND renderer-scene-revision-test)
option(TONATIUHPP_FILAMENT_GEOMETRY_ONLY "Build only the independent geometry, scene and backend contract tests" OFF)
if(TONATIUHPP_FILAMENT_GEOMETRY_ONLY)
    return()
endif()

if(CMAKE_CONFIGURATION_TYPES OR NOT CMAKE_BUILD_TYPE STREQUAL "Release")
    message(FATAL_ERROR "Use a single-config Release build (e.g. Ninja -DCMAKE_BUILD_TYPE=Release)")
endif()
find_package(Qt6 6.6 REQUIRED COMPONENTS Core Gui)
add_executable(renderer-snapshot-file-test test_snapshot_file.cpp SnapshotFile.cpp)
target_link_libraries(renderer-snapshot-file-test PRIVATE Qt6::Core)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_compile_options(renderer-snapshot-file-test PRIVATE -stdlib=libc++)
    target_link_options(renderer-snapshot-file-test PRIVATE -stdlib=libc++)
endif()
add_test(NAME prototype.native_snapshot_file COMMAND renderer-snapshot-file-test)
set(FILAMENT_SDK "" CACHE PATH "Extracted official Filament v1.82.0 SDK root")
if(NOT EXISTS "${FILAMENT_SDK}/include/filament/Engine.h")
    message(FATAL_ERROR "FILAMENT_SDK must point to the official v1.82.0 SDK (include/, lib/, bin/)")
endif()

# Official desktop SDK layout and link dependencies described in Filament's
# pinned filament/README.md. Use /MD to match the normal MSVC Qt binaries.
if(WIN32)
    if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "Use the MSVC x64 Release Qt kit and Filament SDK")
    endif()
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
    set(libdir "${FILAMENT_SDK}/lib/x86_64/md")
    set(platform_libs gdi32 user32 opengl32)
    set(CMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO Release)
elseif(APPLE)
    if(CMAKE_OSX_ARCHITECTURES MATCHES ";")
        message(FATAL_ERROR "Select a single architecture matching the Qt kit and Filament SDK")
    endif()
    if(CMAKE_OSX_ARCHITECTURES)
        set(arch "${CMAKE_OSX_ARCHITECTURES}")
    else()
        set(arch "${CMAKE_SYSTEM_PROCESSOR}")
    endif()
    set(libdir "${FILAMENT_SDK}/lib/${arch}")
    find_library(cocoa Cocoa REQUIRED)
    find_library(metal Metal REQUIRED)
    find_library(corevideo CoreVideo REQUIRED)
    find_library(quartzcore QuartzCore REQUIRED)
    set(platform_libs "${cocoa}" "${metal}" "${corevideo}" "${quartzcore}")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "Use Clang/libc++ to match the official Linux Filament SDK")
    endif()
    set(libdir "${FILAMENT_SDK}/lib/${CMAKE_SYSTEM_PROCESSOR}")
    find_package(Threads REQUIRED)
    # The pinned official Linux release builds the WebGPU backend. Its
    # native platform object directly references Xlib and XCB symbols.
    # FindX11's imported targets retain platform paths and transitive deps.
    find_package(X11 REQUIRED COMPONENTS xcb)
    set(platform_libs X11::X11 X11::xcb Threads::Threads "${CMAKE_DL_LIBS}")
else()
    message(FATAL_ERROR "Prototype targets Windows, Linux and macOS")
endif()
# Allow alternate SDK packaging layouts without weakening the explicit root.
set(FILAMENT_LIBRARY_DIR "${libdir}" CACHE PATH "Folder containing release static libraries")
set(filament_libs "")
foreach(name IN ITEMS filament backend bluegl bluevk filabridge filaflat utils geometry smol-v ibl abseil)
    find_library(filament_${name}_path NAMES "${name}" PATHS "${FILAMENT_LIBRARY_DIR}" NO_DEFAULT_PATH REQUIRED)
    list(APPEND filament_libs "${filament_${name}_path}")
endforeach()
# Some builds package zstd separately; others combine it into the core archive.
find_library(filament_zstd_path NAMES zstd libzstd zstd_static PATHS "${FILAMENT_LIBRARY_DIR}" NO_DEFAULT_PATH)
if(filament_zstd_path)
    list(APPEND filament_libs "${filament_zstd_path}")
endif()
# Filament v1.82.0's official Linux release enables WebGPU and installs a
# monolithic Dawn static archive. Keep it in the same RESCAN group as
# backend, since backend references Dawn even when the viewer uses GL/Vulkan.
# The historical local Linux source build disables WebGPU and has no Dawn.
# The official SDK preparation step separately requires the Dawn archive.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_library(filament_dawn_path NAMES webgpu_dawn PATHS "${FILAMENT_LIBRARY_DIR}" NO_DEFAULT_PATH)
    if(filament_dawn_path)
        list(APPEND filament_libs "${filament_dawn_path}")
        message(STATUS "Filament Linux WebGPU link dependency: ${filament_dawn_path}")
    endif()
endif()
find_program(FILAMENT_MATC NAMES matc PATHS "${FILAMENT_SDK}/bin" NO_DEFAULT_PATH REQUIRED)
set(material "${CMAKE_CURRENT_BINARY_DIR}/heliostat.filamat")
add_custom_command(OUTPUT "${material}"
    COMMAND "${FILAMENT_MATC}" -p desktop -a all -o "${material}" "${CMAKE_CURRENT_SOURCE_DIR}/heliostat.mat"
    DEPENDS heliostat.mat "${FILAMENT_MATC}"
    VERBATIM)
set(transparent_material "${CMAKE_CURRENT_BINARY_DIR}/transparent.filamat")
add_custom_command(OUTPUT "${transparent_material}"
    COMMAND "${FILAMENT_MATC}" -p desktop -a all -o "${transparent_material}" "${CMAKE_CURRENT_SOURCE_DIR}/transparent.mat"
    DEPENDS transparent.mat "${FILAMENT_MATC}" VERBATIM)
set(grid_material "${CMAKE_CURRENT_BINARY_DIR}/grid.filamat")
add_custom_command(OUTPUT "${grid_material}"
    COMMAND "${FILAMENT_MATC}" -p desktop -a all -o "${grid_material}" "${CMAKE_CURRENT_SOURCE_DIR}/grid.mat"
    DEPENDS grid.mat "${FILAMENT_MATC}" VERBATIM)
set(mirror_material "${CMAKE_CURRENT_BINARY_DIR}/mirror.filamat")
add_custom_command(OUTPUT "${mirror_material}"
    COMMAND "${FILAMENT_MATC}" -p desktop -a all -o "${mirror_material}" "${CMAKE_CURRENT_SOURCE_DIR}/mirror.mat"
    DEPENDS mirror.mat "${FILAMENT_MATC}" VERBATIM)
set(hud_material "${CMAKE_CURRENT_BINARY_DIR}/hud.filamat")
add_custom_command(OUTPUT "${hud_material}"
    COMMAND "${FILAMENT_MATC}" -p desktop -a all -o "${hud_material}" "${CMAKE_CURRENT_SOURCE_DIR}/hud.mat"
    DEPENDS hud.mat "${FILAMENT_MATC}" VERBATIM)
add_custom_target(filament_material DEPENDS "${material}" "${transparent_material}" "${grid_material}" "${mirror_material}" "${hud_material}")
add_executable(tonatiuhpp-filament main.cpp FilamentBackend.cpp FilamentBackend.h SnapshotFile.cpp SnapshotFile.h
    FieldGeometry.h FieldScene.h ../renderer/SceneSnapshot.h ../renderer/RendererBackend.h)
add_dependencies(tonatiuhpp-filament filament_material)
target_include_directories(tonatiuhpp-filament SYSTEM PRIVATE "${FILAMENT_SDK}/include")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_compile_options(tonatiuhpp-filament PRIVATE -stdlib=libc++)
    target_link_options(tonatiuhpp-filament PRIVATE -stdlib=libc++)
    # Re-scan static archives for cyclic dependencies on GNU-compatible linkers.
    string(REPLACE ";" "," filament_group "${filament_libs}")
    target_link_libraries(tonatiuhpp-filament PRIVATE "$<LINK_GROUP:RESCAN,${filament_group}>")
else()
    target_link_libraries(tonatiuhpp-filament PRIVATE ${filament_libs})
endif()
target_link_libraries(tonatiuhpp-filament PRIVATE Qt6::Core Qt6::Gui ${platform_libs})

# Separate optional module: no SDK C++ objects or Qt objects cross the host
# boundary. Keep the official SDK compiler/runtime choices above.
option(TONATIUHPP_FILAMENT_EMBEDDED_MODULE "Build the experimental in-process C ABI bridge" OFF)
if(TONATIUHPP_FILAMENT_EMBEDDED_MODULE)
    add_library(tonatiuhpp-filament-bridge SHARED EmbeddedBridge.cpp FilamentBackend.cpp SnapshotFile.cpp)
    add_dependencies(tonatiuhpp-filament-bridge filament_material)
    target_include_directories(tonatiuhpp-filament-bridge SYSTEM PRIVATE "${FILAMENT_SDK}/include")
    set_target_properties(tonatiuhpp-filament-bridge PROPERTIES
        CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_compile_options(tonatiuhpp-filament-bridge PRIVATE -stdlib=libc++)
        target_link_options(tonatiuhpp-filament-bridge PRIVATE -stdlib=libc++ "-Wl,--exclude-libs,ALL" "-Wl,--no-undefined")
        target_link_libraries(tonatiuhpp-filament-bridge PRIVATE "$<LINK_GROUP:RESCAN,${filament_group}>")
    else()
        target_link_libraries(tonatiuhpp-filament-bridge PRIVATE ${filament_libs})
    endif()
    if(APPLE)
        target_link_options(tonatiuhpp-filament-bridge PRIVATE "-Wl,-exported_symbol,_tpp_filament_bridge_v5")
    endif()
    target_link_libraries(tonatiuhpp-filament-bridge PRIVATE Qt6::Core ${platform_libs})
    add_executable(renderer-bridge-module-test test_bridge_module.cpp)
    target_link_libraries(renderer-bridge-module-test PRIVATE Qt6::Core)
    add_dependencies(renderer-bridge-module-test tonatiuhpp-filament-bridge)
    add_test(NAME prototype.filament_bridge_module
             COMMAND renderer-bridge-module-test "$<TARGET_FILE:tonatiuhpp-filament-bridge>")
endif()

# Resolve the Qt runtime from the configured package, not the caller's PATH.
if(WIN32)
    set(_qt_test_runtime "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    set_property(TEST prototype.native_snapshot_file APPEND PROPERTY
        ENVIRONMENT_MODIFICATION "${_qt_test_runtime}")
    if(TEST prototype.filament_bridge_module)
        set_property(TEST prototype.filament_bridge_module APPEND PROPERTY
            ENVIRONMENT_MODIFICATION "${_qt_test_runtime}")
    endif()
endif()

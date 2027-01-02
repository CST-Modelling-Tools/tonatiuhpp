# Qt-only Linux deployment, restored from the previous release install rules.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TONATIUHPP_BUNDLE_RUNTIME AND TARGET tonatiuhpp-gui)
  set(_qt_core_lib "")
  foreach(_qt_core_prop IMPORTED_LOCATION_RELEASE IMPORTED_LOCATION_RELWITHDEBINFO IMPORTED_LOCATION_MINSIZEREL IMPORTED_LOCATION)
    if(NOT _qt_core_lib)
      get_target_property(_qt_core_candidate Qt6::Core ${_qt_core_prop})
      if(_qt_core_candidate AND NOT _qt_core_candidate MATCHES "-NOTFOUND$")
        set(_qt_core_lib "${_qt_core_candidate}")
      endif()
    endif()
  endforeach()
  if(NOT _qt_core_lib)
    get_target_property(_qt_core_lib Qt6::Core LOCATION)
  endif()
  if(NOT _qt_core_lib OR _qt_core_lib MATCHES "-NOTFOUND$")
    message(FATAL_ERROR "Could not resolve Qt6::Core library location for Linux runtime bundling.")
  endif()

  get_filename_component(_qt_lib_dir "${_qt_core_lib}" DIRECTORY)
  get_filename_component(_qt_prefix "${_qt_lib_dir}/.." REALPATH)

  set(_qt_plugin_dir "")
  foreach(_qt_plugin_candidate
      "${_qt_prefix}/plugins"
      "${_qt_lib_dir}/qt6/plugins"
      "${_qt_lib_dir}/plugins"
      "${_qt_prefix}/${CMAKE_INSTALL_LIBDIR}/qt6/plugins"
      "${_qt_prefix}/${CMAKE_INSTALL_LIBDIR}/plugins")
    if(NOT _qt_plugin_dir AND EXISTS "${_qt_plugin_candidate}/platforms")
      set(_qt_plugin_dir "${_qt_plugin_candidate}")
    endif()
  endforeach()
  if(NOT _qt_plugin_dir)
    message(FATAL_ERROR "Could not locate Qt platform plugins under Qt prefix: ${_qt_prefix}")
  endif()

  set(_qt_version "${Qt6_VERSION}")
  if(NOT _qt_version)
    set(_qt_version "${Qt6Core_VERSION}")
  endif()

  # Hand off to install-time script; inject values NOW via ${...}
  install(CODE
    "set(_installed_bindir \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}\")
     set(_installed_libdir \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}\")
     file(MAKE_DIRECTORY \"\${_installed_libdir}\")
     file(MAKE_DIRECTORY \"\${_installed_bindir}\")

     set(_qt_lib_dir \"${_qt_lib_dir}\")
     set(_qt_plugin_dir \"${_qt_plugin_dir}\")
     set(_qt_version \"${_qt_version}\")

     file(REMOVE \"\${_installed_bindir}/qt.conf\")
     foreach(_subdir
         platforms xcbglintegrations imageformats tls iconengines platformthemes styles
         generic networkinformation egldeviceintegrations wayland-decoration-client
         wayland-graphics-integration-client wayland-shell-integration sqldrivers)
       file(REMOVE_RECURSE \"\${_installed_bindir}/\${_subdir}\")
     endforeach()
     file(GLOB _stale_qt_runtime
       \"\${_installed_libdir}/libQt6*.so*\"
       \"\${_installed_libdir}/libicu*.so*\"
     )
     if(_stale_qt_runtime)
       file(REMOVE \${_stale_qt_runtime})
     endif()

     message(STATUS \"Bundling Qt runtime libs/plugins (Linux) from \${_qt_lib_dir} / \${_qt_plugin_dir}\")

     file(GLOB _qt_runtime_libs
       \"\${_qt_lib_dir}/libQt6*.so*\"
       \"\${_qt_lib_dir}/libicu*.so*\"
     )
     if(NOT _qt_runtime_libs)
       message(FATAL_ERROR \"No Qt runtime libraries found in \${_qt_lib_dir}\")
     endif()
     file(INSTALL
       DESTINATION \"\${_installed_libdir}\"
       TYPE FILE
       FOLLOW_SYMLINK_CHAIN
       FILES \${_qt_runtime_libs}
     )

     file(GLOB _qt_plugin_subdirs LIST_DIRECTORIES true \"\${_qt_plugin_dir}/*\")
     if(NOT _qt_plugin_subdirs)
       message(FATAL_ERROR \"No Qt plugin directories found in \${_qt_plugin_dir}\")
     endif()
     foreach(_qt_plugin_subdir IN LISTS _qt_plugin_subdirs)
       if(IS_DIRECTORY \"\${_qt_plugin_subdir}\")
         get_filename_component(_qt_plugin_name \"\${_qt_plugin_subdir}\" NAME)
         file(REMOVE_RECURSE \"\${_installed_bindir}/\${_qt_plugin_name}\")
         file(INSTALL
           DESTINATION \"\${_installed_bindir}\"
           TYPE DIRECTORY
           FILES \"\${_qt_plugin_subdir}\"
         )
       endif()
     endforeach()

     if(NOT EXISTS \"\${_installed_bindir}/platforms/libqxcb.so\")
       message(FATAL_ERROR \"Bundled Linux Qt platform plugin is missing: \${_installed_bindir}/platforms/libqxcb.so\")
     endif()

     file(WRITE \"\${_installed_bindir}/qt.conf\" \"[Paths]\\nPrefix=..\\nPlugins=${CMAKE_INSTALL_BINDIR}\\nLibraries=${CMAKE_INSTALL_LIBDIR}\\n\")
     file(WRITE \"\${_installed_bindir}/qt-runtime-version.txt\" \"\${_qt_version}\\n\")

    ")

  # Qt plugins copied from the SDK may retain an SDK RUNPATH. For deployed
  # direct ELF executables, make their Qt dependencies resolve to <prefix>/lib.
  find_program(TONATIUHPP_PATCHELF_EXECUTABLE NAMES patchelf)
  if(NOT TONATIUHPP_PATCHELF_EXECUTABLE)
    message(STATUS "patchelf not found: required only for installing bundled Linux Qt plugins")
  endif()
  install(CODE
    "if(NOT EXISTS \"${TONATIUHPP_PATCHELF_EXECUTABLE}\")
       message(FATAL_ERROR \"Bundled Linux runtime install requires patchelf.\")
     endif()
     set(_installed_bindir \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}\")
     set(_installed_libdir \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}\")
     file(GLOB_RECURSE _installed_plugins \"\${_installed_bindir}/*.so\")
     foreach(_plugin IN LISTS _installed_plugins)
       get_filename_component(_plugin_dir \"\${_plugin}\" DIRECTORY)
       file(RELATIVE_PATH _rel_lib \"\${_plugin_dir}\" \"\${_installed_libdir}\")
       file(RELATIVE_PATH _rel_bin \"\${_plugin_dir}\" \"\${_installed_bindir}\")
       execute_process(
         COMMAND \"${TONATIUHPP_PATCHELF_EXECUTABLE}\" --set-rpath
                 \"$ORIGIN/\${_rel_lib}:$ORIGIN/\${_rel_bin}:$ORIGIN\" \"\${_plugin}\"
         RESULT_VARIABLE _patch_exit ERROR_VARIABLE _patch_error)
       if(NOT _patch_exit EQUAL 0)
         message(FATAL_ERROR \"Failed to set bundled plugin RUNPATH for \${_plugin}: \${_patch_error}\")
       endif()
     endforeach()

     # ELF RUNPATH is not inherited across indirect DT_NEEDED dependencies.
     # Bundled Qt and Clang runtime libraries must independently locate other
     # bundled shared libraries.
     file(GLOB _bundled_libs \"\${_installed_libdir}/*.so*\")
     foreach(_lib IN LISTS _bundled_libs)
       if(IS_SYMLINK \"\${_lib}\")
         continue()
       endif()
       execute_process(
         COMMAND \"${TONATIUHPP_PATCHELF_EXECUTABLE}\" --set-rpath
                 \"$ORIGIN\" \"\${_lib}\"
         RESULT_VARIABLE _lib_patch_exit ERROR_VARIABLE _lib_patch_error)
       if(NOT _lib_patch_exit EQUAL 0)
         message(FATAL_ERROR
           \"Failed to set bundled library RUNPATH for \${_lib}: \${_lib_patch_error}\")
       endif()
     endforeach()"
  )
endif()

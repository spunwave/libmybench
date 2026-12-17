# SPDX-License-Identifier: MPL-2.0
# SPDX-FileCopyrightText: 2026 Martin Dolez

# The device model: registry, enumeration, open/close, facet lookup, plugin loading. No driver
# code. Its public headers (device.h, facets.h, driver.h, plugin.h) are in the shared include/libmybench/.
libmybench_module(core SOURCES src/core.c src/sys.c src/plugin_os.c)
target_link_libraries(libmybench_core PRIVATE ${CMAKE_DL_LIBS})
target_compile_definitions(libmybench_core PRIVATE LMB_INSTALL_LIBDIR="${CMAKE_INSTALL_FULL_LIBDIR}")

if(LIBMYBENCH_BUILD_TESTS)
    add_executable(core_tests tests/test_core.c)
    target_link_libraries(core_tests PRIVATE libmybench::core)
    libmybench_warnings(core_tests)
    add_test(NAME core COMMAND core_tests)

    # A plugin as a separate module, loaded by the test at run time (tests/test_plugin.c).
    add_library(lmb_test_plugin MODULE tests/test_plugin_module.c)
    target_include_directories(lmb_test_plugin PRIVATE ${PROJECT_SOURCE_DIR}/include)
    set_target_properties(lmb_test_plugin PROPERTIES PREFIX "" OUTPUT_NAME lmb-test-plugin
        C_VISIBILITY_PRESET hidden LIBRARY_OUTPUT_DIRECTORY $<1:${CMAKE_CURRENT_BINARY_DIR}/test-plugins>)  # $<1:>: no Debug/ or Release/ below it
    if(NOT BUILD_SHARED_LIBS)
        target_compile_definitions(lmb_test_plugin PRIVATE LIBMYBENCH_STATIC)
    endif()
    libmybench_warnings(lmb_test_plugin)
    add_executable(plugin_tests tests/test_plugin.c)
    target_link_libraries(plugin_tests PRIVATE libmybench::core)
    libmybench_warnings(plugin_tests)
    add_dependencies(plugin_tests lmb_test_plugin)
    add_test(NAME plugin COMMAND plugin_tests $<TARGET_FILE:lmb_test_plugin> ${CMAKE_CURRENT_BINARY_DIR}/test-plugins)
    set_tests_properties(plugin PROPERTIES TIMEOUT 60)   # a loader waiting on a message box fails, not hangs
endif()

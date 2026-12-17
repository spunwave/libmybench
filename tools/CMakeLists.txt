# SPDX-License-Identifier: MPL-2.0
# SPDX-FileCopyrightText: 2026 Martin Dolez

# lmb-tool: the generic client. It links the built-in family list and uses only the public
# device and facet API.
add_executable(lmb-tool lmb_tool.c)
target_link_libraries(lmb-tool PRIVATE libmybench::builtin)
libmybench_warnings(lmb-tool)
install(TARGETS lmb-tool RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# Streams through a real family are tested where the family lives (mybench-ppk2: lmb_tool_plugin).
if(LIBMYBENCH_BUILD_TESTS AND TARGET lmb_test_plugin)
    add_test(NAME lmb_tool COMMAND ${CMAKE_COMMAND} -DTOOL=$<TARGET_FILE:lmb-tool>
        -DPLUGIN=$<TARGET_FILE:lmb_test_plugin> -P ${CMAKE_CURRENT_SOURCE_DIR}/tool_smoke.cmake)
    set_tests_properties(lmb_tool PROPERTIES TIMEOUT 60)
endif()

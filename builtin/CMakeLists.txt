# SPDX-License-Identifier: MPL-2.0
# SPDX-FileCopyrightText: 2026 Martin Dolez

# lmb_register_builtin_families: one place that knows which families this build contains, so an
# application links libmybench::builtin and needs no family-specific code. Each enabled family
# adds a definition and a link here.
#
# Where drivers are plugins (the default), nothing is built in: lmb_load_plugins finds lmb-ppk2
# and the others at run time, and a family compiled in as well would be registered twice. Builds
# without plugins (WebAssembly, LIBMYBENCH_PLUGINS=OFF) compile the PPK2 family in.
libmybench_module(builtin SOURCES builtin.c)
target_link_libraries(libmybench_builtin PUBLIC libmybench::core)
if(EMSCRIPTEN OR NOT LIBMYBENCH_PLUGINS)
    set(_builtin_ppk2 ON)
else()
    set(_builtin_ppk2 OFF)
endif()
option(LIBMYBENCH_BUILTIN_PPK2 "Compile the PPK2 family into libmybench::builtin" ${_builtin_ppk2})
if(TARGET libmybench_ppk2 AND LIBMYBENCH_BUILTIN_PPK2)
    target_link_libraries(libmybench_builtin PUBLIC libmybench::ppk2)
    target_compile_definitions(libmybench_builtin PRIVATE LMB_HAVE_PPK2)
endif()

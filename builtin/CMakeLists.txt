# SPDX-License-Identifier: MPL-2.0
# SPDX-FileCopyrightText: 2026 Martin Dolez

# lmb_register_builtin_families: one place that knows which families this build contains, so an
# application links libmybench::builtin and needs no family-specific code. Each enabled family
# adds a definition and a link here.
#
# By default nothing is built in: lmb_load_plugins finds lmb-ppk2 and the others at run time, and a
# family compiled in as well would be registered twice. A parent project without plugins
# (WebAssembly) that also adds mybench-ppk2 (target libmybench::ppk2) sets LIBMYBENCH_BUILTIN_PPK2
# to compile the PPK2 family in; the target is resolved when the build is generated, so the
# parent may add mybench-ppk2 after libmybench.
libmybench_module(builtin SOURCES builtin.c)
target_link_libraries(libmybench_builtin PUBLIC libmybench::core)
option(LIBMYBENCH_BUILTIN_PPK2 "Compile the PPK2 family (libmybench::ppk2, from mybench-ppk2) into libmybench::builtin" OFF)
if(LIBMYBENCH_BUILTIN_PPK2)
    # Only inside the parent's build: the installed libmybench package knows nothing of mybench-ppk2.
    target_link_libraries(libmybench_builtin PUBLIC $<BUILD_INTERFACE:libmybench::ppk2>)
    target_compile_definitions(libmybench_builtin PRIVATE LMB_HAVE_PPK2)
endif()

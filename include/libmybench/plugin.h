/* SPDX-License-Identifier: MPL-2.0
 * SPDX-FileCopyrightText: 2026 Martin Dolez
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy
 * of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/*
 * Plugins: device families in a binary of their own, loaded at run time (lmb_load_plugins in
 * device.h) or linked in and registered with lmb_register_plugin.
 *
 * A plugin is a shared library that exports one C function, lmb_plugin_entry, returning a
 * description of itself. It needs nothing else from libmybench at run time: it does not link
 * against the library, it only includes these headers (driver.h, facets.h) to fill lmb_family and
 * the facet vtables. So one plugin binary works with a libmybench linked statically into an
 * application as well as with the shared library, and its own internals stay private (export only
 * the entry).
 *
 *   #include "libmybench/plugin.h"
 *
 *   static int new_family(size_t index, lmb_family *out) { ... fill *out, a fresh `user` ... }
 *   static const lmb_plugin plugin = {LMB_ABI_VERSION, sizeof(lmb_plugin), "acme", "1.0.0",
 *                                     "MIT", new_family};
 *   LMB_PLUGIN_EXPORT const lmb_plugin *lmb_plugin_entry(void) { return &plugin; }
 *
 * Rules: the same as for any family (driver.h, docs/DEVICE-MODEL.md), and
 *   - new_family is called once per context and per family: give each call its own `user`
 *     (no global state), freed by the family's destroy;
 *   - the library never unloads a plugin while a context uses it (in practice: never);
 *   - the plugin's ABI must equal the library's (LMB_ABI_VERSION), or it is skipped.
 */
#ifndef LIBMYBENCH_PLUGIN_H
#define LIBMYBENCH_PLUGIN_H

#include "libmybench/driver.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct lmb_plugin {
    uint32_t abi_version; /**< LMB_ABI_VERSION the plugin was built with */
    uint32_t size;        /**< sizeof(lmb_plugin) */
    const char *name;     /**< "mybench-ni": at most 31 bytes, unique among plugins */
    const char *version;  /**< "0.2.0" */
    const char *licence;  /**< one short line, shown to users ("MPL-2.0", "proprietary: ...") */
    /**
     * Fill *out with family number `index` (0, 1, ...) for a new context; LMB_ERR_NOT_FOUND past the
     * last one. The core registers it; if that fails it calls out->destroy(out->user).
     */
    int (*new_family)(size_t index, lmb_family *out);
} lmb_plugin;

/** The symbol a plugin exports, and its type. */
#define LMB_PLUGIN_ENTRY_NAME "lmb_plugin_entry"
typedef const lmb_plugin *(*lmb_plugin_entry_fn)(void);

#if defined(_WIN32)
#  define LMB_PLUGIN_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#  define LMB_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#  define LMB_PLUGIN_EXPORT
#endif

/**
 * Register a plugin's families in ctx without loading a file: for a plugin linked into the
 * application (WebAssembly has no run-time loading) or one the application found itself. It
 * appears in lmb_list_plugins with an empty path. LMB_ERR_ABI when the plugin was built for
 * another ABI, LMB_ERR_EXISTS when a plugin of that name is registered already.
 */
LMB_API int lmb_register_plugin(lmb_context *ctx, const lmb_plugin *plugin);

#ifdef __cplusplus
}
#endif

#endif

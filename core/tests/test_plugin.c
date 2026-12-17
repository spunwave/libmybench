/* SPDX-License-Identifier: MPL-2.0
 * SPDX-FileCopyrightText: 2026 Martin Dolez
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy
 * of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */
/* Plugins: loading a module by path and from a folder, the ABI and duplicate-name checks, static
 * registration, problems. Usage: plugin_tests <plugin file> <its folder>. */

#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "libmybench/facets.h"
#include "libmybench/plugin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures, g_checks;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        g_checks++;                                                                    \
        if (!(cond)) {                                                                 \
            g_failures++;                                                              \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);  \
        }                                                                              \
    } while (0)

static lmb_context *new_ctx(void)
{
    lmb_context *ctx = NULL;
    CHECK(lmb_context_new(LMB_ABI_VERSION, &ctx) == LMB_OK);
    return ctx;
}

static void test_load_file(const char *path)
{
    lmb_context *ctx = new_ctx();
    lmb_plugin_info info;
    CHECK(lmb_load_plugin(ctx, path, &info) == LMB_OK);
    CHECK(strcmp(info.name, "test-plugin") == 0);
    CHECK(strcmp(info.version, "1.2.3") == 0);
    CHECK(strcmp(info.licence, "MPL-2.0") == 0);
    CHECK(info.families == 1);
    CHECK(info.status == LMB_OK);

    lmb_device_info list[4];
    size_t n = 0;
    CHECK(lmb_enumerate(ctx, LMB_ENUM_NO_SIMULATED, list, 4, &n) == LMB_OK);
    CHECK(n == 1 && strcmp(list[0].id, "tplug:1") == 0);
    CHECK(lmb_enumerate(ctx, 0, list, 4, &n) == LMB_OK);
    CHECK(n == 2 && strcmp(list[1].id, "sim:tplug") == 0 && list[1].simulated);

    lmb_device *dev = NULL;
    CHECK(lmb_device_open(ctx, "tplug:1", &dev) == LMB_OK);
    const lmb_digital_io *dio = NULL;
    CHECK(lmb_device_digital_io(dev, &dio) == LMB_OK);
    if (dio) {
        uint32_t v = 0;
        CHECK(dio->write(dio->self, 0x5, 0xf) == LMB_OK);
        CHECK(dio->read(dio->self, &v) == LMB_OK && v == 0x5);
        CHECK(!LMB_HAS(dio, set_direction));
    }
    CHECK(lmb_device_sim_control(dev, NULL) != LMB_OK);
    lmb_device_close(dev);

    /* The simulated device: named parameters through SimControl. */
    CHECK(lmb_device_open(ctx, "sim:tplug", &dev) == LMB_OK);
    const lmb_sim_control *sc = NULL;
    CHECK(lmb_device_sim_control(dev, &sc) == LMB_OK);
    if (sc) {
        CHECK(LMB_HAS(sc, set_text) && !LMB_HAS(sc, set_load));
        lmb_sim_parameter ps[8];
        size_t np = 0;
        CHECK(sc->parameters(sc->self, NULL, 0, &np) == LMB_OK && np == 5);
        CHECK(sc->parameters(sc->self, ps, 2, &np) == LMB_OK && np == 5);
        CHECK(strcmp(ps[1].name, "mode") == 0 && ps[1].kind == LMB_SIM_CHOICE && strcmp(ps[1].choices, "sine|square") == 0);
        double v = -1;
        CHECK(sc->set_number(sc->self, "gain", 2.5) == LMB_OK);
        CHECK(sc->get_number(sc->self, "gain", &v) == LMB_OK && v == 2.5);
        CHECK(sc->set_number(sc->self, "gain", 11) == LMB_ERR_INVALID_ARG);
        CHECK(sc->set_number(sc->self, "resets", 1) == LMB_ERR_UNSUPPORTED);
        CHECK(sc->set_number(sc->self, "nope", 1) == LMB_ERR_NOT_FOUND);
        CHECK(sc->set_number(sc->self, "reset", 0) == LMB_OK);
        CHECK(sc->get_number(sc->self, "gain", &v) == LMB_OK && v == 0);
        CHECK(sc->get_number(sc->self, "resets", &v) == LMB_OK && v == 1);
        char text[8];
        CHECK(sc->set_text(sc->self, "note", "hello") == LMB_OK);
        CHECK(sc->get_text(sc->self, "note", text, sizeof text) == LMB_OK && strcmp(text, "hello") == 0);
        CHECK(sc->get_text(sc->self, "note", text, 3) == LMB_ERR_INVALID_ARG);
    }
    lmb_device_close(dev);

    lmb_device_problem problems[2];
    CHECK(lmb_list_problems(ctx, problems, 2, &n) == LMB_OK);
    CHECK(n == 1);
    CHECK(strcmp(problems[0].family, "tplug") == 0); /* filled in by the core */
    CHECK(problems[0].kind == LMB_PROBLEM_NO_DRIVER && problems[0].os_code == 0x1c);
    CHECK(lmb_list_problems(ctx, NULL, 0, &n) == LMB_OK && n == 1);

    /* The same plugin twice: refused by name, the first stays. */
    CHECK(lmb_load_plugin(ctx, path, &info) == LMB_ERR_EXISTS);
    lmb_plugin_info all[4];
    CHECK(lmb_list_plugins(ctx, all, 4, &n) == LMB_OK && n == 2);
    CHECK(all[0].status == LMB_OK && all[1].status == LMB_ERR_EXISTS);
    lmb_context_free(ctx);
}

static void test_load_errors(const char *dir)
{
    lmb_context *ctx = new_ctx();
    lmb_plugin_info info;
    char path[1024];
    snprintf(path, sizeof path, "%s/no-such-plugin.so", dir);
    CHECK(lmb_load_plugin(ctx, path, &info) == LMB_ERR_IO);
    CHECK(info.status == LMB_ERR_IO && info.name[0] == '\0');
    CHECK(lmb_load_plugin(ctx, "", &info) == LMB_ERR_INVALID_ARG);
    lmb_context_free(ctx);
}

/* A file named like a plugin that is no library is refused, and the call returns (on Windows the
 * loader would otherwise wait on a "Bad Image" message box). */
static void test_load_not_a_library(const char *dir)
{
#if defined(_WIN32)
    const char *suffix = ".dll";
#elif defined(__APPLE__)
    const char *suffix = ".dylib";
#else
    const char *suffix = ".so";
#endif
    char path[1024];
    snprintf(path, sizeof path, "%s/lmb-not-a-library%s", dir, suffix);
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (!f)
        return;
    fputs("not a library", f);
    fclose(f);
    lmb_context *ctx = new_ctx();
    lmb_plugin_info info;
    CHECK(lmb_load_plugin(ctx, path, &info) == LMB_ERR_IO);
    CHECK(info.status == LMB_ERR_IO);
    lmb_context_free(ctx);
    remove(path);
}

static void test_load_dir(const char *dir)
{
    lmb_context *ctx = new_ctx();
    size_t loaded = 0;
    char dirs[2048];
    /* A missing folder in the list is skipped, the plugin's own folder twice loads it once. */
#if defined(_WIN32)
    const char sep = ';';
#else
    const char sep = ':';
#endif
    snprintf(dirs, sizeof dirs, "%s/missing%c%s%c%s", dir, sep, dir, sep, dir);
    CHECK(lmb_load_plugins(ctx, dirs, &loaded) == LMB_OK);
    CHECK(loaded == 1);
    size_t n = 0;
    CHECK(lmb_enumerate(ctx, LMB_ENUM_NO_SIMULATED, NULL, 0, &n) == LMB_OK && n == 1);
    lmb_context_free(ctx);

    /* No plugin anywhere: fine, nothing loaded. */
    ctx = new_ctx();
    snprintf(dirs, sizeof dirs, "%s/missing", dir);
    CHECK(lmb_load_plugins(ctx, dirs, &loaded) == LMB_OK);
    lmb_context_free(ctx);
}

/* ---- static registration ---- */

static int g_static_destroyed;

static int st_enumerate(void *user, uint32_t flags, lmb_device_info *out, size_t cap, size_t *count)
{
    (void)user; (void)flags; (void)out; (void)cap;
    *count = 0;
    return LMB_OK;
}

static int st_open(void *user, const char *id, lmb_device_ops *ops, lmb_device_info *info)
{
    (void)user; (void)id; (void)ops; (void)info;
    return LMB_ERR_NOT_FOUND;
}

static void st_destroy(void *user)
{
    (void)user;
    g_static_destroyed++;
}

static int st_new_family(size_t index, lmb_family *out)
{
    if (index > 1)
        return LMB_ERR_NOT_FOUND;
    memset(out, 0, sizeof *out);
    out->abi_version = LMB_ABI_VERSION;
    out->size = sizeof *out;
    out->name = index == 0 ? "st-a" : "st-b";
    out->enumerate = st_enumerate;
    out->open = st_open;
    out->destroy = st_destroy;
    return LMB_OK;
}

static int st_new_family_dup(size_t index, lmb_family *out)
{
    const int rc = st_new_family(0, out); /* "st-a" again: the core refuses it, destroy is called */
    return index > 0 ? LMB_ERR_NOT_FOUND : rc;
}

static void test_static(void)
{
    lmb_context *ctx = new_ctx();
    const lmb_plugin good = {LMB_ABI_VERSION, sizeof(lmb_plugin), "static", "0.1", "MPL-2.0", st_new_family};
    const lmb_plugin old = {LMB_ABI_VERSION - 1, sizeof(lmb_plugin), "old", "0.1", "MPL-2.0", st_new_family};
    const lmb_plugin dup = {LMB_ABI_VERSION, sizeof(lmb_plugin), "dup", "0.1", "MPL-2.0", st_new_family_dup};
    CHECK(lmb_register_plugin(ctx, &good) == LMB_OK);
    CHECK(lmb_register_plugin(ctx, &old) == LMB_ERR_ABI);
    g_static_destroyed = 0;
    CHECK(lmb_register_plugin(ctx, &dup) == LMB_ERR_EXISTS);
    CHECK(g_static_destroyed == 1);
    lmb_plugin_info all[4];
    size_t n = 0;
    CHECK(lmb_list_plugins(ctx, all, 4, &n) == LMB_OK && n == 3);
    CHECK(all[0].families == 2 && all[0].path[0] == '\0');
    CHECK(all[1].status == LMB_ERR_ABI);
    g_static_destroyed = 0;
    lmb_context_free(ctx);
    CHECK(g_static_destroyed == 2);
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: plugin_tests <plugin file> <plugin folder>\n");
        return 2;
    }
    test_load_file(argv[1]);
    test_load_errors(argv[2]);
    test_load_dir(argv[2]);
    test_load_not_a_library(argv[2]);
    test_static();
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}

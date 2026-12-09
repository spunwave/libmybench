/* SPDX-License-Identifier: MPL-2.0
 * SPDX-FileCopyrightText: 2026 Martin Dolez
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy
 * of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */
/* lmb-tool: a generic command-line client of the device model. It includes only the public
 * device and facet headers: no family-specific code, so what works here for the simulated PPK2
 * works for any family that registers (the built-in list is lmb_register_builtin_families).
 *
 *   lmb-tool list [--no-sim | --sim-only]
 *   lmb-tool info --device ID
 *   lmb-tool stream --device ID [--seconds S] [--supply external|internal] [--volts V] [--power] [--csv]
 */

#include "libmybench/device.h"
#include "libmybench/facets.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail(const char *what, int rc)
{
    fprintf(stderr, "lmb-tool: %s: %s\n", what, lmb_strerror(rc));
    return 1;
}

static void usage(void)
{
    fprintf(stderr,
            "usage: lmb-tool list [--no-sim | --sim-only]\n"
            "       lmb-tool sim --device ID [--set NAME=VALUE]...   (a simulator's parameters)\n"
            "       lmb-tool info --device ID\n"
            "       lmb-tool selftest --device ID\n"
            "       lmb-tool stream --device ID [--seconds S] [--supply external|internal] [--volts V]\n"
            "                       [--power] [--csv]\n"
            "       lmb-tool plugins      plugins found and how loading went\n"
            "       lmb-tool problems     devices present but unusable, and why\n"
            "options for every command: --plugin FILE (load this plugin; repeatable), --no-plugins\n"
            "(skip the plugin folders; LMB_PLUGIN_PATH adds folders)\n");
}

static void print_facets(uint32_t mask)
{
    const char *sep = "";
    for (int k = 1; k < (int)LMB_FACET_KIND_END_; k++)
        if (mask & LMB_FACET_BIT(k)) {
            printf("%s%s", sep, lmb_facet_name(k));
            sep = ",";
        }
    if (!*sep)
        printf("-");
}

static int cmd_list(lmb_context *ctx, uint32_t flags)
{
    size_t n = 0;
    int rc = lmb_enumerate(ctx, flags, NULL, 0, &n);
    if (rc != LMB_OK)
        return fail("enumerate", rc);
    lmb_device_info *v = calloc(n ? n : 1, sizeof *v);
    if (!v)
        return fail("list", LMB_ERR_NO_MEM);
    size_t m = 0;
    rc = lmb_enumerate(ctx, flags, v, n, &m);
    if (rc != LMB_OK) {
        free(v);
        return fail("enumerate", rc);
    }
    for (size_t i = 0; i < m && i < n; i++) {
        printf("%s\t%s\t%s\t%s\t%s\t", v[i].id, v[i].family, v[i].name, v[i].transport,
               v[i].serial[0] ? v[i].serial : "-");
        print_facets(v[i].facets);
        printf("\n");
    }
    free(v);
    return 0;
}

static void print_channels(void *self, int (*get)(void *, uint32_t, lmb_analog_channel_info *), uint32_t n)
{
    if (!get)
        return;
    for (uint32_t c = 0; c < n; c++) {
        lmb_analog_channel_info ci = LMB_SIZED(lmb_analog_channel_info);
        if (get(self, c, &ci) != LMB_OK)
            continue;
        printf("  %u %s (group %u%s):", c, ci.name, ci.group, (ci.flags & LMB_CHANNEL_TIMED_ONLY) ? ", timed only" : "");
        for (uint32_t r = 0; r < ci.range_count && r < LMB_ANALOG_MAX_RANGES; r++)
            printf(" +-%g V", ci.ranges_v[r]);
        printf("\n");
    }
}

static int cmd_info(lmb_device *dev)
{
    lmb_device_info info;
    lmb_device_get_info(dev, &info);
    printf("id: %s\nfamily: %s\nname: %s\nserial: %s\ntransport: %s\nsimulated: %d\nfacets: ", info.id,
           info.family, info.name, info.serial, info.transport, info.simulated);
    print_facets(info.facets);
    printf("\n");
    const lmb_power_supply *ps;
    if (lmb_device_power_supply(dev, &ps) == LMB_OK && LMB_HAS(ps, get_info)) {
        lmb_power_supply_info pi = LMB_SIZED(lmb_power_supply_info);
        if (ps->get_info(ps->self, &pi) == LMB_OK)
            printf("power-supply: modes 0x%x, %.3f..%.3f V\n", pi.modes, pi.min_v, pi.max_v);
    }
    const lmb_current_stream *cs;
    if (lmb_device_current_stream(dev, &cs) == LMB_OK && LMB_HAS(cs, get_info)) {
        lmb_stream_info si = LMB_SIZED(lmb_stream_info);
        if (cs->get_info(cs->self, &si) == LMB_OK)
            printf("current-stream: %.0f S/s\n", si.sample_rate_hz);
    }
    const lmb_logic_input *li;
    if (lmb_device_logic_input(dev, &li) == LMB_OK && LMB_HAS(li, get_info)) {
        lmb_stream_info si = LMB_SIZED(lmb_stream_info);
        if (li->get_info(li->self, &si) == LMB_OK)
            printf("logic-input: %u lines, %.0f S/s\n", si.lines, si.sample_rate_hz);
    }
    const lmb_analog_input *ai;
    if (lmb_device_analog_input(dev, &ai) == LMB_OK && LMB_HAS(ai, get_info)) {
        lmb_analog_info in = LMB_SIZED(lmb_analog_info);
        if (ai->get_info(ai->self, &in) == LMB_OK) {
            printf("analog-input: %u channels, up to %u per task, %.4g..%.0f S/s\n", in.channels,
                   in.max_task_channels, in.min_rate_hz, in.max_rate_hz);
            print_channels(ai->self, ai->get_channel_info, in.channels);
        }
    }
    const lmb_analog_output *ao;
    if (lmb_device_analog_output(dev, &ao) == LMB_OK && LMB_HAS(ao, get_info)) {
        lmb_analog_info in = LMB_SIZED(lmb_analog_info);
        if (ao->get_info(ao->self, &in) == LMB_OK) {
            printf("analog-output: %u channels, up to %u per task, %.4g..%.0f S/s\n", in.channels,
                   in.max_task_channels, in.min_rate_hz, in.max_rate_hz);
            print_channels(ao->self, ao->get_channel_info, in.channels);
        }
    }
    const lmb_digital_io *dio;
    if (lmb_device_digital_io(dev, &dio) == LMB_OK && LMB_HAS(dio, get_info)) {
        lmb_digital_io_info di = LMB_SIZED(lmb_digital_io_info);
        if (dio->get_info(dio->self, &di) == LMB_OK)
            printf("digital-io: %u lines\n", di.lines);
    }
    const lmb_counter *ctr;
    if (lmb_device_counter(dev, &ctr) == LMB_OK && LMB_HAS(ctr, get_info)) {
        lmb_counter_info ci = LMB_SIZED(lmb_counter_info);
        if (ctr->get_info(ctr->self, &ci) == LMB_OK)
            printf("counter: measurements 0x%x, options 0x%x, timebase %.0f Hz\n", ci.measurements, ci.options,
                   ci.timebase_hz);
    }
    const lmb_frequency_output *fo;
    if (lmb_device_frequency_output(dev, &fo) == LMB_OK && LMB_HAS(fo, get_info)) {
        lmb_frequency_output_info fi = LMB_SIZED(lmb_frequency_output_info);
        if (fo->get_info(fo->self, &fi) == LMB_OK)
            printf("frequency-output: line %u, %.4g..%.4g Hz\n", fi.line, fi.min_hz, fi.max_hz);
    }
    const lmb_dmm *dmm;
    if (lmb_device_dmm(dev, &dmm) == LMB_OK && LMB_HAS(dmm, ranges)) {
        for (int f = LMB_DMM_DC_VOLTS; f <= LMB_DMM_CONTINUITY; f++) {
            lmb_dmm_range r[16];
            size_t n = 0;
            if (dmm->ranges(dmm->self, f, r, 16, &n) != LMB_OK || n == 0)
                continue;
            printf("dmm function %d:", f);
            for (size_t i = 0; i < n && i < 16; i++)
                printf(" %s%s", r[i].label, (r[i].flags & LMB_DMM_RANGE_UNSUPPORTED) ? "(-)" : "");
            printf("\n");
        }
    }
    const lmb_maintenance *mt;
    if (lmb_device_maintenance(dev, &mt) == LMB_OK && LMB_HAS(mt, properties)) {
        lmb_property p[32];
        size_t n = 0;
        if (mt->properties(mt->self, p, 32, &n) == LMB_OK)
            for (size_t i = 0; i < n && i < 32; i++)
                printf("%s: %s: %s\n", p[i].section, p[i].name, p[i].value);
    }
    return 0;
}

static int cmd_selftest(lmb_device *dev)
{
    const lmb_maintenance *mt;
    int rc = lmb_device_maintenance(dev, &mt);
    if (rc != LMB_OK || !LMB_HAS(mt, self_test))
        return fail("self-test", rc != LMB_OK ? rc : LMB_ERR_UNSUPPORTED);
    lmb_check c[32];
    size_t n = 0;
    rc = mt->self_test(mt->self, c, 32, &n);
    if (rc != LMB_OK)
        return fail("self-test", rc);
    int ok = n > 0;
    for (size_t i = 0; i < n && i < 32; i++) {
        printf("%s\t%s\t%s\n", c[i].ok ? "PASS" : "FAIL", c[i].name, c[i].detail);
        ok = ok && c[i].ok;
    }
    return ok ? 0 : 1;
}

static int cmd_plugins(lmb_context *ctx)
{
    size_t n = 0;
    lmb_plugin_info p[32];
    const int rc = lmb_list_plugins(ctx, p, 32, &n);
    if (rc != LMB_OK)
        return fail("plugins", rc);
    if (n == 0)
        printf("no plugins found\n");
    for (size_t i = 0; i < n && i < 32; i++)
        printf("%s\t%s\t%s\t%u families\t%s\t%s\n", p[i].name[0] ? p[i].name : "-",
               p[i].version[0] ? p[i].version : "-", p[i].status == LMB_OK ? "loaded" : lmb_strerror(p[i].status),
               p[i].families, p[i].path[0] ? p[i].path : "(linked in)", p[i].licence);
    return 0;
}

static int cmd_problems(lmb_context *ctx)
{
    size_t n = 0;
    lmb_device_problem p[16];
    const int rc = lmb_list_problems(ctx, p, 16, &n);
    if (rc != LMB_OK)
        return fail("problems", rc);
    if (n == 0)
        printf("none\n");
    for (size_t i = 0; i < n && i < 16; i++)
        printf("%s\t%s\t%s\t%s\n", p[i].family, p[i].where, p[i].driver[0] ? p[i].driver : "-", p[i].detail);
    return 0;
}

typedef struct opts {
    const char *device;
    double seconds, volts;
    lmb_supply_mode supply;
    int power, csv;
} opts;

/* A simulator's named parameters: apply --set NAME=VALUE (numbers, or text for TEXT parameters),
 * then print every parameter with its value. */
static int cmd_sim(lmb_device *dev, char **sets, int nsets)
{
    const lmb_sim_control *sc = NULL;
    int rc = lmb_device_sim_control(dev, &sc);
    if (rc != LMB_OK)
        return fail("sim-control", rc);
    if (!LMB_HAS(sc, parameters) || !sc->parameters) {
        fprintf(stderr, "lmb-tool: this simulator has no named parameters\n");
        return 1;
    }
    size_t n = 0;
    rc = sc->parameters(sc->self, NULL, 0, &n);
    if (rc != LMB_OK)
        return fail("parameters", rc);
    lmb_sim_parameter *ps = calloc(n ? n : 1, sizeof *ps);
    if (!ps)
        return fail("parameters", LMB_ERR_NO_MEM);
    rc = sc->parameters(sc->self, ps, n, &n);
    int status = rc == LMB_OK ? 0 : fail("parameters", rc);
    for (int i = 0; status == 0 && i < nsets; i++) {
        char name[64];
        const char *eq = strchr(sets[i], '=');
        if (!eq || (size_t)(eq - sets[i]) >= sizeof name) {
            fprintf(stderr, "lmb-tool: --set NAME=VALUE, not '%s'\n", sets[i]);
            status = 2;
            break;
        }
        memcpy(name, sets[i], (size_t)(eq - sets[i]));
        name[eq - sets[i]] = 0;
        uint32_t kind = 0;
        for (size_t k = 0; k < n; k++)
            if (!strcmp(ps[k].name, name))
                kind = ps[k].kind;
        rc = kind == LMB_SIM_TEXT ? sc->set_text(sc->self, name, eq + 1) : sc->set_number(sc->self, name, atof(eq + 1));
        if (rc != LMB_OK)
            status = fail(name, rc);
    }
    for (size_t k = 0; status == 0 && k < n; k++) {
        const lmb_sim_parameter *p = &ps[k];
        if (p->kind == LMB_SIM_ACTION) {
            printf("%s\t(action)\t%s\n", p->name, p->label);
        } else if (p->kind == LMB_SIM_TEXT) {
            char text[256] = "";
            sc->get_text(sc->self, p->name, text, sizeof text);
            printf("%s\t%s\t%s\n", p->name, text, p->label);
        } else {
            double v = 0;
            sc->get_number(sc->self, p->name, &v);
            printf("%s\t%.9g%s%s\t%s\n", p->name, v, p->unit[0] ? " " : "", p->unit, p->label);
        }
    }
    free(ps);
    return status;
}

static int cmd_stream(lmb_device *dev, const opts *o)
{
    const lmb_power_supply *ps = NULL;
    const lmb_current_stream *cs = NULL;
    const lmb_logic_input *li = NULL;
    int rc = lmb_device_current_stream(dev, &cs);
    if (rc != LMB_OK)
        return fail("this device has no current stream", rc);
    (void)lmb_device_logic_input(dev, &li);
    const int powered = o->power;
    if (powered || o->supply != LMB_SUPPLY_NONE || o->volts > 0) {
        rc = lmb_device_power_supply(dev, &ps);
        if (rc != LMB_OK)
            return fail("this device has no power supply", rc);
        if (powered || o->supply != LMB_SUPPLY_NONE) {
            rc = ps->set_mode(ps->self, o->supply != LMB_SUPPLY_NONE ? o->supply : LMB_SUPPLY_EXTERNAL);
            if (rc != LMB_OK)
                return fail("set supply mode", rc);
        }
        if (powered || o->volts > 0) {
            rc = ps->set_voltage(ps->self, o->volts > 0 ? o->volts : 3.3, NULL);
            if (rc != LMB_OK)
                return fail("set voltage", rc);
        }
        if (powered && (rc = ps->set_output(ps->self, 1)) != LMB_OK)
            return fail("power on", rc);
    }

    lmb_stream_info si = LMB_SIZED(lmb_stream_info);
    rc = cs->get_info(cs->self, &si);
    if (rc != LMB_OK)
        return fail("stream info", rc);
    const uint64_t want = (uint64_t)(o->seconds * si.sample_rate_hz);
    rc = cs->start(cs->self);
    if (rc != LMB_OK)
        return fail("start", rc);
    if (li && li->start(li->self) != LMB_OK)
        li = NULL;

    FILE *summary = o->csv ? stderr : stdout;
    if (o->csv)
        printf("index,time_s,current_a\n");
    lmb_current_sample buf[1024];
    lmb_logic_sample lbuf[1024];
    uint64_t total = 0, flagged = 0, gaps = 0, lost = 0, transitions = 0;
    double sum = 0, mn = INFINITY, mx = -INFINITY;
    uint32_t last_levels = 0;
    int have_levels = 0, idle = 0, status = 0;
    while (total < want) {
        size_t got = 0;
        uint64_t first = 0;
        rc = cs->read(cs->self, buf, sizeof buf / sizeof *buf, 100, &got, &first);
        if (rc != LMB_OK) {
            status = fail("read", rc);
            break;
        }
        if (got == 0 && ++idle > 30) {
            status = fail("read", LMB_ERR_TIMEOUT);
            break;
        }
        idle = got ? 0 : idle;
        uint64_t idx = first;
        for (size_t i = 0; i < got && total < want; i++, total++) {
            const lmb_current_sample *s = &buf[i];
            if (s->flags & LMB_SAMPLE_GAP) {
                gaps++;
                lost += s->lost;
                if (i > 0)
                    idx += s->lost;
            }
            if (s->flags & LMB_SAMPLE_INVALID) {
                flagged++;
            } else {
                sum += s->current_a;
                mn = fmin(mn, s->current_a);
                mx = fmax(mx, s->current_a);
            }
            if (o->csv)
                printf("%llu,%.6f,%.9e\n", (unsigned long long)idx, (double)idx / si.sample_rate_hz, s->current_a);
            idx++;
        }
        if (li) {
            size_t lgot = 0;
            while (li->read(li->self, lbuf, sizeof lbuf / sizeof *lbuf, 0, &lgot, NULL) == LMB_OK && lgot) {
                for (size_t i = 0; i < lgot; i++) {
                    if (have_levels && lbuf[i].levels != last_levels)
                        transitions++;
                    last_levels = lbuf[i].levels;
                    have_levels = 1;
                }
            }
        }
    }
    cs->stop(cs->self);
    if (li)
        li->stop(li->self);
    if (powered)
        ps->set_output(ps->self, 0);

    const uint64_t valid = total - flagged;
    fprintf(summary, "samples: %llu (%.3f s at %.0f S/s)\n", (unsigned long long)total,
            (double)total / si.sample_rate_hz, si.sample_rate_hz);
    if (valid)
        fprintf(summary, "current: mean %.6e A, min %.6e A, max %.6e A\n", sum / (double)valid, mn, mx);
    fprintf(summary, "gaps: %llu, lost: %llu, invalid: %llu\n", (unsigned long long)gaps,
            (unsigned long long)lost, (unsigned long long)flagged);
    if (li)
        fprintf(summary, "logic: last levels 0x%02x, %llu transitions\n", last_levels,
                (unsigned long long)transitions);
    return status;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        usage();
        return 2;
    }
    const char *cmd = argv[1];
    opts o = {NULL, 1.0, 0.0, LMB_SUPPLY_NONE, 0, 0};
    uint32_t flags = 0;
    const char *plugin_files[16];
    char *sets[32];
    int nsets = 0;
    int nplugin_files = 0, no_plugins = 0;
    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        const int more = i + 1 < argc;
        if (!strcmp(a, "--device") && more)
            o.device = argv[++i];
        else if (!strcmp(a, "--seconds") && more)
            o.seconds = atof(argv[++i]);
        else if (!strcmp(a, "--volts") && more)
            o.volts = atof(argv[++i]);
        else if (!strcmp(a, "--supply") && more) {
            const char *v = argv[++i];
            o.supply = !strcmp(v, "external") ? LMB_SUPPLY_EXTERNAL : !strcmp(v, "internal") ? LMB_SUPPLY_INTERNAL : LMB_SUPPLY_NONE;
            if (o.supply == LMB_SUPPLY_NONE) {
                usage();
                return 2;
            }
        } else if (!strcmp(a, "--power"))
            o.power = 1;
        else if (!strcmp(a, "--csv"))
            o.csv = 1;
        else if (!strcmp(a, "--no-sim"))
            flags |= LMB_ENUM_NO_SIMULATED;
        else if (!strcmp(a, "--sim-only"))
            flags |= LMB_ENUM_ONLY_SIMULATED;
        else if (!strcmp(a, "--plugin") && more && nplugin_files < 16)
            plugin_files[nplugin_files++] = argv[++i];
        else if (!strcmp(a, "--set") && more && nsets < 32)
            sets[nsets++] = argv[++i];
        else if (!strcmp(a, "--no-plugins"))
            no_plugins = 1;
        else {
            usage();
            return 2;
        }
    }
    const int is_list = !strcmp(cmd, "list"), is_info = !strcmp(cmd, "info"), is_stream = !strcmp(cmd, "stream");
    const int is_selftest = !strcmp(cmd, "selftest"), is_plugins = !strcmp(cmd, "plugins"),
              is_problems = !strcmp(cmd, "problems"), is_sim = !strcmp(cmd, "sim");
    const int needs_device = is_info || is_stream || is_selftest || is_sim;
    if (!is_list && !needs_device && !is_plugins && !is_problems) {
        usage();
        return 2;
    }
    if (needs_device && (!o.device || o.seconds <= 0.0 || !isfinite(o.seconds))) {
        usage();
        return 2;
    }

    lmb_context *ctx = NULL;
    int rc = lmb_context_new(LMB_ABI_VERSION, &ctx);
    if (rc == LMB_OK)
        rc = lmb_register_builtin_families(ctx);
    if (rc != LMB_OK) {
        lmb_context_free(ctx);
        return fail("start", rc);
    }
    for (int i = 0; i < nplugin_files; i++) {
        lmb_plugin_info pi;
        const int prc = lmb_load_plugin(ctx, plugin_files[i], &pi);
        if (prc != LMB_OK)
            fprintf(stderr, "lmb-tool: plugin %s: %s\n", plugin_files[i], lmb_strerror(prc));
    }
    if (!no_plugins)
        (void)lmb_load_plugins(ctx, NULL, NULL);
    int status = 0;
    if (is_list) {
        status = cmd_list(ctx, flags);
    } else if (is_plugins) {
        status = cmd_plugins(ctx);
    } else if (is_problems) {
        status = cmd_problems(ctx);
    } else {
        lmb_device *dev = NULL;
        rc = lmb_device_open(ctx, o.device, &dev);
        if (rc != LMB_OK) {
            status = fail(o.device, rc);
        } else {
            status = is_info       ? cmd_info(dev)
                     : is_selftest ? cmd_selftest(dev)
                     : is_sim      ? cmd_sim(dev, sets, nsets)
                                   : cmd_stream(dev, &o);
            lmb_device_close(dev);
        }
    }
    lmb_context_free(ctx);
    return status;
}

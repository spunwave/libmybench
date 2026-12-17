# libmybench

The open device library of [MYBENCH](https://mybench.spunwave.com): plain C11, no Qt, a C ABI, and
MPL-2.0 licensed (see [LICENSING.md](LICENSING.md)). It sits between the app (or the CLI, a headless
MCP server, a web build, Python) and the device drivers. It holds no driver: each device family is a
plugin with its own repository.

> Working name `libmybench-open`: the closed myDAQ driver has moved to `mybench-ni`, and this repository
> takes the `libmybench` name once MYBENCH fetches the driver from its new place. Until the driver's
> CMake package is renamed too, don't install both into the same prefix: both export a package called
> `libmybench`.

## Modules

| Module | Device | Status |
|---|---|---|
| `core` (`libmybench::core`) | the device model | registry, enumeration, open/close, capability facets, error codes, ABI version: plain C ABI, see [docs/DEVICE-MODEL.md](docs/DEVICE-MODEL.md) |
| `builtin` (`libmybench::builtin`) | | `lmb_register_builtin_families`: families compiled in (only where plugins are off, e.g. WebAssembly) |
| `tools` (`lmb-tool`) | | the generic command-line client |

The PPK2 driver (plugin `lmb-ppk2`, its `.ppk2` file format, the serial transport and `ppk2-tool`) lives
in its own repository since libmybench 0.4.0: [spunwave/mybench-ppk2](https://github.com/spunwave/mybench-ppk2).
Its history up to libmybench 0.3.1 is there too (it was `drivers/ppk2/` here).

Every family is a plugin, loaded at run time (`lmb_load_plugins`, see the Plugins section of
[docs/DEVICE-MODEL.md](docs/DEVICE-MODEL.md)): lmb-ppk2 ([mybench-ppk2](https://github.com/spunwave/mybench-ppk2)), and lmb-mybench-ni, the
NI myDAQ (analog and digital I/O, counter, frequency output, DMM, calibration), a closed plugin
distributed as a binary. Hot-plug is polled (`lmb_poll_events`: arrived, left, status changed). Planned: Web Serial, the RP2
component tester, the DSP moved out of the app, and more file formats. The design and order of work are in
MYBENCH's `docs/design/driver-architecture-options.md`.

## The device model API

Applications use three headers and no family-specific code (C11, `libmybench/device.h` and `facets.h`):

```c
lmb_context *ctx;
lmb_context_new(LMB_ABI_VERSION, &ctx);
lmb_load_plugins(ctx, NULL, NULL);            // lmb-ppk2, lmb-mybench-ni, ... wherever they are installed

lmb_device_info list[16]; size_t n;
lmb_enumerate(ctx, 0, list, 16, &n);          // id, family, name, serial, transport, facets mask

lmb_device *dev;
lmb_device_open(ctx, "sim:ppk2", &dev);       // a simulated PPK2, with lmb-ppk2 installed
const lmb_current_stream *cs;
lmb_device_current_stream(dev, &cs);          // LMB_ERR_NO_FACET if the device can't
cs->start(cs->self);
lmb_current_sample buf[1024]; size_t got; uint64_t first;
cs->read(cs->self, buf, 1024, 100 /* ms */, &got, &first);
cs->stop(cs->self);
lmb_device_close(dev);
lmb_context_free(ctx);
```

| | |
|---|---|
| `lmb_context_new`, `lmb_context_free`, `lmb_register_builtin_families` | the registry; families register explicitly |
| `lmb_enumerate`, `lmb_device_open`, `lmb_device_close`, `lmb_device_status` | find, open, release, ask whether it is still there |
| `lmb_device_facet` and typed `lmb_device_power_supply` etc. | capability lookup: vtables `lmb_power_supply`, `lmb_current_stream`, `lmb_logic_input`, and the myDAQ-shaped `lmb_analog_input`, `lmb_analog_output`, `lmb_digital_io` |
| `lmb_status` / `lmb_strerror` | explicit error codes; no exceptions, no aborts |

Streams are pull reads with a timeout, samples carry their index on the device's timeline, and lost
samples are flagged, never skipped silently. [docs/DEVICE-MODEL.md](docs/DEVICE-MODEL.md) has the ABI and
versioning rules, the threading rules, how a driver family plugs in, and how the MYBENCH app consumes it.

## lmb-tool

A generic client built only on that API (no PPK2 code in it):

```sh
lmb-tool list                                   # id, family, name, transport, serial, facets
lmb-tool info --device sim:ppk2
lmb-tool stream --device sim:ppk2 --seconds 1 --power             # mean/min/max current, gaps, logic activity
lmb-tool stream --device sim:ppk2 --seconds 1 --csv > run.csv     # index,time_s,current_a
lmb-tool stream --device ppk2:<serial> --supply internal --volts 3.3 --power --seconds 5
```

## How drivers are written

Each driver has a **protocol core that does no I/O**: commands go in and come out as the bytes to
write, and bytes read go in and come out as parsed data. Nothing in the core blocks, reads a clock or
allocates outside `*_new()`. Every path can be tested with fixed byte vectors (golden tests,
splits at every byte boundary, fuzzing), and the same code runs on the desktop, in WebAssembly and on a
microcontroller. Transports and threads live in a thin layer on top, and the simulator speaks the same
bytes as the hardware, so the simulator path tests the real parser.

## Build

```sh
cmake -S . -B build -G Ninja -DLIBMYBENCH_WERROR=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

| Option | Default | |
|---|---|---|
| `LIBMYBENCH_BUILD_TESTS` / `_TOOLS` | ON | unit tests, `lmb-tool` |
| `LIBMYBENCH_PLUGINS` | ON | the test plugin (plugin loading tests) |
| `LIBMYBENCH_FUZZ` | OFF | instrumented build (clang, ASan/UBSan); the fuzz targets are in mybench-ppk2 |
| `LIBMYBENCH_BUILTIN_PPK2` | OFF | compile the PPK2 family (target `libmybench::ppk2` of a parent project that adds mybench-ppk2) into `libmybench::builtin` |
| `BUILD_SHARED_LIBS` | OFF | shared libraries export only the public API (`lmb_*`) |

Use from CMake: `find_package(libmybench)` and link `libmybench::core` (or `libmybench::builtin`). On Linux and macOS the core uses pthreads.

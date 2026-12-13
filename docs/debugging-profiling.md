# Debugging, Profiling & Leak Verification Guide

## 1. GStreamer Debug Logging (`GST_DEBUG`)

Every element in `libgstcv.so` registers its own `GST_DEBUG_CATEGORY` (`cvkernel`, `cvfocus`, `cvmotion`, `cvoverlay`, `cvprivacy`, `cvrelight`, `cvbeauty`, `cvptz`, `cvchroma`, etc.):

```bash
GST_PLUGIN_PATH=build/Release/plugins GST_DEBUG="cv*:5" \
  gst-launch-1.0 -e videotestsrc num-buffers=10 ! \
  video/x-raw,format=BGR,width=640,height=480 ! \
  cvkernel ! cvrelight ! cvprivacy mode=full ! fakesink
```

Useful debug levels:
- `cv*:3` (`FIXME` / `WARNING` / `ERROR`) — quiet production troubleshooting.
- `cv*:4` (`INFO`) — logs negotiated resolution and pixel format in `set_info`.
- `GST_CAPS:4` — diagnose caps negotiation mismatches with `v4l2src` or `v4l2sink`.

## 2. Pipeline Graph Visualization (DOT -> SVG)

Render full GStreamer element, pad, and negotiated caps graphs as SVG:

```bash
task dot
# Or with a custom pipeline:
./scripts/gst_dot_graph.sh \
  videotestsrc pattern=ball num-buffers=10 ! \
  video/x-raw,format=BGR,width=640,height=480 ! \
  cvfocus ! cvmotion ! cvoverlay ! fakesink
```

Generated `.dot` and `.svg` files are written to `build/dots/`.

## 3. Latency & Resource Profiling (`GST_TRACERS` + `gst-stats-1.0`)

Benchmark per-element processing latency, buffer flow, and CPU/memory usage across 150 frames at `640x480@30`:

```bash
task profile
# Directly:
./scripts/gst_profile.sh
```

This sets:
- `GST_TRACERS="latency(flags=pipeline+element+reported);stats;rusage"`
- `GST_DEBUG="GST_TRACER:7"`
- `GST_DEBUG_FILE="build/profile_trace.log"`

and prints an aggregated latency summary via `gst-stats-1.0`.

## 4. GStreamer Object Leak Detection (`GST_TRACERS="leaks"`)

Both `test_common` and `test_pipeline` call `gst_deinit()` before exiting, allowing GStreamer's built-in leak tracer to verify zero leaked `GstObject` / `GstBuffer` / `GstCaps` / `GstMiniObject` instances:

```bash
task test:leaks
# Directly:
./scripts/gst_leak_check.sh
```

All CTest targets also run with `G_DEBUG=fatal-criticals` so any `g_critical` assertion immediately fails the test suite.

## 5. AddressSanitizer & UndefinedBehaviorSanitizer (`ASan` + `UBSan`)

Build and run the test suite with `-fsanitize=address,undefined`:

```bash
task test:asan
```

> **Note**: `ASAN_OPTIONS=detect_leaks=0:halt_on_error=1` is used when running GStreamer + Qt6 tests under ASan to avoid noise from GLib/GStreamer/Qt one-time static type registrations while still catching every memory safety and UB defect.

## 6. Valgrind Memcheck

Run Valgrind memcheck with `G_SLICE=always-malloc`, `G_DEBUG=gc-friendly`, and the GLib/GStreamer suppression file (`scripts/gst.supp`):

```bash
task test:valgrind
# Directly:
./scripts/gst_valgrind.sh
```

# `gst-cv` — GStreamer OpenCV Plugin Suite & Virtual Camera Studio

`gst-cv` is a modern C++17 GStreamer 1.0 plugin suite (**24 real-time OpenCV video elements** bundled in `plugins/libgstcv.so`) paired with **`cvcam`**, a decoupled Qt6/QML Virtual Camera Studio and headless CLI streaming tool designed for Linux V4L2 cameras and `v4l2loopback` conferencing apps (Microsoft Teams, Google Meet, Zoom, OBS).

---

## 1. Overview & Architecture

### Key Highlights
- **Clean Decoupling**: `plugins/libgstcv.so` statically links Conan's `opencv/4.12.0` (`core` + `imgproc`), while `cvcam` links **only** system GStreamer, Linux V4L2 helpers, and optionally Qt6/QML (`ldd build/Release/cvcam` has zero OpenCV or `libgstcv` dependencies).
- **Zero-Copy Frame Wrapping & Hot-Path Caching**: `GstVideoFrame` planes map directly to `cv::Mat` headers without extra pixel copies; CLAHE instances, remap tables, LUTs, and scratch buffers are cached per element.
- **POD `GstCvAnalysisMeta` Pipeline Bus**: `cvfocus` and `cvmotion` attach zero-allocation sharpness/luma metrics and up to 32 motion bounding boxes directly onto `GstBuffer` metadata, propagated automatically across `cvkernel` and `tee` branches.
- **Idiomatic C++17 & GStreamer Quality**: Lightweight RAII (`gst_raii.hpp`), locale-independent `std::from_chars` parsing, `before_transform` passthrough optimization, `GST_DEBUG_CATEGORY` per element, `clang-format`, `clang-tidy`, `cppcheck`, Doxygen (zero warnings), `GST_TRACERS` leak & latency checks, ASan/UBSan, and Valgrind support.

### Architecture Diagram

```text
+--------------------+      +--------------------+      +--------------------+
| v4l2src /dev/video0| ---> | videoconvert       | ---> | capsfilter (BGR)   |
| (or videotestsrc)  |      | videoscale         |      | WxH@FPS            |
+--------------------+      | videorate          |      +---------+----------+
                            +--------------------+                |
                                                                  v
+---------------------------------------------------------------------------------+
|  Dynamic Plugin Chain (cvfocus -> cvmotion -> cvkernel -> studio/FX -> ...)     |
|  * GstCvAnalysisMeta flows attached to each GstBuffer                           |
+----------------------------------------+----------------------------------------+
                                         |
                                         v
                                    +---------+
                                    |   tee   |
                                    +----+----+
                      +------------------+------------------+
                      |                                     |
                      v                                     v
           +--------------------+                +--------------------+
           | queue (leaky=2)    |                | queue (leaky=2)    |
           | videoconvert       |                | videoconvert       |
           | capsfilter (RGBA)  |                | capsfilter (YUY2)  |
           | appsink            |                | v4l2sink           |
           +---------+----------+                +---------+----------+
                     |                                     |
                     v                                     v
           Qt6 VideoSurfaceItem                   /dev/video10 (v4l2loopback)
           (QML Studio Preview)                   (MS Teams / Browser / Zoom)
```

For deeper architectural details, see [docs/architecture.md](docs/architecture.md).

---

## 2. Repository Layout

```text
.
├── .clang-format                      # C++17 formatting rules (4-space, 100 cols)
├── .clang-tidy                        # bugprone-*, modernize-*, performance-* checks
├── CMakeLists.txt                     # Top-level CMake orchestrator
├── Doxyfile.in                        # Doxygen template (WARN_AS_ERROR = YES)
├── Taskfile.yml                       # Unified build, test, lint, docs, profile & app tasks
├── conanfile.py                       # Conan 2 recipe (OpenCV 4.12.0 core + imgproc)
├── cmake/
│   ├── CompilerWarnings.cmake         # Strict project warnings + SYSTEM third-party includes
│   ├── Doxygen.cmake                  # `docs` target
│   └── Sanitizers.cmake               # Optional ASan + UBSan instrumentation
├── docs/
│   ├── architecture.md                # Pipeline, GstCvAnalysisMeta, QML & V4L2 architecture
│   ├── debugging-profiling.md         # GST_DEBUG, DOT graphs, GST_TRACERS, ASan & Valgrind
│   └── groups.dox                     # Doxygen module group definitions
├── scripts/
│   ├── format.sh                      # clang-format runner (--check or in-place)
│   ├── gst.supp                       # Valgrind suppressions for GLib/GStreamer static init
│   ├── gst_dot_graph.sh               # Exports GST_DEBUG_DUMP_DOT_DIR & renders SVG via dot
│   ├── gst_leak_check.sh              # Runs tests under GST_TRACERS=leaks + fatal-criticals
│   ├── gst_profile.sh                 # 150-frame benchmark via GST_TRACERS + gst-stats-1.0
│   ├── gst_valgrind.sh                # Valgrind memcheck runner with G_SLICE=always-malloc
│   ├── lint.sh                        # Runs clang-tidy & cppcheck on src/ and tests/
│   └── v4l2_setup.sh                  # Loads/verifies v4l2loopback (exclusive_caps=1)
├── src/
│   ├── common/                        # gst_raii, cv_frame, cv_meta, cv_filter_utils, kernel_parser, v4l2_controls
│   ├── plugins/
│   │   ├── plugin.cpp                 # Registers all 24 elements in `libgstcv.so` (`cv` plugin)
│   │   ├── core/                      # cvkernel, cvfocus, cvmotion, cvoverlay
│   │   └── studio/                    # 20 studio, optics, FX & broadcast telemetry elements
│   └── app/                           # cli, gst_pipeline_helpers, pipeline_builder, video_surface, cv_cam_controller, main, qml/
└── tests/
    ├── unit/test_common.cpp           # kernel_parser (incl. LC_NUMERIC), cli, RAII, GstMeta, V4L2
    └── integration/test_pipeline.cpp  # Property fuzzing, format/alpha matrix, tee, passthrough
```

---

## 3. Prerequisites, Conan 2 Strategy & CMake Options

### System Packages (Ubuntu / Debian)
```bash
sudo apt install \
  build-essential cmake ninja-build pkg-config \
  libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
  gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-tools \
  qt6-base-dev qt6-declarative-dev qml6-module-qtquick qml6-module-qtquick-controls \
  qml6-module-qtquick-layouts qml6-module-qtquick-dialogs \
  v4l2loopback-dkms clang-format clang-tidy cppcheck doxygen graphviz valgrind
```

### Conan 2 Dependency Strategy
System GStreamer is consumed via `pkg-config` so `libgstcv.so` matches the host `gst-launch-1.0` ABI. `opencv/4.12.0` (`core` + `imgproc` only, static with `fPIC=True`) is managed by Conan 2 (`conanfile.py`) and linked statically into `libgstcv.so`.

### CMake Options

| Option | Default | Description |
|---|---|---|
| `BUILD_GUI` | `ON` | Build Qt6/QML Studio UI into `cvcam` (`OFF` builds headless CLI only) |
| `BUILD_TESTING` | `ON` | Build and register CTest unit, integration, CLI, and GUI smoke tests |
| `ENABLE_SANITIZERS` | `OFF` | Instrument all targets with `-fsanitize=address,undefined` |
| `BUILD_DOCS` | `ON` | Register the Doxygen `docs` build target |

Conan forwards `with_gui`, `with_tests`, and `with_sanitizers` options directly into these CMake cache variables.

---

## 4. Quick Start

```bash
# Build plugin bundle (build/Release/plugins/libgstcv.so), cvcam, and tests
task build

# Inspect all 24 elements in libgstcv.so
task inspect

# Launch Qt6/QML Virtual Cam Studio
task app:gui

# Set up v4l2loopback virtual camera (/dev/video10) for MS Teams (exclusive_caps=1)
task app:loopback-setup
# Or check status without sudo:
./scripts/v4l2_setup.sh --check
```

### MS Teams / Chrome Virtual Camera Notes
- `v4l2loopback` **must** be loaded with `exclusive_caps=1`:
  ```bash
  sudo modprobe v4l2loopback video_nr=10 card_label="CV Virtual Camera" exclusive_caps=1
  ```
- Output pixel format defaults to **`YUY2`**, which is accepted natively by Chromium, Microsoft Teams, Zoom, and Firefox.

---

## 5. Qt6/QML Studio UI & QML API Reference

Launching `./build/Release/cvcam` (or `task app:gui`) opens the Qt6/QML Studio interface powered by two registered QML types in module `CvCam 1.0`:

- **`VideoSurface`** (`cvcam::VideoSurfaceItem`): thread-safe `QQuickPaintedItem` displaying RGBA frames pulled from `appsink`.
- **`CvCamController`** (`cvcam::CvCamController`, singleton):
  - **Properties**: `inputDevices`, `selectedInputDevice`, `outputDevice`, `sinkFormat`, `resolutionPreset`, `v4l2OutputEnabled`, `v4l2OutputReady`, `modprobeCommand`, `availablePlugins`, `running`, `statusText`, `lastError`.
  - **Invokables**:
    - `refreshDevices()` — re-scans `/dev/video*` capture/output nodes.
    - `loadPluginFile(pathOrUrl)` — loads an external `.so` GStreamer plugin dynamically via `gst_plugin_load_file()`.
    - `inspectElementProperties(factoryName)` — introspects GObject `GParamSpec` metadata to generate controls dynamically.
    - `setPluginProperty(factoryName, propName, value)` — applies property updates live without restarting the stream.
    - `setPluginEnabled(factoryName, enabled)`, `movePlugin(factoryName, delta)`, `disableAllFancyPlugins()`.
    - `start()`, `stop()`, `restart()`, `copyToClipboard(text)`, `clearError()`.

---

## 6. Headless CLI Reference

`cvcam` can run purely headless without Qt GUI initialization (even when compiled with `BUILD_GUI=OFF`):

```bash
# List accessible V4L2 devices
./build/Release/cvcam --list-devices

# Stream webcam to MS Teams loopback device with sharpen + HUD
./build/Release/cvcam --headless \
  --input /dev/video0 --output /dev/video10 --sink-format YUY2 \
  --width 1280 --height 720 --fps 30 \
  --kernel sharpen --strength 0.8 --hud --grid

# Headless smoke pipeline with videotestsrc + fakesink
./build/Release/cvcam --headless \
  --test-src ball --num-buffers 30 --fakesink \
  --kernel edge --peaking --peaking-color cyan --motion --hud --histogram
```

Key flags: `--headless`, `--gui-smoke`, `--list-devices`, `--input <dev>`, `--test-src <pattern>`, `--width`, `--height`, `--fps`, `--num-buffers`, `--output <dev>`, `--sink-format YUY2|I420|NV12`, `--fakesink`, `--preview`, `--kernel sharpen|edge|emboss|blur|identity|none`, `--matrix <csv>`, `--strength <0..1>`, `--split <0..1>`, `--peaking`, `--peaking-color green|red|cyan|yellow`, `--motion`, `--min-area <px>`, `--hud` / `--no-hud`, `--grid`, `--crosshair`, `--histogram`, `--title <text>`.

---

## 7. Complete GStreamer Elements & Properties Reference

### Core Elements (`src/plugins/core/`)

| Element | Formats | Key Properties | Description |
|---|---|---|---|
| `cvkernel` | BGR, RGB, BGRA, RGBA, GRAY8, NV12, I420 | `kernel` (`sharpen\|edge\|emboss\|blur\|identity`), `matrix`, `strength`, `split` | Preset or custom 3x3/5x5 OpenCV convolution filter with blend & split-screen; propagates `GstCvAnalysisMeta` |
| `cvfocus` | BGR, RGB, BGRA, RGBA, GRAY8, NV12, I420 | `peaking`, `peaking-threshold`, `peaking-color`, `analyze-interval`, `roi-scale` | Variance-of-Laplacian sharpness & mean luma analyzer into `GstCvAnalysisMeta` + optional focus peaking |
| `cvmotion` | BGR, RGB, BGRA, RGBA, GRAY8, NV12, I420 | `enabled`, `threshold`, `min-area`, `max-boxes`, `blur-size`, `dilate-iterations` | Frame-differencing motion contour detector attaching up to 32 `GstCvBox` entries; passthrough when disabled |
| `cvoverlay` | BGR, RGB, BGRA, RGBA | `hud`, `crosshair`, `grid`, `draw-meta`, `histogram`, `v4l2-device`, `v4l2-poll-interval`, `title`, `hud-opacity` | Telemetry HUD, rule-of-thirds grid, crosshair, metadata boxes, V4L2 readout, and 32-bin RGB histogram; passthrough when all toggles are off |

### Studio, Optics, FX & Telemetry Elements (`src/plugins/studio/`, all support `{ BGR, RGB, BGRA, RGBA }`)

| Element | Category | Key Properties | Description |
|---|---|---|---|
| `cvprivacy` | Studio | `mode` (`motion\|full\|border`), `blur-strength`, `padding`, `fallback-full` | Blurs motion ROIs, outer border, or full frame |
| `cvrelight` | Studio | `clip-limit`, `tile-size`, `warmth`, `vignette` | Cached CIE Lab CLAHE key-light, warmth shift, and radial vignette |
| `cvbeauty` | Studio | `smooth`, `detail`, `saturation` | Bilateral skin smoothing + high-pass detail pop + HSV saturation |
| `cvptz` | Studio | `auto-follow`, `zoom`, `pan-x`, `pan-y`, `smoothing` | Digital pan/tilt/zoom with EMA tracking on `GstCvAnalysisMeta` centroids |
| `cvchroma` | Studio | `bg-mode` (`blur\|solid`), `hue`, `hue-tol`, `sat-min`, `val-min`, `feather`, `bg-r/g/b` | HSV chroma key with soft feathered matte compositing |
| `cvcartoon` | FX | `levels`, `edge-block`, `smooth-passes` | Cel-shaded comic book quantization with adaptive ink edges |
| `cvthermal` | FX | `palette` (`turbo\|inferno\|jet\|hot\|magma\|viridis\|ocean`), `auto-range`, `show-scale` | FLIR-style false-color thermal colormap + cached gradient legend |
| `cvnight` | FX | `gain`, `phosphor` (`green\|amber\|white`), `scanlines`, `noise` | Night-vision CLAHE amplifier with phosphor tint, grain, and scanlines |
| `cvglitch` | FX | `chroma-shift`, `slice-intensity`, `scanlines` | Chromatic aberration shift, horizontal slicing, and CRT scanlines |
| `cvhalftone` | FX | `style` (`pixelate\|dots\|blocks`), `block-size` | Mosaic pixelation, dot-matrix halftone, and retro block grid |
| `cvneon` | FX | `low-thresh`, `high-thresh`, `glow`, `bg-dim`, `color` | Glowing Canny neon edges with Gaussian bloom |
| `cvsketch` | FX | `blur-size`, `contrast`, `sepia` | Color-dodge pencil/charcoal sketch with optional sepia tone |
| `cvkaleido` | FX | `mode` (`mirror-h\|mirror-v\|quad\|kaleido-6`), `sectors` | Cached radial kaleidoscope and mirror symmetry |
| `cvlens` | Optics | `k1`, `k2`, `zoom` | Cached radial barrel/pincushion/fisheye distortion remap |
| `cvtiltshift` | Optics | `center-y`, `band`, `blur-size`, `saturation` | Selective horizontal sharp focus band miniature effect |
| `cvlut` | Optics | `preset` (`teal-orange\|noir\|matrix\|sunset\|cyber\|kodak`), `strength`, `contrast`, `gamma` | Cached 256-entry 1D RGB LUT cinema color grading |
| `cvshake` | Optics | `enabled`, `smoothing`, `max-shift`, `auto-crop` | Translational EIS stabilization using phase correlation |
| `cvtrails` | Telemetry | `mode` (`echo\|light-paint\|strobe`), `decay`, `strobe-interval` | Temporal motion echo, peak light-painting trails, and strobe freeze |
| `cvscope` | Telemetry | `mode` (`waveform\|parade\|both`), `opacity`, `full-screen` | Live broadcast luminance waveform and RGB parade scopes |
| `cvfeatures` | Telemetry | `max-corners`, `quality`, `draw-lines`, `draw-circles` | Optical feature HUD (Shi-Tomasi corners, Hough lines & circles) |

### Example `tee` Clean/Overlay Pipeline
```bash
GST_PLUGIN_PATH=build/Release/plugins gst-launch-1.0 -e \
  videotestsrc pattern=ball num-buffers=60 ! \
  video/x-raw,format=BGR,width=640,height=480,framerate=30/1 ! \
  cvfocus peaking=false ! cvmotion min-area=100 ! cvkernel kernel=sharpen ! \
  tee name=t \
  t. ! queue ! cvoverlay hud=true histogram=true title="PREVIEW" ! videoconvert ! autovideosink \
  t. ! queue ! fakesink
```

---

## 8. Debugging, Profiling, Testing & Code Quality

| Command | Purpose |
|---|---|
| `task format` / `task format:check` | Format C++ sources with `clang-format` or verify 0 diffs |
| `task lint` | Run `clang-tidy` + `cppcheck` across `src/` and `tests/` |
| `task docs` | Build Doxygen HTML API docs (`build/Release/docs/html/index.html`) with `WARN_AS_ERROR=YES` |
| `task test` | Run CTest (`test_common`, `test_pipeline`, `test_cvcam_headless`, `test_cvcam_gui_smoke`) + smoke pipelines |
| `task test:leaks` | Run unit & integration tests under `GST_TRACERS="leaks"` + `G_DEBUG="fatal-criticals"` |
| `task test:asan` | Build and test with `-fsanitize=address,undefined` |
| `task test:valgrind` | Run Valgrind memcheck with `G_SLICE=always-malloc` and `scripts/gst.supp` |
| `task profile` | Run 150-frame `GST_TRACERS="latency;stats;rusage"` benchmark + `gst-stats-1.0` |
| `task dot` | Export pipeline DOT graphs and render `.svg` diagrams in `build/dots/` |

See [docs/debugging-profiling.md](docs/debugging-profiling.md) for detailed recipes.

---

## 9. Adding a New Plugin

1. **Create header & source** under `src/plugins/studio/gstcv<name>.hpp` and `.cpp`:
   - Document the header with `@file`, `@brief`, `@ingroup gstcv_plugins_studio`, `@par Supported Formats`, and `@par GObject Properties`.
   - Use `gstcv::make_color_sink_template()` / `make_color_src_template()` and `gstcv::register_color_pad_templates(...)`.
   - Store C++ state (OpenCV scratch `cv::Mat`, cached LUTs/CLAHE, `std::string` properties) in a dedicated `struct <Name>State` managed with `gstcv::init_state(self->state)` / `gstcv::destroy_state(self->state)`.
   - Guard all property reads/writes with `gstcv::ObjectLock lock(self);` and use `gstcv::kPropReadWrite`.
   - Add `GST_DEBUG_CATEGORY_STATIC`, log negotiated caps in `set_info`, and implement `before_transform` passthrough when a no-op configuration exists.
2. **Register** the element in `src/plugins/plugin.cpp` (`gst_element_register`) and add the `.cpp` to the `gstcv` target in `CMakeLists.txt` — or compile it as a standalone `.so` and load it at runtime in `cvcam` via `Load Plugin...` (`CvCamController::loadPluginFile()`).
3. **Verify**: add the factory name to `kAllElements` in `tests/integration/test_pipeline.cpp` so property fuzzing and the `{ BGR, RGB, BGRA, RGBA }` alpha-integrity test cover it automatically.

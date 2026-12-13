# Architecture Overview

## High-Level Pipeline & Decoupling

`gst-cv` separates video processing (**OpenCV** + **GStreamer plugins**) from camera orchestration (**`cvcam`** Qt6/QML + CLI app) at the shared-library boundary:

- **`plugins/libgstcv.so`** (`cv` GStreamer plugin): statically links Conan's `opencv/4.12.0` (`core` + `imgproc`) and exports 24 GStreamer `GstVideoFilter` elements.
- **`cvcam`** binary: links **only** against `libgstcv_v4l2`, system GStreamer (`gstreamer-1.0`, `gstreamer-app-1.0`), and optionally Qt6/QML (`BUILD_GUI=ON`). It never links OpenCV or `libgstcv.so`; instead it discovers plugins at runtime via `gst_registry_scan_path(<exe_dir>/plugins)` and dynamic `loadPluginFile()` (`gst_plugin_load_file`).

```text
+--------------------+      +-------------------+      +--------------------+
| v4l2src /dev/video0| ---> | videoconvert      | ---> | capsfilter (BGR)   |
| (or videotestsrc)  |      | videoscale        |      | WxH@FPS            |
+--------------------+      | videorate         |      +---------+----------+
                            +-------------------+                |
                                                                 v
+---------------------------------------------------------------------------------+
|  Dynamic Plugin Chain (e.g. cvfocus -> cvmotion -> cvkernel -> cvrelight ->     |
|  cvoverlay).  GstCvAnalysisMeta flows attached to each GstBuffer.               |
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

## `GstCvAnalysisMeta` Lifecycle

`GstCvAnalysisMeta` (`src/common/cv_meta.hpp`) is a fixed-size POD `GstMeta` structure carrying:

- Focus analysis results (`has_focus_metrics`, `sharpness_score`, `mean_luma`) populated by `cvfocus`.
- Motion bounding boxes (`has_motion_boxes`, `num_boxes`, `boxes[32]`) populated by `cvmotion`.

Design guarantees:

1. **Tagless registration**: `gst_meta_api_type_register("GstCvAnalysisMetaAPI", {nullptr})` ensures `GstBaseTransform` preserves the metadata by default across pass-through and copy transforms.
2. **Out-of-place propagation**: `cvkernel` explicitly returns `TRUE` for `GST_CV_ANALYSIS_META_API_TYPE` in `transform_meta`, so `cvfocus ! cvmotion ! cvkernel ! cvoverlay` retains both focus and motion metadata intact.
3. **`tee` clean/overlay splitting**: Downstream of `tee`, buffers share metadata read-only; `cvoverlay` on one branch renders HUD/boxes while a clean recording or virtual camera branch receives unmodified pixels.
4. **Zero heap pointers inside metadata**: Because `GstCvAnalysisMeta` is pure POD, deep copies (`gst_buffer_copy_deep`) require only a flat `std::memcpy` with zero leak risk.

## Qt6/QML Studio UI & Live Property Updates

`CvCamController` (`src/app/cv_cam_controller.hpp`) exposes the studio pipeline to QML:

- **Dynamic Discovery**: Scans `<exe_dir>/plugins/*.so` on startup and supports loading arbitrary third-party GStreamer `.so` plugins at runtime via `loadPluginFile(pathOrUrl)`.
- **GObject Introspection**: `inspectElementProperties(factoryName)` reflects `GParamSpec` metadata (`bool`, `int`, `uint`, `float`, `double`, `string`, `enum`) so `PluginCard.qml` generates sliders, toggles, combo boxes, and text inputs automatically without hardcoding plugin properties.
- **Lock-Free / Live Updates**: Calling `setPluginProperty(factory, prop, value)` updates live running elements immediately via `g_object_set` / `gst_util_set_object_arg` without restarting the pipeline; every plugin guards property access with `gstcv::ObjectLock`.
- **Reordering & Toggling**: `movePlugin()` and `setPluginEnabled()` trigger a clean `stop()` + `start()` transition.

## MS Teams & Browser `v4l2loopback` Compatibility

Chromium-based conferencing apps (Microsoft Teams, Google Meet, Zoom web) enforce two strict V4L2 constraints on virtual cameras:

1. **`exclusive_caps=1`**: Prevents the loopback node from advertising both `VIDEO_CAPTURE` and `VIDEO_OUTPUT` simultaneously until a producer opens it, which otherwise causes Chromium's V4L2 enumerator to ignore the device.
2. **`YUY2` pixel format**: `YUY2` (4:2:2 packed) is universally accepted by Chrome/Teams/Firefox V4L2 capture backends, whereas `BGR`/`RGBA` often fail caps negotiation. `cvcam` defaults to `--sink-format YUY2` and converts at the final `v4l2sink` branch (`videoconvert ! video/x-raw,format=YUY2 ! v4l2sink sync=false`).

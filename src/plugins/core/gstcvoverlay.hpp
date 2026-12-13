/**
 * @file gstcvoverlay.hpp
 * @brief GStreamer element @c cvoverlay — telemetry HUD, composition grid, crosshair, metadata
 * boxes, and live 32-bin RGB histogram overlay.
 * @ingroup gstcv_plugins_core
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c hud (@c gboolean, default: @c TRUE): Render semi-transparent telemetry HUD.
 * - @c crosshair (@c gboolean, default: @c FALSE): Render center alignment crosshair.
 * - @c grid (@c gboolean, default: @c FALSE): Render rule-of-thirds and safe-area grid.
 * - @c draw-meta (@c gboolean, default: @c TRUE): Render @ref GstCvAnalysisMeta motion boxes.
 * - @c histogram (@c gboolean, default: @c FALSE): Render 32-bin RGB histogram.
 * - @c v4l2-device (@c gchar*, default: @c ""): Optional V4L2 device to poll for HUD telemetry.
 * - @c v4l2-poll-interval (@c guint, 1..300, default: 30): Frame interval for V4L2 polling.
 * - @c title (@c gchar*, default: @c ""): Optional custom HUD header text.
 * - @c hud-opacity (@c gdouble, 0.0..1.0, default: 0.65): Panel background opacity.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvOverlay. */
#define GST_TYPE_CV_OVERLAY (gst_cv_overlay_get_type())
G_DECLARE_FINAL_TYPE(GstCvOverlay, gst_cv_overlay, GST, CV_OVERLAY, GstVideoFilter)

G_END_DECLS

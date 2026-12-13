/**
 * @file gstcvfocus.hpp
 * @brief GStreamer element @c cvfocus — Laplacian sharpness analyzer and focus peaking overlay.
 * @ingroup gstcv_plugins_core
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA, @c GRAY8, @c NV12, @c I420.
 *
 * @par GObject Properties
 * - @c peaking (@c gboolean, default: @c FALSE): Highlight sharp edges in-place.
 * - @c peaking-threshold (@c gdouble, 1.0..255.0, default: 35.0): Edge magnitude threshold.
 * - @c peaking-color (@ref GstCvFocusColor, default: @c green): Highlight color.
 * - @c analyze-interval (@c guint, 1..60, default: 1): Frame cadence for sharpness computation.
 * - @c roi-scale (@c gdouble, 0.25..1.0, default: 0.5): Downscale factor for analysis.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvFocus. */
#define GST_TYPE_CV_FOCUS (gst_cv_focus_get_type())
G_DECLARE_FINAL_TYPE(GstCvFocus, gst_cv_focus, GST, CV_FOCUS, GstVideoFilter)

/**
 * @brief Highlight color choices for @c cvfocus peaking.
 */
typedef enum {
    GST_CV_FOCUS_COLOR_GREEN = 0, ///< Neon green highlight.
    GST_CV_FOCUS_COLOR_RED,       ///< High-contrast red highlight.
    GST_CV_FOCUS_COLOR_CYAN,      ///< Bright cyan highlight.
    GST_CV_FOCUS_COLOR_YELLOW,    ///< High-visibility yellow highlight.
} GstCvFocusColor;

/** @brief GType macro for @ref GstCvFocusColor. */
#define GST_TYPE_CV_FOCUS_COLOR (gst_cv_focus_color_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvFocusColor.
 * @return Enum @c GType.
 */
GType gst_cv_focus_color_get_type(void);

G_END_DECLS

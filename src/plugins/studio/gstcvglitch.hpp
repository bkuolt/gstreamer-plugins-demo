/**
 * @file gstcvglitch.hpp
 * @brief GStreamer element @c cvglitch — cyberpunk chromatic aberration, slicing, and scanlines.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c chroma-shift (@c gint, 0..30, default: 8): Horizontal R/B chromatic shift in pixels.
 * - @c slice-intensity (@c gdouble, 0.0..1.0, default: 0.35): Row-slicing displacement intensity.
 * - @c scanlines (@c gboolean, default: @c TRUE): Darken every third scanline.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvGlitch. */
#define GST_TYPE_CV_GLITCH (gst_cv_glitch_get_type())
G_DECLARE_FINAL_TYPE(GstCvGlitch, gst_cv_glitch, GST, CV_GLITCH, GstVideoFilter)

G_END_DECLS

/**
 * @file gstcvcartoon.hpp
 * @brief GStreamer element @c cvcartoon — cel-shaded comic book filter with adaptive ink edges.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c levels (@c gint, 2..12, default: 6): Color quantization levels per channel.
 * - @c edge-block (@c gint, 3..21, default: 9): Adaptive threshold ink block size.
 * - @c smooth-passes (@c gint, 1..4, default: 2): Bilateral smoothing iterations.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvCartoon. */
#define GST_TYPE_CV_CARTOON (gst_cv_cartoon_get_type())
G_DECLARE_FINAL_TYPE(GstCvCartoon, gst_cv_cartoon, GST, CV_CARTOON, GstVideoFilter)

G_END_DECLS

/**
 * @file gstcvsketch.hpp
 * @brief GStreamer element @c cvsketch — color-dodge pencil/charcoal sketch with optional sepia.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c blur-size (@c gint, 5..51, default: 21): Dodge Gaussian blur kernel size.
 * - @c contrast (@c gdouble, 0.5..2.0, default: 1.1): Sketch contrast multiplier.
 * - @c sepia (@c gboolean, default: @c FALSE): Apply warm sepia paper tint.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvSketch. */
#define GST_TYPE_CV_SKETCH (gst_cv_sketch_get_type())
G_DECLARE_FINAL_TYPE(GstCvSketch, gst_cv_sketch, GST, CV_SKETCH, GstVideoFilter)

G_END_DECLS

/**
 * @file gstcvlens.hpp
 * @brief GStreamer element @c cvlens — cached radial barrel/pincushion/fisheye lens distortion.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c k1 (@c gdouble, -0.8..0.8, default: -0.35): Primary radial distortion coefficient.
 * - @c k2 (@c gdouble, -0.5..0.5, default: 0.0): Secondary radial distortion coefficient.
 * - @c zoom (@c gdouble, 0.5..2.0, default: 1.0): Optical scale compensation.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvLens. */
#define GST_TYPE_CV_LENS (gst_cv_lens_get_type())
G_DECLARE_FINAL_TYPE(GstCvLens, gst_cv_lens, GST, CV_LENS, GstVideoFilter)

G_END_DECLS

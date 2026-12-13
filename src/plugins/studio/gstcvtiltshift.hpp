/**
 * @file gstcvtiltshift.hpp
 * @brief GStreamer element @c cvtiltshift — selective horizontal focus band miniature effect.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c center-y (@c gdouble, 0.1..0.9, default: 0.5): Normalized vertical center of sharp band.
 * - @c band (@c gdouble, 0.05..0.5, default: 0.18): Normalized height of the in-focus band.
 * - @c blur-size (@c gint, 5..45, default: 21): Out-of-focus Gaussian blur kernel size.
 * - @c saturation (@c gdouble, 1.0..1.8, default: 1.25): Miniature color saturation boost.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvTiltShift. */
#define GST_TYPE_CV_TILTSHIFT (gst_cv_tiltshift_get_type())
G_DECLARE_FINAL_TYPE(GstCvTiltShift, gst_cv_tiltshift, GST, CV_TILTSHIFT, GstVideoFilter)

G_END_DECLS

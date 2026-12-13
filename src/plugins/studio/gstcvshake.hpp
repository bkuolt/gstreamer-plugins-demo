/**
 * @file gstcvshake.hpp
 * @brief GStreamer element @c cvshake — phase-correlation electronic image stabilization (EIS).
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c enabled (@c gboolean, default: @c TRUE): Enable or bypass stabilization.
 * - @c smoothing (@c gdouble, 0.05..0.5, default: 0.15): Trajectory EMA smoothing factor.
 * - @c max-shift (@c gdouble, 5.0..60.0, default: 24.0): Maximum corrective translation in pixels.
 * - @c auto-crop (@c gboolean, default: @c TRUE): Zoom slightly to hide warped border edges.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvShake. */
#define GST_TYPE_CV_SHAKE (gst_cv_shake_get_type())
G_DECLARE_FINAL_TYPE(GstCvShake, gst_cv_shake, GST, CV_SHAKE, GstVideoFilter)

G_END_DECLS

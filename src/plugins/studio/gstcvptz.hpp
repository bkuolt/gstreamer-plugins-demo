/**
 * @file gstcvptz.hpp
 * @brief GStreamer element @c cvptz — digital pan/tilt/zoom with motion-centroid auto-tracking.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c auto-follow (@c gboolean, default: @c TRUE): Track @ref GstCvAnalysisMeta motion centroids.
 * - @c zoom (@c gdouble, 1.0..3.0, default: 1.35): Digital zoom magnification factor.
 * - @c pan-x (@c gdouble, -1.0..1.0, default: 0.0): Manual horizontal pan offset.
 * - @c pan-y (@c gdouble, -1.0..1.0, default: 0.0): Manual vertical pan offset.
 * - @c smoothing (@c gdouble, 0.02..0.5, default: 0.12): EMA tracking smoothing coefficient.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvPtz. */
#define GST_TYPE_CV_PTZ (gst_cv_ptz_get_type())
G_DECLARE_FINAL_TYPE(GstCvPtz, gst_cv_ptz, GST, CV_PTZ, GstVideoFilter)

G_END_DECLS

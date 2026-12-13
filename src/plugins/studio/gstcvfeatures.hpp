/**
 * @file gstcvfeatures.hpp
 * @brief GStreamer element @c cvfeatures — optical feature HUD (Shi-Tomasi corners, Hough
 * lines/circles).
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c max-corners (@c gint, 10..200, default: 60): Maximum Shi-Tomasi corners tracked.
 * - @c quality (@c gdouble, 0.005..0.2, default: 0.02): Minimum corner quality threshold.
 * - @c draw-lines (@c gboolean, default: @c FALSE): Overlay probabilistic Hough line segments.
 * - @c draw-circles (@c gboolean, default: @c FALSE): Overlay Hough gradient circles.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvFeatures. */
#define GST_TYPE_CV_FEATURES (gst_cv_features_get_type())
G_DECLARE_FINAL_TYPE(GstCvFeatures, gst_cv_features, GST, CV_FEATURES, GstVideoFilter)

G_END_DECLS

/**
 * @file gstcvmotion.hpp
 * @brief GStreamer element @c cvmotion — frame-differencing motion detector attaching
 * @ref GstCvAnalysisMeta bounding boxes.
 * @ingroup gstcv_plugins_core
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA, @c GRAY8, @c NV12, @c I420.
 *
 * @par GObject Properties
 * - @c enabled (@c gboolean, default: @c TRUE): Enable or bypass motion detection.
 * - @c threshold (@c gint, 1..255, default: 25): Frame-difference binary threshold.
 * - @c min-area (@c guint, 10..1000000, default: 500): Minimum contour area in pixels.
 * - @c max-boxes (@c guint, 1..32, default: 10): Maximum boxes written to metadata.
 * - @c blur-size (@c guint, 1..31, default: 11): Pre-diff Gaussian blur kernel size.
 * - @c dilate-iterations (@c guint, 0..10, default: 2): Morphological dilation iterations.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvMotion. */
#define GST_TYPE_CV_MOTION (gst_cv_motion_get_type())
G_DECLARE_FINAL_TYPE(GstCvMotion, gst_cv_motion, GST, CV_MOTION, GstVideoFilter)

G_END_DECLS

/**
 * @file gstcvnavroi.hpp
 * @brief GStreamer element @c cvnavroi — interactive ROI selector via upstream @c GstNavigation.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c enabled (@c gboolean, default: @c TRUE): Enable ROI tagging and navigation handling.
 * - @c draw-roi (@c gboolean, default: @c TRUE): Draw active ROI outline on frame.
 * - @c roi-x, @c roi-y, @c roi-w, @c roi-h (@c gdouble, 0.0..1.0, default: 0.0): Normalized ROI.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvNavRoi. */
#define GST_TYPE_CV_NAV_ROI (gst_cv_nav_roi_get_type())
G_DECLARE_FINAL_TYPE(GstCvNavRoi, gst_cv_nav_roi, GST, CV_NAV_ROI, GstVideoFilter)

G_END_DECLS

/**
 * @file gstcvmatch.hpp
 * @brief GStreamer element @c cvmatch — normalized template matching and correlation tracker.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c freeze-template (@c gboolean, default: @c FALSE): Lock current ROI as search template.
 * - @c roi-x, @c roi-y, @c roi-w, @c roi-h (@c gdouble, 0.05..0.95): Normalized template ROI.
 * - @c threshold (@c gdouble, 0.1..0.99, default: 0.70): Minimum correlation confidence.
 * - @c draw-box (@c gboolean, default: @c TRUE): Draw matched bounding box and score.
 * - @c write-meta (@c gboolean, default: @c TRUE): Emit matched box into @ref GstCvAnalysisMeta.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvMatch. */
#define GST_TYPE_CV_MATCH (gst_cv_match_get_type())
G_DECLARE_FINAL_TYPE(GstCvMatch, gst_cv_match, GST, CV_MATCH, GstVideoFilter)

G_END_DECLS

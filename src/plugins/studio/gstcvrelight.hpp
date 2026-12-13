/**
 * @file gstcvrelight.hpp
 * @brief GStreamer element @c cvrelight — CIE Lab CLAHE studio key-light, warmth, and vignette.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c clip-limit (@c gdouble, 0.5..8.0, default: 2.2): CLAHE contrast clip limit.
 * - @c tile-size (@c gint, 4..16, default: 8): CLAHE grid tile dimension.
 * - @c warmth (@c gdouble, -30.0..30.0, default: 4.0): Lab color temperature shift.
 * - @c vignette (@c gdouble, 0.0..0.8, default: 0.25): Radial corner darkening strength.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvRelight. */
#define GST_TYPE_CV_RELIGHT (gst_cv_relight_get_type())
G_DECLARE_FINAL_TYPE(GstCvRelight, gst_cv_relight, GST, CV_RELIGHT, GstVideoFilter)

G_END_DECLS

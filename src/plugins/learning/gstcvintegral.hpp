/**
 * @file gstcvintegral.hpp
 * @brief GStreamer element @c cvintegral — summed-area table box blur and Bradley thresholding.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c mode (@ref GstCvIntegralMode, default: @c bradley-threshold): Processing mode.
 * - @c radius (@c gint, 1..100, default: 15): Half-window radius in pixels.
 * - @c sensitivity (@c gdouble, 0.01..0.5, default: 0.15): Bradley threshold sensitivity.
 * - @c parallel (@c gboolean, default: @c TRUE): Execute row loop via @c cv::parallel_for_.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvIntegral. */
#define GST_TYPE_CV_INTEGRAL (gst_cv_integral_get_type())
G_DECLARE_FINAL_TYPE(GstCvIntegral, gst_cv_integral, GST, CV_INTEGRAL, GstVideoFilter)

/**
 * @brief Processing modes for @c cvintegral.
 */
typedef enum {
    GST_CV_INTEGRAL_BOX_BLUR = 0,      ///< Constant-time O(1) integral box blur.
    GST_CV_INTEGRAL_BRADLEY_THRESHOLD, ///< Bradley-Roth adaptive local thresholding.
} GstCvIntegralMode;

/** @brief GType macro for @ref GstCvIntegralMode. */
#define GST_TYPE_CV_INTEGRAL_MODE (gst_cv_integral_mode_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvIntegralMode.
 * @return Enum @c GType.
 */
GType gst_cv_integral_mode_get_type(void);

G_END_DECLS

/**
 * @file gstcvneon.hpp
 * @brief GStreamer element @c cvneon — glowing Canny neon edges with Gaussian bloom.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c low-thresh (@c gdouble, 10.0..200.0, default: 60.0): Canny lower edge threshold.
 * - @c high-thresh (@c gdouble, 20.0..255.0, default: 150.0): Canny upper edge threshold.
 * - @c glow (@c gint, 3..31, default: 11): Gaussian bloom kernel size.
 * - @c bg-dim (@c gdouble, 0.0..1.0, default: 0.25): Original frame brightness factor.
 * - @c color (@ref GstCvNeonColor, default: @c cyan): Neon edge glow color.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvNeon. */
#define GST_TYPE_CV_NEON (gst_cv_neon_get_type())
G_DECLARE_FINAL_TYPE(GstCvNeon, gst_cv_neon, GST, CV_NEON, GstVideoFilter)

/**
 * @brief Neon glow color palettes for @c cvneon.
 */
typedef enum {
    GST_CV_NEON_CYAN = 0, ///< Electric cyan glow.
    GST_CV_NEON_MAGENTA,  ///< Synthwave magenta glow.
    GST_CV_NEON_LIME,     ///< Acid lime glow.
    GST_CV_NEON_ORANGE,   ///< Warm neon orange glow.
} GstCvNeonColor;

/** @brief GType macro for @ref GstCvNeonColor. */
#define GST_TYPE_CV_NEON_COLOR (gst_cv_neon_color_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvNeonColor.
 * @return Enum @c GType.
 */
GType gst_cv_neon_color_get_type(void);

G_END_DECLS

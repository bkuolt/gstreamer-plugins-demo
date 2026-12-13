/**
 * @file gstcvnight.hpp
 * @brief GStreamer element @c cvnight — CLAHE night-vision amplifier with phosphor tint and grain.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c gain (@c gdouble, 1.0..6.0, default: 2.5): CLAHE amplification clip limit.
 * - @c phosphor (@ref GstCvNightPhosphor, default: @c green): Night-vision phosphor tint.
 * - @c scanlines (@c gdouble, 0.0..0.6, default: 0.25): Horizontal scanline darkening factor.
 * - @c noise (@c gdouble, 0.0..30.0, default: 8.0): Sensor grain noise amplitude.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvNight. */
#define GST_TYPE_CV_NIGHT (gst_cv_night_get_type())
G_DECLARE_FINAL_TYPE(GstCvNight, gst_cv_night, GST, CV_NIGHT, GstVideoFilter)

/**
 * @brief Night-vision phosphor color tints for @c cvnight.
 */
typedef enum {
    GST_CV_NIGHT_GREEN = 0, ///< Classic P43 green night-vision phosphor.
    GST_CV_NIGHT_AMBER,     ///< Warm amber phosphor.
    GST_CV_NIGHT_WHITE,     ///< Modern P45 white phosphor.
} GstCvNightPhosphor;

/** @brief GType macro for @ref GstCvNightPhosphor. */
#define GST_TYPE_CV_NIGHT_PHOSPHOR (gst_cv_night_phosphor_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvNightPhosphor.
 * @return Enum @c GType.
 */
GType gst_cv_night_phosphor_get_type(void);

G_END_DECLS

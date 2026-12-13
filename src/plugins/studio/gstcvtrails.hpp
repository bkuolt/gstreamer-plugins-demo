/**
 * @file gstcvtrails.hpp
 * @brief GStreamer element @c cvtrails — temporal motion echo, light-paint trails, and strobe hold.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c mode (@ref GstCvTrailsMode, default: @c echo): Temporal accumulation mode.
 * - @c decay (@c gdouble, 0.1..0.97, default: 0.82): Persistence decay factor.
 * - @c strobe-interval (@c gint, 2..30, default: 6): Frames between strobe captures.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvTrails. */
#define GST_TYPE_CV_TRAILS (gst_cv_trails_get_type())
G_DECLARE_FINAL_TYPE(GstCvTrails, gst_cv_trails, GST, CV_TRAILS, GstVideoFilter)

/**
 * @brief Temporal persistence modes for @c cvtrails.
 */
typedef enum {
    GST_CV_TRAILS_ECHO = 0,    ///< Exponentially decaying motion echo.
    GST_CV_TRAILS_LIGHT_PAINT, ///< Peak-brightness light-painting trails.
    GST_CV_TRAILS_STROBE,      ///< Periodic frame strobe freeze.
} GstCvTrailsMode;

/** @brief GType macro for @ref GstCvTrailsMode. */
#define GST_TYPE_CV_TRAILS_MODE (gst_cv_trails_mode_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvTrailsMode.
 * @return Enum @c GType.
 */
GType gst_cv_trails_mode_get_type(void);

G_END_DECLS

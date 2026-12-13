/**
 * @file gstcvperspective.hpp
 * @brief GStreamer element @c cvperspective — 4-point homography rectification and warping.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c tl-x, @c tl-y, @c tr-x, @c tr-y, @c br-x, @c br-y, @c bl-x, @c bl-y (@c gdouble, 0.0..1.0):
 *   Normalized source quad corner coordinates.
 * - @c show-quad (@c gboolean, default: @c FALSE): Draw source quad outline instead of warping.
 * - @c interpolation (@ref GstCvPerspectiveInterp, default: @c linear): Resampling interpolation.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvPerspective. */
#define GST_TYPE_CV_PERSPECTIVE (gst_cv_perspective_get_type())
G_DECLARE_FINAL_TYPE(GstCvPerspective, gst_cv_perspective, GST, CV_PERSPECTIVE, GstVideoFilter)

/**
 * @brief Interpolation modes for @c cvperspective.
 */
typedef enum {
    GST_CV_PERSPECTIVE_NEAREST = 0, ///< Nearest-neighbor sampling.
    GST_CV_PERSPECTIVE_LINEAR,      ///< Bilinear interpolation.
    GST_CV_PERSPECTIVE_CUBIC,       ///< Bicubic interpolation.
} GstCvPerspectiveInterp;

/** @brief GType macro for @ref GstCvPerspectiveInterp. */
#define GST_TYPE_CV_PERSPECTIVE_INTERP (gst_cv_perspective_interp_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvPerspectiveInterp.
 * @return Enum @c GType.
 */
GType gst_cv_perspective_interp_get_type(void);

G_END_DECLS

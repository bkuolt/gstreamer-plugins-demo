/**
 * @file gstcvhalftone.hpp
 * @brief GStreamer element @c cvhalftone — pixelate, dot-matrix halftone, and retro block grid.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c style (@ref GstCvHalftoneStyle, default: @c pixelate): Retro rendering style.
 * - @c block-size (@c gint, 4..48, default: 12): Pixel or dot grid cell spacing.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvHalftone. */
#define GST_TYPE_CV_HALFTONE (gst_cv_halftone_get_type())
G_DECLARE_FINAL_TYPE(GstCvHalftone, gst_cv_halftone, GST, CV_HALFTONE, GstVideoFilter)

/**
 * @brief Rendering styles for @c cvhalftone.
 */
typedef enum {
    GST_CV_HALFTONE_PIXELATE = 0, ///< Nearest-neighbor mosaic pixelation.
    GST_CV_HALFTONE_DOTS,         ///< Luma-scaled dot-matrix circles.
    GST_CV_HALFTONE_BLOCKS,       ///< Pixel blocks separated by dark grid lines.
} GstCvHalftoneStyle;

/** @brief GType macro for @ref GstCvHalftoneStyle. */
#define GST_TYPE_CV_HALFTONE_STYLE (gst_cv_halftone_style_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvHalftoneStyle.
 * @return Enum @c GType.
 */
GType gst_cv_halftone_style_get_type(void);

G_END_DECLS

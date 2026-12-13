/**
 * @file gstcvpalette.hpp
 * @brief GStreamer element @c cvpalette — dominant color palette extraction via K-means.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c k (@c gint, 2..12, default: 5): Number of dominant color clusters.
 * - @c color-space (@ref GstCvPaletteColorSpace, default: @c lab): Clustering color space.
 * - @c quantize (@c gboolean, default: @c FALSE): Quantize image pixels to dominant palette.
 * - @c show-swatches (@c gboolean, default: @c TRUE): Draw palette swatch bar at bottom edge.
 * - @c analyze-interval (@c gint, 1..60, default: 5): Re-cluster every N frames.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvPalette. */
#define GST_TYPE_CV_PALETTE (gst_cv_palette_get_type())
G_DECLARE_FINAL_TYPE(GstCvPalette, gst_cv_palette, GST, CV_PALETTE, GstVideoFilter)

/**
 * @brief Color space used during K-means clustering in @c cvpalette.
 */
typedef enum {
    GST_CV_PALETTE_BGR = 0, ///< Cluster in BGR color space.
    GST_CV_PALETTE_LAB,     ///< Cluster in perceptual CIE Lab color space.
} GstCvPaletteColorSpace;

/** @brief GType macro for @ref GstCvPaletteColorSpace. */
#define GST_TYPE_CV_PALETTE_COLOR_SPACE (gst_cv_palette_color_space_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvPaletteColorSpace.
 * @return Enum @c GType.
 */
GType gst_cv_palette_color_space_get_type(void);

G_END_DECLS

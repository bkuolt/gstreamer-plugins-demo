/**
 * @file gstcvkaleido.hpp
 * @brief GStreamer element @c cvkaleido — mirror and radial sector kaleidoscope filter.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c mode (@ref GstCvKaleidoMode, default: @c kaleido-6): Symmetry mode.
 * - @c sectors (@c gint, 4..12, default: 6): Number of radial sectors in kaleidoscope mode.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvKaleido. */
#define GST_TYPE_CV_KALEIDO (gst_cv_kaleido_get_type())
G_DECLARE_FINAL_TYPE(GstCvKaleido, gst_cv_kaleido, GST, CV_KALEIDO, GstVideoFilter)

/**
 * @brief Mirror and radial symmetry modes for @c cvkaleido.
 */
typedef enum {
    GST_CV_KALEIDO_MIRROR_H = 0, ///< Left-to-right horizontal mirror.
    GST_CV_KALEIDO_MIRROR_V,     ///< Top-to-bottom vertical mirror.
    GST_CV_KALEIDO_QUAD,         ///< Four-way quadrant mirror.
    GST_CV_KALEIDO_SECTORS,      ///< Radial N-sector kaleidoscope remap.
} GstCvKaleidoMode;

/** @brief GType macro for @ref GstCvKaleidoMode. */
#define GST_TYPE_CV_KALEIDO_MODE (gst_cv_kaleido_mode_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvKaleidoMode.
 * @return Enum @c GType.
 */
GType gst_cv_kaleido_mode_get_type(void);

G_END_DECLS

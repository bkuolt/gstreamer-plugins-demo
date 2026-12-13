/**
 * @file gstcvpip.hpp
 * @brief GStreamer element @c cvpip — dual-stream PiP, wipe, checkerboard, and diff compositor.
 * @ingroup gstcv_plugins_lab
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA on request sink pads (@c sink_%u) and src pad.
 *
 * @par GObject Properties
 * - @c mode (@ref GstCvPipMode, default: @c pip): Compositing mode.
 * - @c wipe-pos (@c gdouble, 0.0..1.0, default: 0.5): Split position for @c wipe mode.
 * - @c pip-scale (@c gdouble, 0.1..0.8, default: 0.3): Relative inset size for @c pip mode.
 * - @c pip-corner (@ref GstCvPipCorner, default: @c br): Corner placement for @c pip mode.
 * - @c pip-alpha (@c gdouble, 0.0..1.0, default: 1.0): Overlay blend alpha for @c pip mode.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideoaggregator.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvPip. */
#define GST_TYPE_CV_PIP (gst_cv_pip_get_type())
G_DECLARE_FINAL_TYPE(GstCvPip, gst_cv_pip, GST, CV_PIP, GstVideoAggregator)

/**
 * @brief Compositing modes for @c cvpip.
 */
typedef enum {
    GST_CV_PIP_MODE_PIP = 0,      ///< Picture-in-picture inset of sink_1 over sink_0.
    GST_CV_PIP_MODE_WIPE,         ///< Horizontal split-screen wipe between sink_0 and sink_1.
    GST_CV_PIP_MODE_CHECKERBOARD, ///< Alternating checkerboard tiles of sink_0 and sink_1.
    GST_CV_PIP_MODE_ABSDIFF,      ///< Absolute difference heatmap between sink_0 and sink_1.
} GstCvPipMode;

/** @brief GType macro for @ref GstCvPipMode. */
#define GST_TYPE_CV_PIP_MODE (gst_cv_pip_mode_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvPipMode.
 * @return Enum @c GType.
 */
GType gst_cv_pip_mode_get_type(void);

/**
 * @brief Corner placements for @c cvpip in PiP mode.
 */
typedef enum {
    GST_CV_PIP_CORNER_TL = 0, ///< Top-left corner.
    GST_CV_PIP_CORNER_TR,     ///< Top-right corner.
    GST_CV_PIP_CORNER_BL,     ///< Bottom-left corner.
    GST_CV_PIP_CORNER_BR,     ///< Bottom-right corner.
} GstCvPipCorner;

/** @brief GType macro for @ref GstCvPipCorner. */
#define GST_TYPE_CV_PIP_CORNER (gst_cv_pip_corner_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvPipCorner.
 * @return Enum @c GType.
 */
GType gst_cv_pip_corner_get_type(void);

G_END_DECLS

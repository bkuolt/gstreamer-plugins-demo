/**
 * @file gstcvflow.hpp
 * @brief GStreamer element @c cvflow — structure-tensor Lucas-Kanade optical flow visualizer.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c vis-mode (@ref GstCvFlowVisMode, default: @c arrows): Flow vector arrows or dense HSV.
 * - @c grid-step (@c gint, 8..64, default: 20): Pixel grid step for arrow visualization.
 * - @c window-size (@c gint, 5..31, default: 15): Structure-tensor box integration window.
 * - @c scale (@c gdouble, 0.5..10.0, default: 2.5): Arrow length / HSV magnitude scale factor.
 * - @c min-eig (@c gdouble, 1e-5..1e-1, default: 1e-3): Minimum eigenvalue threshold.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvFlow. */
#define GST_TYPE_CV_FLOW (gst_cv_flow_get_type())
G_DECLARE_FINAL_TYPE(GstCvFlow, gst_cv_flow, GST, CV_FLOW, GstVideoFilter)

/**
 * @brief Visualization modes for @c cvflow.
 */
typedef enum {
    GST_CV_FLOW_ARROWS = 0, ///< Overlay motion vector arrows on a grid.
    GST_CV_FLOW_HSV_DENSE,  ///< Dense HSV angle/magnitude flow visualization.
} GstCvFlowVisMode;

/** @brief GType macro for @ref GstCvFlowVisMode. */
#define GST_TYPE_CV_FLOW_VIS_MODE (gst_cv_flow_vis_mode_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvFlowVisMode.
 * @return Enum @c GType.
 */
GType gst_cv_flow_vis_mode_get_type(void);

G_END_DECLS

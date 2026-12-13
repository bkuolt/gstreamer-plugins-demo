/**
 * @file gstcvyuvluma.hpp
 * @brief GStreamer element @c cvyuvluma — native planar NV12/I420 luma CLAHE and chroma control.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * @c NV12, @c I420.
 *
 * @par GObject Properties
 * - @c view (@ref GstCvYuvLumaView, default: @c clahe-luma): Plane processing / inspection mode.
 * - @c clip-limit (@c gdouble, 1.0..10.0, default: 2.5): CLAHE contrast clip limit on Y plane.
 * - @c chroma-gain (@c gdouble, 0.0..2.0, default: 1.0): Chroma gain around neutral 128.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvYuvLuma. */
#define GST_TYPE_CV_YUV_LUMA (gst_cv_yuv_luma_get_type())
G_DECLARE_FINAL_TYPE(GstCvYuvLuma, gst_cv_yuv_luma, GST, CV_YUV_LUMA, GstVideoFilter)

/**
 * @brief Plane inspection and processing modes for @c cvyuvluma.
 */
typedef enum {
    GST_CV_YUV_LUMA_NORMAL = 0,  ///< Pass luma untouched; apply chroma-gain only.
    GST_CV_YUV_LUMA_ONLY,        ///< Neutralize chroma planes (U=V=128) to show luma only.
    GST_CV_YUV_LUMA_CHROMA_ONLY, ///< Neutralize luma plane (Y=128) to inspect chroma only.
    GST_CV_YUV_LUMA_CLAHE,       ///< Apply CLAHE directly on the native Y plane.
} GstCvYuvLumaView;

/** @brief GType macro for @ref GstCvYuvLumaView. */
#define GST_TYPE_CV_YUV_LUMA_VIEW (gst_cv_yuv_luma_view_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvYuvLumaView.
 * @return Enum @c GType.
 */
GType gst_cv_yuv_luma_view_get_type(void);

G_END_DECLS

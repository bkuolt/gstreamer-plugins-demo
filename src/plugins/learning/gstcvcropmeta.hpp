/**
 * @file gstcvcropmeta.hpp
 * @brief GStreamer element @c cvcropmeta — zero-copy ROI tagging via @c GstVideoCropMeta.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA, @c I420, @c NV12.
 *
 * @par GObject Properties
 * - @c left, @c top, @c right, @c bottom (@c guint, 0..2000, default: 0): Crop margins in pixels.
 * - @c auto-motion-roi (@c gboolean, default: @c FALSE): Derive crop rect from
 *   @ref GstCvAnalysisMeta boxes when present.
 * - @c downstream-supported (@c gboolean, read-only): Whether downstream allocation accepted
 *   @c GstVideoCropMeta.
 */

#pragma once

#include <gst/base/gstbasetransform.h>
#include <gst/gst.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvCropMeta. */
#define GST_TYPE_CV_CROP_META (gst_cv_crop_meta_get_type())
G_DECLARE_FINAL_TYPE(GstCvCropMeta, gst_cv_crop_meta, GST, CV_CROP_META, GstBaseTransform)

G_END_DECLS

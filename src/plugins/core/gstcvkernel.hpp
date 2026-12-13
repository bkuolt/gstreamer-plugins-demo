/**
 * @file gstcvkernel.hpp
 * @brief GStreamer element @c cvkernel — OpenCV preset/custom 3x3 and 5x5 convolution filter.
 * @ingroup gstcv_plugins_core
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA, @c GRAY8, @c NV12, @c I420.
 *
 * @par GObject Properties
 * - @c kernel (@ref GstCvKernelMode, default: @c sharpen): Built-in 3x3 kernel preset.
 * - @c matrix (@c gchar*, default: @c ""): Custom 3x3 (9 floats) or 5x5 (25 floats) matrix.
 * - @c strength (@c gdouble, 0.0..1.0, default: 1.0): Blend factor with original frame.
 * - @c split (@c gdouble, 0.0..1.0, default: 0.0): Horizontal before/after split line position.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvKernel. */
#define GST_TYPE_CV_KERNEL (gst_cv_kernel_get_type())
G_DECLARE_FINAL_TYPE(GstCvKernel, gst_cv_kernel, GST, CV_KERNEL, GstVideoFilter)

/**
 * @brief Built-in 3x3 convolution kernel presets for @c cvkernel.
 */
typedef enum {
    GST_CV_KERNEL_SHARPEN = 0, ///< 3x3 unsharp/sharpen filter.
    GST_CV_KERNEL_EDGE,        ///< 3x3 Laplacian edge detector.
    GST_CV_KERNEL_EMBOSS,      ///< 3x3 directional emboss filter.
    GST_CV_KERNEL_BLUR,        ///< 3x3 normalized box blur.
    GST_CV_KERNEL_IDENTITY,    ///< 3x3 identity pass-through kernel.
} GstCvKernelMode;

/** @brief GType macro for @ref GstCvKernelMode. */
#define GST_TYPE_CV_KERNEL_MODE (gst_cv_kernel_mode_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvKernelMode.
 * @return Enum @c GType.
 */
GType gst_cv_kernel_mode_get_type(void);

G_END_DECLS

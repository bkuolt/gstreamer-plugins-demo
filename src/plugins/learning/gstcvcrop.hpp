/**
 * @file gstcvcrop.hpp
 * @brief GStreamer element @c cvcrop — aspect-ratio cropping and letterboxing with caps transform.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c mode (@ref GstCvCropMode, default: @c center-crop): Center crop or black-bar letterbox.
 * - @c target-aspect (@ref GstCvCropAspect, default: @c 1:1): Desired output aspect ratio.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvCrop. */
#define GST_TYPE_CV_CROP (gst_cv_crop_get_type())
G_DECLARE_FINAL_TYPE(GstCvCrop, gst_cv_crop, GST, CV_CROP, GstVideoFilter)

/**
 * @brief Fit modes for @c cvcrop.
 */
typedef enum {
    GST_CV_CROP_CENTER = 0, ///< Scale and center-crop source to fill target aspect.
    GST_CV_CROP_LETTERBOX,  ///< Fit source inside target aspect with black bars.
} GstCvCropMode;

/** @brief GType macro for @ref GstCvCropMode. */
#define GST_TYPE_CV_CROP_MODE (gst_cv_crop_mode_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvCropMode.
 * @return Enum @c GType.
 */
GType gst_cv_crop_mode_get_type(void);

/**
 * @brief Target output aspect ratio presets for @c cvcrop.
 */
typedef enum {
    GST_CV_CROP_ASPECT_SOURCE = 0, ///< Keep source dimensions unchanged.
    GST_CV_CROP_ASPECT_1_1,        ///< Square 1:1 aspect ratio.
    GST_CV_CROP_ASPECT_4_3,        ///< Classic 4:3 aspect ratio.
    GST_CV_CROP_ASPECT_16_9,       ///< Widescreen 16:9 aspect ratio.
    GST_CV_CROP_ASPECT_9_16,       ///< Vertical 9:16 aspect ratio.
} GstCvCropAspect;

/** @brief GType macro for @ref GstCvCropAspect. */
#define GST_TYPE_CV_CROP_ASPECT (gst_cv_crop_aspect_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvCropAspect.
 * @return Enum @c GType.
 */
GType gst_cv_crop_aspect_get_type(void);

G_END_DECLS

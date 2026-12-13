/**
 * @file gstcvchroma.hpp
 * @brief GStreamer element @c cvchroma — HSV chroma key and virtual background replacement.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c bg-mode (@ref GstCvChromaBgMode, default: @c blur): Replacement background mode.
 * - @c hue (@c gint, 0..179, default: 60): Target HSV key hue (green ~60).
 * - @c hue-tol (@c gint, 5..60, default: 18): HSV hue half-width tolerance.
 * - @c sat-min (@c gint, 0..255, default: 50): Minimum HSV saturation for keying.
 * - @c val-min (@c gint, 0..255, default: 40): Minimum HSV brightness value for keying.
 * - @c feather (@c gint, 1..21, default: 5): Gaussian matte edge feather size.
 * - @c bg-r, @c bg-g, @c bg-b (@c gint, 0..255): Solid replacement color components.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvChroma. */
#define GST_TYPE_CV_CHROMA (gst_cv_chroma_get_type())
G_DECLARE_FINAL_TYPE(GstCvChroma, gst_cv_chroma, GST, CV_CHROMA, GstVideoFilter)

/**
 * @brief Virtual background modes for @c cvchroma.
 */
typedef enum {
    GST_CV_CHROMA_BG_BLUR = 0, ///< Replace keyed pixels with a blurred copy of the frame.
    GST_CV_CHROMA_BG_SOLID,    ///< Replace keyed pixels with a solid RGB color.
} GstCvChromaBgMode;

/** @brief GType macro for @ref GstCvChromaBgMode. */
#define GST_TYPE_CV_CHROMA_BG_MODE (gst_cv_chroma_bg_mode_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvChromaBgMode.
 * @return Enum @c GType.
 */
GType gst_cv_chroma_bg_mode_get_type(void);

G_END_DECLS

/**
 * @file gstcvlut.hpp
 * @brief GStreamer element @c cvlut — cached 256-entry 1D RGB LUT cinema color grading.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c preset (@ref GstCvLutPreset, default: @c teal-orange): Cinema color grade preset.
 * - @c strength (@c gdouble, 0.0..1.0, default: 0.85): LUT blend strength.
 * - @c contrast (@c gdouble, 0.5..2.0, default: 1.0): Contrast multiplier.
 * - @c gamma (@c gdouble, 0.4..2.2, default: 1.0): Gamma curve exponent.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvLut. */
#define GST_TYPE_CV_LUT (gst_cv_lut_get_type())
G_DECLARE_FINAL_TYPE(GstCvLut, gst_cv_lut, GST, CV_LUT, GstVideoFilter)

/**
 * @brief Built-in cinema color grading presets for @c cvlut.
 */
typedef enum {
    GST_CV_LUT_TEAL_ORANGE = 0, ///< Hollywood Teal & Orange grade.
    GST_CV_LUT_NOIR,            ///< High-contrast monochrome film noir.
    GST_CV_LUT_MATRIX,          ///< Green Matrix sci-fi tint.
    GST_CV_LUT_SUNSET,          ///< Warm golden sunset grade.
    GST_CV_LUT_CYBER,           ///< Cyberpunk violet-cyan grade.
    GST_CV_LUT_KODAK,           ///< Classic warm Kodak film stock.
} GstCvLutPreset;

/** @brief GType macro for @ref GstCvLutPreset. */
#define GST_TYPE_CV_LUT_PRESET (gst_cv_lut_preset_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvLutPreset.
 * @return Enum @c GType.
 */
GType gst_cv_lut_preset_get_type(void);

G_END_DECLS

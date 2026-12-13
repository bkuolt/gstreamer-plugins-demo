/**
 * @file gstcvthermal.hpp
 * @brief GStreamer element @c cvthermal — FLIR-style false-color thermal colormap filter.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c palette (@ref GstCvThermalPalette, default: @c turbo): False-color colormap palette.
 * - @c auto-range (@c gboolean, default: @c TRUE): Normalize luma range per frame.
 * - @c show-scale (@c gboolean, default: @c TRUE): Draw gradient legend bar.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvThermal. */
#define GST_TYPE_CV_THERMAL (gst_cv_thermal_get_type())
G_DECLARE_FINAL_TYPE(GstCvThermal, gst_cv_thermal, GST, CV_THERMAL, GstVideoFilter)

/**
 * @brief False-color thermal palettes supported by @c cvthermal.
 */
typedef enum {
    GST_CV_THERMAL_TURBO = 0, ///< Perceptually uniform Turbo colormap.
    GST_CV_THERMAL_INFERNO,   ///< Inferno dark-to-bright colormap.
    GST_CV_THERMAL_JET,       ///< Classic rainbow Jet colormap.
    GST_CV_THERMAL_HOT,       ///< Black-red-yellow-white Hot colormap.
    GST_CV_THERMAL_MAGMA,     ///< Magma colormap.
    GST_CV_THERMAL_VIRIDIS,   ///< Viridis scientific colormap.
    GST_CV_THERMAL_OCEAN,     ///< Cool Ocean colormap.
} GstCvThermalPalette;

/** @brief GType macro for @ref GstCvThermalPalette. */
#define GST_TYPE_CV_THERMAL_PALETTE (gst_cv_thermal_palette_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvThermalPalette.
 * @return Enum @c GType.
 */
GType gst_cv_thermal_palette_get_type(void);

G_END_DECLS

/**
 * @file gstcvautostudio.hpp
 * @brief GStreamer element @c cvautostudio — composite @c GstBin with @c GstChildProxy and
 * controllable properties.
 * @ingroup gstcv_plugins_lab
 *
 * @par Supported Formats
 * Inherited via ghost pads from internal @c cvfocus, @c cvmotion, @c cvrelight, and @c cvoverlay.
 *
 * @par GObject Properties
 * - @c preset (@ref GstCvAutoStudioPreset, default: @c meeting): Studio preset bundle.
 * - @c intensity (@c gdouble, 0.0..1.0, default: 0.7, controllable): Controls relight vignette and
 *   HUD opacity via @c GstControlBinding.
 */

#pragma once

#include <gst/gst.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvAutoStudio. */
#define GST_TYPE_CV_AUTO_STUDIO (gst_cv_auto_studio_get_type())
G_DECLARE_FINAL_TYPE(GstCvAutoStudio, gst_cv_auto_studio, GST, CV_AUTO_STUDIO, GstBin)

/**
 * @brief High-level studio presets for @c cvautostudio.
 */
typedef enum {
    GST_CV_AUTO_STUDIO_MEETING = 0,     ///< Balanced meeting lighting without debug HUD.
    GST_CV_AUTO_STUDIO_CINEMA,          ///< Warm cinema relight with vignette.
    GST_CV_AUTO_STUDIO_DEBUG_TELEMETRY, ///< Enables focus peaking, motion boxes, and full HUD.
} GstCvAutoStudioPreset;

/** @brief GType macro for @ref GstCvAutoStudioPreset. */
#define GST_TYPE_CV_AUTO_STUDIO_PRESET (gst_cv_auto_studio_preset_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvAutoStudioPreset.
 * @return Enum @c GType.
 */
GType gst_cv_auto_studio_preset_get_type(void);

G_END_DECLS

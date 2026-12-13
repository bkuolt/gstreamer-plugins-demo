/**
 * @file gstcvscope.hpp
 * @brief GStreamer element @c cvscope — live broadcast luminance waveform and RGB parade scopes.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c mode (@ref GstCvScopeMode, default: @c both): Waveform, RGB parade, or side-by-side.
 * - @c opacity (@c gdouble, 0.2..1.0, default: 0.75): Overlay blend opacity.
 * - @c full-screen (@c gboolean, default: @c FALSE): Render scope over the entire frame.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvScope. */
#define GST_TYPE_CV_SCOPE (gst_cv_scope_get_type())
G_DECLARE_FINAL_TYPE(GstCvScope, gst_cv_scope, GST, CV_SCOPE, GstVideoFilter)

/**
 * @brief Broadcast video scope display modes for @c cvscope.
 */
typedef enum {
    GST_CV_SCOPE_WAVEFORM = 0, ///< Luminance waveform monitor.
    GST_CV_SCOPE_PARADE,       ///< Separated R, G, B channel parade.
    GST_CV_SCOPE_BOTH,         ///< Side-by-side waveform and RGB parade.
} GstCvScopeMode;

/** @brief GType macro for @ref GstCvScopeMode. */
#define GST_TYPE_CV_SCOPE_MODE (gst_cv_scope_mode_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvScopeMode.
 * @return Enum @c GType.
 */
GType gst_cv_scope_mode_get_type(void);

G_END_DECLS

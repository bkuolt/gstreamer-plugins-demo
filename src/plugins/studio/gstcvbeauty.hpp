/**
 * @file gstcvbeauty.hpp
 * @brief GStreamer element @c cvbeauty — bilateral skin smoothing, detail pop, and HSV saturation.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c smooth (@c gdouble, 0.0..1.0, default: 0.55): Bilateral smoothing blend factor.
 * - @c detail (@c gdouble, 0.0..1.0, default: 0.35): High-pass micro-contrast boost.
 * - @c saturation (@c gdouble, 0.5..1.8, default: 1.1): HSV saturation multiplier.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvBeauty. */
#define GST_TYPE_CV_BEAUTY (gst_cv_beauty_get_type())
G_DECLARE_FINAL_TYPE(GstCvBeauty, gst_cv_beauty, GST, CV_BEAUTY, GstVideoFilter)

G_END_DECLS

/**
 * @file gstcvsynthsrc.hpp
 * @brief GStreamer element @c cvsynthsrc — procedural OpenCV video test source (@c GstPushSrc).
 * @ingroup gstcv_plugins_lab
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c pattern (@ref GstCvSynthPattern, default: @c siemens-star): Synthetic pattern type.
 * - @c is-live (@c gboolean, default: @c FALSE): Operate as a live clock-paced source.
 * - @c speed (@c gdouble, 0.0..5.0, default: 1.0): Animation speed multiplier.
 */

#pragma once

#include <gst/base/gstpushsrc.h>
#include <gst/gst.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvSynthSrc. */
#define GST_TYPE_CV_SYNTH_SRC (gst_cv_synth_src_get_type())
G_DECLARE_FINAL_TYPE(GstCvSynthSrc, gst_cv_synth_src, GST, CV_SYNTH_SRC, GstPushSrc)

/**
 * @brief Procedural test patterns for @c cvsynthsrc.
 */
typedef enum {
    GST_CV_SYNTH_SIEMENS_STAR = 0, ///< Rotating Siemens star for sharpness benchmarks.
    GST_CV_SYNTH_MOTION_TARGET,    ///< Bouncing motion target ball on dark background.
    GST_CV_SYNTH_COLOR_BARS,       ///< Animated horizontal color bars and luminance ramp.
} GstCvSynthPattern;

/** @brief GType macro for @ref GstCvSynthPattern. */
#define GST_TYPE_CV_SYNTH_PATTERN (gst_cv_synth_pattern_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvSynthPattern.
 * @return Enum @c GType.
 */
GType gst_cv_synth_pattern_get_type(void);

G_END_DECLS

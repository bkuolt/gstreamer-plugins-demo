/**
 * @file gstcvsplit.hpp
 * @brief GStreamer element @c cvsplit — raw @c GstElement 1-to-3 demuxer (full, mask, roi).
 * @ingroup gstcv_plugins_lab
 *
 * @par Supported Formats
 * Sink and @c full / @c roi request src pads: @c BGR, @c RGB, @c BGRA, @c RGBA.
 * @c mask request src pad: @c GRAY8.
 *
 * @par GObject Properties
 * - @c motion-thresh (@c gint, 5..100, default: 25): Frame-difference binary threshold.
 * - @c roi-size (@c gint, 64..512, default: 256): Square output dimension of the @c roi pad.
 */

#pragma once

#include <gst/gst.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvSplit. */
#define GST_TYPE_CV_SPLIT (gst_cv_split_get_type())
G_DECLARE_FINAL_TYPE(GstCvSplit, gst_cv_split, GST, CV_SPLIT, GstElement)

G_END_DECLS

/**
 * @file gstcvstatsink.hpp
 * @brief GStreamer element @c cvstatsink — telemetry, frame-hash, and ANSI terminal video sink.
 * @ingroup gstcv_plugins_lab
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c mode (@ref GstCvStatSinkMode, default: @c telemetry-only): Output diagnostic mode.
 * - @c cols (@c gint, 20..160, default: 80): Terminal width in columns for @c ascii-ansi mode.
 * - @c print-interval (@c gint, 1..120, default: 30): Log telemetry every N frames.
 * - @c frames-rendered (@c guint64, read-only): Total frames rendered since start.
 * - @c last-hash (@c guint64, read-only): Stride-independent FNV-1a 64-bit hash of last frame.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideosink.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvStatSink. */
#define GST_TYPE_CV_STAT_SINK (gst_cv_stat_sink_get_type())
G_DECLARE_FINAL_TYPE(GstCvStatSink, gst_cv_stat_sink, GST, CV_STAT_SINK, GstVideoSink)

/**
 * @brief Output modes for @c cvstatsink.
 */
typedef enum {
    GST_CV_STAT_SINK_TELEMETRY = 0, ///< Compute frame statistics and log periodically.
    GST_CV_STAT_SINK_ASCII_ANSI,    ///< Render 24-bit ANSI half-block video to stdout.
    GST_CV_STAT_SINK_FRAME_HASH,    ///< Compute deterministic stride-free FNV-1a frame hashes.
} GstCvStatSinkMode;

/** @brief GType macro for @ref GstCvStatSinkMode. */
#define GST_TYPE_CV_STAT_SINK_MODE (gst_cv_stat_sink_mode_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvStatSinkMode.
 * @return Enum @c GType.
 */
GType gst_cv_stat_sink_mode_get_type(void);

G_END_DECLS

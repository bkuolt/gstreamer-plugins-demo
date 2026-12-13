/**
 * @file gstcvreplay.hpp
 * @brief GStreamer element @c cvreplay — format-agnostic temporal ring buffer for freeze and loop.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * Any @c video/x-raw format.
 *
 * @par GObject Properties
 * - @c mode (@ref GstCvReplayMode, default: @c live): Live recording, freeze, or loop replay.
 * - @c buffer-frames (@c gint, 5..120, default: 45): Maximum deep-copied frames kept in ring.
 */

#pragma once

#include <gst/base/gstbasetransform.h>
#include <gst/gst.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvReplay. */
#define GST_TYPE_CV_REPLAY (gst_cv_replay_get_type())
G_DECLARE_FINAL_TYPE(GstCvReplay, gst_cv_replay, GST, CV_REPLAY, GstBaseTransform)

/**
 * @brief Operating modes for @c cvreplay.
 */
typedef enum {
    GST_CV_REPLAY_LIVE = 0, ///< Pass live video while recording into ring buffer.
    GST_CV_REPLAY_FREEZE,   ///< Hold the most recently recorded frame.
    GST_CV_REPLAY_LOOP,     ///< Continuously loop over recorded ring buffer frames.
} GstCvReplayMode;

/** @brief GType macro for @ref GstCvReplayMode. */
#define GST_TYPE_CV_REPLAY_MODE (gst_cv_replay_mode_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvReplayMode.
 * @return Enum @c GType.
 */
GType gst_cv_replay_mode_get_type(void);

G_END_DECLS

/**
 * @file gstcvscenecut.hpp
 * @brief GStreamer element @c cvscenecut — HSV histogram shot-boundary detector with bus messages.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c threshold (@c gdouble, 0.05..1.0, default: 0.35): Bhattacharyya histogram distance
 *   threshold.
 * - @c cooldown-frames (@c gint, 1..120, default: 15): Minimum frames between consecutive cuts.
 * - @c emit-bus-msg (@c gboolean, default: @c TRUE): Post @c cv-scene-cut element message on bus.
 * - @c force-keyframe (@c gboolean, default: @c TRUE): Push downstream force-key-unit event.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvSceneCut. */
#define GST_TYPE_CV_SCENE_CUT (gst_cv_scene_cut_get_type())
G_DECLARE_FINAL_TYPE(GstCvSceneCut, gst_cv_scene_cut, GST, CV_SCENE_CUT, GstVideoFilter)

G_END_DECLS

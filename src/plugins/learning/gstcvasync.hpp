/**
 * @file gstcvasync.hpp
 * @brief GStreamer element @c cvasync — background worker thread with @c GST_QUERY_LATENCY.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c simulated-work-ms (@c gint, 0..200, default: 10): Artificial worker compute time in ms.
 * - @c drop-when-busy (@c gboolean, default: @c TRUE): Non-blocking drop when worker is busy.
 * - @c reported-latency-ms (@c guint64, read-only): Last measured worker execution time in ms.
 */

#pragma once

#include <gst/base/gstbasetransform.h>
#include <gst/gst.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvAsync. */
#define GST_TYPE_CV_ASYNC (gst_cv_async_get_type())
G_DECLARE_FINAL_TYPE(GstCvAsync, gst_cv_async, GST, CV_ASYNC, GstBaseTransform)

G_END_DECLS

/**
 * @file gstcvpool.hpp
 * @brief GStreamer element @c cvpool — custom aligned @c GstBufferPool and allocation inspector.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA, @c I420, @c NV12.
 *
 * @par GObject Properties
 * - @c alignment (@ref GstCvPoolAlignment, default: @c 64): Power-of-two byte alignment.
 * - @c min-buffers (@c guint, 1..16, default: 4): Minimum buffers preallocated in pool.
 * - @c max-buffers (@c guint, 0..32, default: 8): Maximum pool buffers (0 = unlimited).
 * - @c alloc-count (@c guint64, read-only): Number of buffers allocated by the custom pool.
 * - @c acquire-count (@c guint64, read-only): Number of buffer acquisitions from the custom pool.
 */

#pragma once

#include <gst/base/gstbasetransform.h>
#include <gst/gst.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvPool. */
#define GST_TYPE_CV_POOL (gst_cv_pool_get_type())
G_DECLARE_FINAL_TYPE(GstCvPool, gst_cv_pool, GST, CV_POOL, GstBaseTransform)

/**
 * @brief Power-of-two byte alignment choices for @c cvpool.
 */
typedef enum {
    GST_CV_POOL_ALIGN_16 = 16,   ///< 16-byte SSE alignment.
    GST_CV_POOL_ALIGN_32 = 32,   ///< 32-byte AVX alignment.
    GST_CV_POOL_ALIGN_64 = 64,   ///< 64-byte cacheline / AVX-512 alignment.
    GST_CV_POOL_ALIGN_128 = 128, ///< 128-byte alignment.
    GST_CV_POOL_ALIGN_256 = 256, ///< 256-byte alignment.
} GstCvPoolAlignment;

/** @brief GType macro for @ref GstCvPoolAlignment. */
#define GST_TYPE_CV_POOL_ALIGNMENT (gst_cv_pool_alignment_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvPoolAlignment.
 * @return Enum @c GType.
 */
GType gst_cv_pool_alignment_get_type(void);

G_END_DECLS

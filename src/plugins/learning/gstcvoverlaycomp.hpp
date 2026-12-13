/**
 * @file gstcvoverlaycomp.hpp
 * @brief GStreamer element @c cvoverlaycomp — non-destructive OSD via
 * @c GstVideoOverlayCompositionMeta.
 * @ingroup gstcv_plugins_learning
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA, @c I420, @c NV12.
 *
 * @par GObject Properties
 * - @c text (@c gchararray, default: @c "GST-CV OSD"): Overlay text banner.
 * - @c force-blend (@c gboolean, default: @c FALSE): Force software blending even if downstream
 *   advertises overlay composition metadata.
 * - @c opacity (@c gdouble, 0.0..1.0, default: 0.85): Overlay alpha opacity.
 */

#pragma once

#include <gst/base/gstbasetransform.h>
#include <gst/gst.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvOverlayComp. */
#define GST_TYPE_CV_OVERLAY_COMP (gst_cv_overlay_comp_get_type())
G_DECLARE_FINAL_TYPE(GstCvOverlayComp, gst_cv_overlay_comp, GST, CV_OVERLAY_COMP, GstBaseTransform)

G_END_DECLS

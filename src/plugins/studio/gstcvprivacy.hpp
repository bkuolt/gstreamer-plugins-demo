/**
 * @file gstcvprivacy.hpp
 * @brief GStreamer element @c cvprivacy — privacy blur shield for motion ROIs, borders, or full
 * frame.
 * @ingroup gstcv_plugins_studio
 *
 * @par Supported Formats
 * @c BGR, @c RGB, @c BGRA, @c RGBA.
 *
 * @par GObject Properties
 * - @c mode (@ref GstCvPrivacyMode, default: @c motion): Region selection mode.
 * - @c blur-strength (@c gint, 3..99, default: 35): Gaussian blur kernel size.
 * - @c padding (@c gint, 0..60, default: 16): Extra pixel padding around motion boxes.
 * - @c fallback-full (@c gboolean, default: @c FALSE): Blur entire frame when no boxes exist.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/gstvideofilter.h>

G_BEGIN_DECLS

/** @brief GType macro for @c GstCvPrivacy. */
#define GST_TYPE_CV_PRIVACY (gst_cv_privacy_get_type())
G_DECLARE_FINAL_TYPE(GstCvPrivacy, gst_cv_privacy, GST, CV_PRIVACY, GstVideoFilter)

/**
 * @brief Privacy region blur modes for @c cvprivacy.
 */
typedef enum {
    GST_CV_PRIVACY_MOTION = 0, ///< Blur bounding boxes from @ref GstCvAnalysisMeta.
    GST_CV_PRIVACY_FULL,       ///< Blur the full video frame.
    GST_CV_PRIVACY_BORDER,     ///< Blur the outer 15% border ring around the frame.
} GstCvPrivacyMode;

/** @brief GType macro for @ref GstCvPrivacyMode. */
#define GST_TYPE_CV_PRIVACY_MODE (gst_cv_privacy_mode_get_type())

/**
 * @brief Returns the registered GLib enum @c GType for @ref GstCvPrivacyMode.
 * @return Enum @c GType.
 */
GType gst_cv_privacy_mode_get_type(void);

G_END_DECLS

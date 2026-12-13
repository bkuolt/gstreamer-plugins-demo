/**
 * @file cv_meta.hpp
 * @brief POD GstMeta definition for passing focus and motion analysis results downstream.
 * @ingroup gstcv_common
 */

#pragma once

#include <gst/gst.h>

G_BEGIN_DECLS

/** @brief Maximum number of bounding boxes stored in a single @ref GstCvAnalysisMeta. */
#define GST_CV_MAX_BOXES 32

/** @brief Maximum byte length (including NUL terminator) of a box label string. */
#define GST_CV_BOX_LABEL_LEN 32

/**
 * @brief Axis-aligned detected region bounding box attached to @ref GstCvAnalysisMeta.
 */
typedef struct {
    gint x;                            ///< Left coordinate in pixels.
    gint y;                            ///< Top coordinate in pixels.
    gint width;                        ///< Box width in pixels.
    gint height;                       ///< Box height in pixels.
    guint32 area;                      ///< Contour area in square pixels.
    gfloat score;                      ///< Normalized confidence or frame-area ratio.
    gchar label[GST_CV_BOX_LABEL_LEN]; ///< NUL-terminated ASCII label (e.g. @c "motion#1").
} GstCvBox;

/**
 * @brief Per-buffer GStreamer metadata carrying focus sharpness metrics and motion boxes.
 *
 * Registered without tags so @c GstBaseTransform propagates it automatically across
 * pass-through and copy transforms.
 */
typedef struct {
    GstMeta meta; ///< Base GStreamer metadata header.

    gboolean has_focus_metrics; ///< @c TRUE when @ref sharpness_score and @ref mean_luma are valid.
    gdouble sharpness_score;    ///< Variance of Laplacian sharpness metric.
    gdouble mean_luma;          ///< Mean grayscale luminance (0..255).

    gboolean has_motion_boxes;        ///< @c TRUE when @ref boxes contains valid motion detections.
    guint num_boxes;                  ///< Number of populated entries in @ref boxes.
    GstCvBox boxes[GST_CV_MAX_BOXES]; ///< Fixed-capacity array of detected bounding boxes.
} GstCvAnalysisMeta;

/**
 * @brief Returns the registered GLib @c GType for the @ref GstCvAnalysisMeta API.
 * @return Registered @c GType identifier.
 */
GType gst_cv_analysis_meta_api_get_type(void);

/** @brief Convenience macro expanding to the @ref GstCvAnalysisMeta API @c GType. */
#define GST_CV_ANALYSIS_META_API_TYPE (gst_cv_analysis_meta_api_get_type())

/**
 * @brief Returns the singleton @c GstMetaInfo descriptor for @ref GstCvAnalysisMeta.
 * @return Pointer to the registered @c GstMetaInfo.
 */
const GstMetaInfo* gst_cv_analysis_meta_get_info(void);

/** @brief Convenience macro expanding to the @ref GstCvAnalysisMeta @c GstMetaInfo pointer. */
#define GST_CV_ANALYSIS_META_INFO (gst_cv_analysis_meta_get_info())

/**
 * @brief Retrieves an existing @ref GstCvAnalysisMeta from @p buffer, if present.
 * @param buffer GStreamer buffer to inspect.
 * @return Pointer to the metadata, or @c nullptr if absent.
 */
GstCvAnalysisMeta* gst_buffer_get_cv_analysis_meta(GstBuffer* buffer);

/**
 * @brief Retrieves or attaches a @ref GstCvAnalysisMeta on a writable @p buffer.
 * @param buffer Writable GStreamer buffer.
 * @return Pointer to the existing or newly attached metadata, or @c nullptr on failure.
 */
GstCvAnalysisMeta* gst_buffer_get_or_add_cv_analysis_meta(GstBuffer* buffer);

G_END_DECLS

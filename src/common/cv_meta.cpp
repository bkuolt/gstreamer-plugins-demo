#include "common/cv_meta.hpp"

#include <algorithm>
#include <cstring>

namespace {

gboolean cv_analysis_meta_init(GstMeta* meta, gpointer /*params*/, GstBuffer* /*buffer*/
) {
    auto* m = reinterpret_cast<GstCvAnalysisMeta*>(meta);
    m->has_focus_metrics = FALSE;
    m->sharpness_score = 0.0;
    m->mean_luma = 0.0;
    m->has_motion_boxes = FALSE;
    m->num_boxes = 0;
    std::memset(m->boxes, 0, sizeof(m->boxes));
    return TRUE;
}

void cv_analysis_meta_free(GstMeta* /*meta*/, GstBuffer* /*buffer*/) {
    // POD only; nothing to free.
}

gboolean cv_analysis_meta_transform(GstBuffer* transbuf, GstMeta* meta, GstBuffer* /*buffer*/,
                                    GQuark type, gpointer /*data*/
) {
    if (!GST_META_TRANSFORM_IS_COPY(type)) {
        return FALSE;
    }

    const auto* src = reinterpret_cast<const GstCvAnalysisMeta*>(meta);
    auto* dst = gst_buffer_get_or_add_cv_analysis_meta(transbuf);
    if (!dst) {
        return FALSE;
    }

    dst->has_focus_metrics = src->has_focus_metrics;
    dst->sharpness_score = src->sharpness_score;
    dst->mean_luma = src->mean_luma;
    dst->has_motion_boxes = src->has_motion_boxes;
    dst->num_boxes = std::min<guint>(src->num_boxes, GST_CV_MAX_BOXES);
    std::memcpy(dst->boxes, src->boxes, sizeof(dst->boxes));
    return TRUE;
}

} // namespace

GType gst_cv_analysis_meta_api_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        GType registered = g_type_from_name("GstCvAnalysisMetaAPI");
        if (registered == 0) {
            // Tagless meta is preserved automatically by GstBaseTransform default transform_meta.
            static const gchar* tags[] = {nullptr};
            registered = gst_meta_api_type_register("GstCvAnalysisMetaAPI", tags);
        }
        g_once_init_leave(&type, registered);
    }
    return type;
}

const GstMetaInfo* gst_cv_analysis_meta_get_info(void) {
    static const GstMetaInfo* const meta_info = []() {
        const GstMetaInfo* info = gst_meta_get_info("GstCvAnalysisMeta");
        if (!info) {
            info = gst_meta_register(GST_CV_ANALYSIS_META_API_TYPE, "GstCvAnalysisMeta",
                                     sizeof(GstCvAnalysisMeta), cv_analysis_meta_init,
                                     cv_analysis_meta_free, cv_analysis_meta_transform);
        }
        return info;
    }();
    return meta_info;
}

GstCvAnalysisMeta* gst_buffer_get_cv_analysis_meta(GstBuffer* buffer) {
    g_return_val_if_fail(buffer != nullptr, nullptr);
    return reinterpret_cast<GstCvAnalysisMeta*>(
        gst_buffer_get_meta(buffer, GST_CV_ANALYSIS_META_API_TYPE));
}

GstCvAnalysisMeta* gst_buffer_get_or_add_cv_analysis_meta(GstBuffer* buffer) {
    g_return_val_if_fail(buffer != nullptr, nullptr);
    if (auto* existing = gst_buffer_get_cv_analysis_meta(buffer)) {
        return existing;
    }
    g_return_val_if_fail(gst_buffer_is_writable(buffer), nullptr);
    return reinterpret_cast<GstCvAnalysisMeta*>(
        gst_buffer_add_meta(buffer, GST_CV_ANALYSIS_META_INFO, nullptr));
}

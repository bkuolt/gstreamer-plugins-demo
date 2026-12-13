#include "plugins/learning/gstcvoverlaycomp.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/gst_raii.hpp"

#include <gst/video/video-overlay-composition.h>
#include <gst/video/video.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

GST_DEBUG_CATEGORY_STATIC(gst_cv_overlay_comp_debug);
#define GST_CAT_DEFAULT gst_cv_overlay_comp_debug

enum {
    PROP_0,
    PROP_TEXT,
    PROP_FORCE_BLEND,
    PROP_OPACITY,
};

struct OverlayCompState {
    GstVideoInfo info{};
    gboolean downstream_meta_ok = FALSE;
    std::string text = "GST-CV OSD";
    std::string cached_text;
    double cached_opacity = -1.0;
    GstVideoOverlayComposition* cached_comp = nullptr;

    ~OverlayCompState() {
        if (cached_comp != nullptr) {
            gst_video_overlay_composition_unref(cached_comp);
            cached_comp = nullptr;
        }
    }
};

struct _GstCvOverlayComp {
    GstBaseTransform parent;
    gboolean force_blend;
    gdouble opacity;
    OverlayCompState* state;
};

G_DEFINE_TYPE(GstCvOverlayComp, gst_cv_overlay_comp, GST_TYPE_BASE_TRANSFORM)

static GstStaticPadTemplate sink_template = GST_STATIC_PAD_TEMPLATE(
    "sink", GST_PAD_SINK, GST_PAD_ALWAYS,
    GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA, I420, NV12 }")));
static GstStaticPadTemplate src_template = GST_STATIC_PAD_TEMPLATE(
    "src", GST_PAD_SRC, GST_PAD_ALWAYS,
    GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA, I420, NV12 }")));

static void rebuild_composition(OverlayCompState& st, const std::string& text, double opacity) {
    if (st.cached_comp != nullptr) {
        gst_video_overlay_composition_unref(st.cached_comp);
        st.cached_comp = nullptr;
    }

    constexpr int kW = 320;
    constexpr int kH = 48;
    const auto bg_alpha = static_cast<uchar>(std::clamp(opacity * 180.0, 0.0, 255.0));
    const auto fg_alpha = static_cast<uchar>(std::clamp(opacity * 255.0, 0.0, 255.0));

    cv::Mat bgra(kH, kW, CV_8UC4, cv::Scalar(20, 24, 30, bg_alpha));
    cv::rectangle(bgra, cv::Rect(0, 0, kW, kH), cv::Scalar(0, 210, 255, fg_alpha), 2);
    if (!text.empty()) {
        cv::putText(bgra, text, cv::Point(12, 31), cv::FONT_HERSHEY_SIMPLEX, 0.65,
                    cv::Scalar(240, 250, 255, fg_alpha), 1, cv::LINE_AA);
    }

    // Premultiply RGB channels by alpha for GST_VIDEO_OVERLAY_FORMAT_FLAG_PREMULTIPLIED_ALPHA.
    for (int y = 0; y < kH; ++y) {
        auto* row = bgra.ptr<cv::Vec4b>(y);
        for (int x = 0; x < kW; ++x) {
            const int a = row[x][3];
            row[x][0] = static_cast<uchar>((static_cast<int>(row[x][0]) * a) / 255);
            row[x][1] = static_cast<uchar>((static_cast<int>(row[x][1]) * a) / 255);
            row[x][2] = static_cast<uchar>((static_cast<int>(row[x][2]) * a) / 255);
        }
    }

    const gsize buf_size = static_cast<gsize>(kW) * static_cast<gsize>(kH) * 4U;
    GstBuffer* ov_buf = gst_buffer_new_allocate(nullptr, buf_size, nullptr);
    if (ov_buf == nullptr) {
        return;
    }

    GstMapInfo map{};
    if (gst_buffer_map(ov_buf, &map, GST_MAP_WRITE)) {
        std::memcpy(map.data, bgra.data, std::min<gsize>(map.size, buf_size));
        gst_buffer_unmap(ov_buf, &map);
    }
    gst_buffer_add_video_meta(ov_buf, GST_VIDEO_FRAME_FLAG_NONE, GST_VIDEO_FORMAT_BGRA, kW, kH);

    GstVideoOverlayRectangle* rect = gst_video_overlay_rectangle_new_raw(
        ov_buf, 16, 16, kW, kH, GST_VIDEO_OVERLAY_FORMAT_FLAG_PREMULTIPLIED_ALPHA);
    gst_buffer_unref(ov_buf); // transfer none: rect holds its own ref

    if (rect != nullptr) {
        st.cached_comp = gst_video_overlay_composition_new(rect);
        gst_video_overlay_rectangle_unref(rect); // transfer none: composition holds its own ref
    }

    st.cached_text = text;
    st.cached_opacity = opacity;
}

static void gst_cv_overlay_comp_set_property(GObject* obj, guint prop_id, const GValue* value,
                                             GParamSpec* pspec) {
    GstCvOverlayComp* self = GST_CV_OVERLAY_COMP(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_TEXT: {
        const gchar* s = g_value_get_string(value);
        self->state->text = (s != nullptr) ? s : "";
        break;
    }
    case PROP_FORCE_BLEND:
        self->force_blend = g_value_get_boolean(value);
        break;
    case PROP_OPACITY:
        self->opacity = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_overlay_comp_get_property(GObject* obj, guint prop_id, GValue* value,
                                             GParamSpec* pspec) {
    GstCvOverlayComp* self = GST_CV_OVERLAY_COMP(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_TEXT:
        g_value_set_string(value, self->state->text.c_str());
        break;
    case PROP_FORCE_BLEND:
        g_value_set_boolean(value, self->force_blend);
        break;
    case PROP_OPACITY:
        g_value_set_double(value, self->opacity);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_overlay_comp_set_caps(GstBaseTransform* trans, GstCaps* incaps,
                                             GstCaps* /*outcaps*/) {
    GstCvOverlayComp* self = GST_CV_OVERLAY_COMP(trans);
    if (!gst_video_info_from_caps(&self->state->info, incaps)) {
        GST_ERROR_OBJECT(self, "Failed to parse video info from caps");
        return FALSE;
    }
    return TRUE;
}

static gboolean gst_cv_overlay_comp_decide_allocation(GstBaseTransform* trans, GstQuery* query) {
    GstCvOverlayComp* self = GST_CV_OVERLAY_COMP(trans);
    const gboolean has_meta =
        gst_query_find_allocation_meta(query, GST_VIDEO_OVERLAY_COMPOSITION_META_API_TYPE, nullptr);
    {
        gstcv::ObjectLock lock(self);
        self->state->downstream_meta_ok = has_meta;
    }
    GST_INFO_OBJECT(self, "Downstream GstVideoOverlayCompositionMeta support: %s",
                    has_meta ? "yes" : "no");
    return GST_BASE_TRANSFORM_CLASS(gst_cv_overlay_comp_parent_class)
        ->decide_allocation(trans, query);
}

static gboolean gst_cv_overlay_comp_stop(GstBaseTransform* trans) {
    GstCvOverlayComp* self = GST_CV_OVERLAY_COMP(trans);
    if (self->state->cached_comp != nullptr) {
        gst_video_overlay_composition_unref(self->state->cached_comp);
        self->state->cached_comp = nullptr;
    }
    return TRUE;
}

static void gst_cv_overlay_comp_finalize(GObject* obj) {
    GstCvOverlayComp* self = GST_CV_OVERLAY_COMP(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_overlay_comp_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_overlay_comp_transform_ip(GstBaseTransform* trans, GstBuffer* buf) {
    GstCvOverlayComp* self = GST_CV_OVERLAY_COMP(trans);

    std::string text;
    bool force_blend = false;
    double opacity = 0.85;
    bool downstream_ok = false;
    {
        gstcv::ObjectLock lock(self);
        text = self->state->text;
        force_blend = (self->force_blend != FALSE);
        opacity = std::clamp(self->opacity, 0.0, 1.0);
        downstream_ok = (self->state->downstream_meta_ok != FALSE);
    }

    auto& st = *self->state;
    if (st.cached_comp == nullptr || st.cached_text != text ||
        std::abs(st.cached_opacity - opacity) > 1e-4) {
        rebuild_composition(st, text, opacity);
    }
    if (st.cached_comp == nullptr) {
        return GST_FLOW_OK;
    }

    if (downstream_ok && !force_blend) {
        gst_buffer_add_video_overlay_composition_meta(buf, st.cached_comp);
    } else {
        GstVideoFrame vf{};
        if (gst_video_frame_map(&vf, &st.info, buf, GST_MAP_READWRITE)) {
            gst_video_overlay_composition_blend(st.cached_comp, &vf);
            gst_video_frame_unmap(&vf);
        }
    }

    return GST_FLOW_OK;
}

static void gst_cv_overlay_comp_class_init(GstCvOverlayCompClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);

    gobject_class->set_property = gst_cv_overlay_comp_set_property;
    gobject_class->get_property = gst_cv_overlay_comp_get_property;
    gobject_class->finalize = gst_cv_overlay_comp_finalize;

    g_object_class_install_property(gobject_class, PROP_TEXT,
                                    g_param_spec_string("text", "Text", "Overlay banner text",
                                                        "GST-CV OSD", gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_FORCE_BLEND,
        g_param_spec_boolean("force-blend", "Force Blend",
                             "Force software blending even when downstream supports meta", FALSE,
                             gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_OPACITY,
                                    g_param_spec_double("opacity", "Opacity", "Overlay opacity",
                                                        0.0, 1.0, 0.85, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Overlay Composition OSD", "Filter/Video/OSD",
                               "Non-destructive OSD via GstVideoOverlayCompositionMeta");

    base_class->set_caps = gst_cv_overlay_comp_set_caps;
    base_class->decide_allocation = gst_cv_overlay_comp_decide_allocation;
    base_class->stop = gst_cv_overlay_comp_stop;
    base_class->transform_ip = gst_cv_overlay_comp_transform_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_overlay_comp_debug, "cvoverlaycomp", 0,
                            "OpenCV GstVideoOverlayCompositionMeta OSD");
}

static void gst_cv_overlay_comp_init(GstCvOverlayComp* self) {
    self->force_blend = FALSE;
    self->opacity = 0.85;
    gstcv::init_state(self->state);
    gst_base_transform_set_in_place(GST_BASE_TRANSFORM(self), TRUE);
}

#include "plugins/studio/gstcvcartoon.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>

GST_DEBUG_CATEGORY_STATIC(gst_cv_cartoon_debug);
#define GST_CAT_DEFAULT gst_cv_cartoon_debug

enum {
    PROP_0,
    PROP_LEVELS,
    PROP_EDGE_BLOCK,
    PROP_SMOOTH_PASSES,
};

struct CartoonState {
    cv::Mat bgr_scratch;
    cv::Mat small1;
    cv::Mat small2;
    cv::Mat up;
    cv::Mat gray;
    cv::Mat edges;
};

struct _GstCvCartoon {
    GstVideoFilter parent;
    gint levels;
    gint edge_block;
    gint smooth_passes;
    CartoonState* state;
};

G_DEFINE_TYPE(GstCvCartoon, gst_cv_cartoon, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

static void gst_cv_cartoon_set_property(GObject* obj, guint prop_id, const GValue* value,
                                        GParamSpec* pspec) {
    GstCvCartoon* self = GST_CV_CARTOON(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_LEVELS:
        self->levels = g_value_get_int(value);
        break;
    case PROP_EDGE_BLOCK:
        self->edge_block = g_value_get_int(value);
        break;
    case PROP_SMOOTH_PASSES:
        self->smooth_passes = g_value_get_int(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_cartoon_get_property(GObject* obj, guint prop_id, GValue* value,
                                        GParamSpec* pspec) {
    GstCvCartoon* self = GST_CV_CARTOON(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_LEVELS:
        g_value_set_int(value, self->levels);
        break;
    case PROP_EDGE_BLOCK:
        g_value_set_int(value, self->edge_block);
        break;
    case PROP_SMOOTH_PASSES:
        g_value_set_int(value, self->smooth_passes);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_cartoon_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                        GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                        GstVideoInfo* /*out_info*/
) {
    GstCvCartoon* self = GST_CV_CARTOON(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_cartoon_finalize(GObject* obj) {
    GstCvCartoon* self = GST_CV_CARTOON(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_cartoon_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_cartoon_transform_frame_ip(GstVideoFilter* filter,
                                                       GstVideoFrame* frame) {
    GstCvCartoon* self = GST_CV_CARTOON(filter);

    int levels = 6;
    int block = 9;
    int passes = 2;
    {
        gstcv::ObjectLock lock(self);
        levels = std::clamp(self->levels, 2, 12);
        block = gstcv::clamp_odd(self->edge_block, 3);
        passes = std::clamp(self->smooth_passes, 1, 4);
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);

    cv::cvtColor(bgr, self->state->gray, cv::COLOR_BGR2GRAY);
    cv::medianBlur(self->state->gray, self->state->gray, 5);
    cv::adaptiveThreshold(self->state->gray, self->state->edges, 255, cv::ADAPTIVE_THRESH_MEAN_C,
                          cv::THRESH_BINARY, block, 7);

    const cv::Size half(std::max(1, bgr.cols / 2), std::max(1, bgr.rows / 2));
    cv::resize(bgr, self->state->small1, half, 0.0, 0.0, cv::INTER_AREA);
    for (int i = 0; i < passes; ++i) {
        cv::bilateralFilter(self->state->small1, self->state->small2, 7, 50.0, 50.0);
        std::swap(self->state->small1, self->state->small2);
    }
    cv::resize(self->state->small1, self->state->up, bgr.size(), 0.0, 0.0, cv::INTER_LINEAR);

    const int div = std::max(1, 256 / levels);
    const int half_div = div / 2;
    self->state->up = (self->state->up / div) * div + half_div;

    bgr.setTo(cv::Scalar(0, 0, 0));
    self->state->up.copyTo(bgr, self->state->edges);

    gstcv::from_bgr(bgr, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_cartoon_class_init(GstCvCartoonClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_cartoon_set_property;
    gobject_class->get_property = gst_cv_cartoon_get_property;
    gobject_class->finalize = gst_cv_cartoon_finalize;

    g_object_class_install_property(gobject_class, PROP_LEVELS,
                                    g_param_spec_int("levels", "Color Levels",
                                                     "Color quantization levels per channel", 2, 12,
                                                     6, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_EDGE_BLOCK,
                                    g_param_spec_int("edge-block", "Edge Block Size",
                                                     "Adaptive threshold ink block size", 3, 21, 9,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SMOOTH_PASSES,
                                    g_param_spec_int("smooth-passes", "Smooth Passes",
                                                     "Number of bilateral filter passes", 1, 4, 2,
                                                     gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV Cel-Shaded Cartoon Filter", "Filter/Effect/Video/FX",
        "Comic book cel-shading via bilateral smoothing, color quantization, and ink edges");

    vfilter_class->set_info = gst_cv_cartoon_set_info;
    vfilter_class->transform_frame_ip = gst_cv_cartoon_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_cartoon_debug, "cvcartoon", 0, "OpenCV cel-shaded cartoon");
}

static void gst_cv_cartoon_init(GstCvCartoon* self) {
    self->levels = 6;
    self->edge_block = 9;
    self->smooth_passes = 2;
    gstcv::init_state(self->state);
}

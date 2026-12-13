#include "plugins/studio/gstcvbeauty.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <cmath>

GST_DEBUG_CATEGORY_STATIC(gst_cv_beauty_debug);
#define GST_CAT_DEFAULT gst_cv_beauty_debug

enum {
    PROP_0,
    PROP_SMOOTH,
    PROP_DETAIL,
    PROP_SATURATION,
};

struct BeautyState {
    cv::Mat bgr_scratch;
    cv::Mat orig_scratch;
    cv::Mat small_in;
    cv::Mat small_out;
    cv::Mat smooth_up;
    cv::Mat blur_hp;
    cv::Mat hsv;
    std::array<cv::Mat, 3> hsv_channels;
};

struct _GstCvBeauty {
    GstVideoFilter parent;
    gdouble smooth;
    gdouble detail;
    gdouble saturation;
    BeautyState* state;
};

G_DEFINE_TYPE(GstCvBeauty, gst_cv_beauty, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

static void gst_cv_beauty_set_property(GObject* obj, guint prop_id, const GValue* value,
                                       GParamSpec* pspec) {
    GstCvBeauty* self = GST_CV_BEAUTY(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_SMOOTH:
        self->smooth = g_value_get_double(value);
        break;
    case PROP_DETAIL:
        self->detail = g_value_get_double(value);
        break;
    case PROP_SATURATION:
        self->saturation = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_beauty_get_property(GObject* obj, guint prop_id, GValue* value,
                                       GParamSpec* pspec) {
    GstCvBeauty* self = GST_CV_BEAUTY(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_SMOOTH:
        g_value_set_double(value, self->smooth);
        break;
    case PROP_DETAIL:
        g_value_set_double(value, self->detail);
        break;
    case PROP_SATURATION:
        g_value_set_double(value, self->saturation);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_beauty_before_transform(GstBaseTransform* trans, GstBuffer* /*buffer*/) {
    GstCvBeauty* self = GST_CV_BEAUTY(trans);
    bool noop = false;
    {
        gstcv::ObjectLock lock(self);
        noop = (self->smooth <= 0.001 && self->detail <= 0.001 &&
                std::abs(self->saturation - 1.0) <= 0.01);
    }
    gst_base_transform_set_passthrough(trans, noop ? TRUE : FALSE);
}

static gboolean gst_cv_beauty_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                       GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                       GstVideoInfo* /*out_info*/
) {
    GstCvBeauty* self = GST_CV_BEAUTY(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_beauty_finalize(GObject* obj) {
    GstCvBeauty* self = GST_CV_BEAUTY(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_beauty_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_beauty_transform_frame_ip(GstVideoFilter* filter,
                                                      GstVideoFrame* frame) {
    GstCvBeauty* self = GST_CV_BEAUTY(filter);

    double smooth = 0.55;
    double detail = 0.35;
    double saturation = 1.1;
    {
        gstcv::ObjectLock lock(self);
        smooth = self->smooth;
        detail = self->detail;
        saturation = self->saturation;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);

    bgr.copyTo(self->state->orig_scratch);
    const cv::Mat& orig = self->state->orig_scratch;

    if (smooth > 0.001) {
        const cv::Size half(std::max(1, bgr.cols / 2), std::max(1, bgr.rows / 2));
        cv::resize(orig, self->state->small_in, half, 0.0, 0.0, cv::INTER_AREA);
        cv::bilateralFilter(self->state->small_in, self->state->small_out, 5, 45.0, 45.0);
        cv::resize(self->state->small_out, self->state->smooth_up, bgr.size(), 0.0, 0.0,
                   cv::INTER_LINEAR);
        cv::addWeighted(self->state->smooth_up, smooth, orig, 1.0 - smooth, 0.0, bgr);
    }

    if (detail > 0.001) {
        cv::GaussianBlur(orig, self->state->blur_hp, cv::Size(5, 5), 0.0);
        cv::addWeighted(bgr, 1.0, orig, detail, 0.0, bgr);
        cv::addWeighted(bgr, 1.0, self->state->blur_hp, -detail, 0.0, bgr);
    }

    if (std::abs(saturation - 1.0) > 0.01) {
        cv::cvtColor(bgr, self->state->hsv, cv::COLOR_BGR2HSV);
        cv::split(self->state->hsv, self->state->hsv_channels.data());
        self->state->hsv_channels[1].convertTo(self->state->hsv_channels[1], CV_8U, saturation,
                                               0.0);
        cv::merge(self->state->hsv_channels.data(), 3, self->state->hsv);
        cv::cvtColor(self->state->hsv, bgr, cv::COLOR_HSV2BGR);
    }

    gstcv::from_bgr(bgr, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_beauty_class_init(GstCvBeautyClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_beauty_set_property;
    gobject_class->get_property = gst_cv_beauty_get_property;
    gobject_class->finalize = gst_cv_beauty_finalize;

    g_object_class_install_property(gobject_class, PROP_SMOOTH,
                                    g_param_spec_double("smooth", "Smooth",
                                                        "Bilateral skin smoothing blend", 0.0, 1.0,
                                                        0.55, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_DETAIL,
                                    g_param_spec_double("detail", "Detail",
                                                        "High-pass detail pop strength", 0.0, 1.0,
                                                        0.35, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SATURATION,
                                    g_param_spec_double("saturation", "Saturation",
                                                        "HSV saturation multiplier", 0.5, 1.8, 1.1,
                                                        gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV Studio Beauty Filter", "Filter/Effect/Video/Studio",
        "Bilateral skin smoothing with high-pass detail pop and saturation boost");

    base_class->before_transform = gst_cv_beauty_before_transform;
    vfilter_class->set_info = gst_cv_beauty_set_info;
    vfilter_class->transform_frame_ip = gst_cv_beauty_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_beauty_debug, "cvbeauty", 0, "OpenCV studio beauty filter");
}

static void gst_cv_beauty_init(GstCvBeauty* self) {
    self->smooth = 0.55;
    self->detail = 0.35;
    self->saturation = 1.1;
    gstcv::init_state(self->state);
}

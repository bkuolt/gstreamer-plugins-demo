#include "plugins/studio/gstcvneon.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <array>

GST_DEBUG_CATEGORY_STATIC(gst_cv_neon_debug);
#define GST_CAT_DEFAULT gst_cv_neon_debug

enum {
    PROP_0,
    PROP_LOW_THRESH,
    PROP_HIGH_THRESH,
    PROP_GLOW,
    PROP_BG_DIM,
    PROP_COLOR,
};

struct NeonState {
    cv::Mat bgr_scratch;
    cv::Mat gray;
    cv::Mat edges;
    cv::Mat tinted;
    cv::Mat bloom;
};

struct _GstCvNeon {
    GstVideoFilter parent;
    gdouble low_thresh;
    gdouble high_thresh;
    gint glow;
    gdouble bg_dim;
    GstCvNeonColor color;
    NeonState* state;
};

G_DEFINE_TYPE(GstCvNeon, gst_cv_neon, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_neon_color_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_NEON_CYAN, "Neon cyan", "cyan"},
            {GST_CV_NEON_MAGENTA, "Neon magenta", "magenta"},
            {GST_CV_NEON_LIME, "Neon lime", "lime"},
            {GST_CV_NEON_ORANGE, "Neon orange", "orange"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvNeonColor", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_neon_set_property(GObject* obj, guint prop_id, const GValue* value,
                                     GParamSpec* pspec) {
    GstCvNeon* self = GST_CV_NEON(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_LOW_THRESH:
        self->low_thresh = g_value_get_double(value);
        break;
    case PROP_HIGH_THRESH:
        self->high_thresh = g_value_get_double(value);
        break;
    case PROP_GLOW:
        self->glow = g_value_get_int(value);
        break;
    case PROP_BG_DIM:
        self->bg_dim = g_value_get_double(value);
        break;
    case PROP_COLOR:
        self->color = static_cast<GstCvNeonColor>(g_value_get_enum(value));
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_neon_get_property(GObject* obj, guint prop_id, GValue* value,
                                     GParamSpec* pspec) {
    GstCvNeon* self = GST_CV_NEON(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_LOW_THRESH:
        g_value_set_double(value, self->low_thresh);
        break;
    case PROP_HIGH_THRESH:
        g_value_set_double(value, self->high_thresh);
        break;
    case PROP_GLOW:
        g_value_set_int(value, self->glow);
        break;
    case PROP_BG_DIM:
        g_value_set_double(value, self->bg_dim);
        break;
    case PROP_COLOR:
        g_value_set_enum(value, self->color);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_neon_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                     GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                     GstVideoInfo* /*out_info*/
) {
    GstCvNeon* self = GST_CV_NEON(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_neon_finalize(GObject* obj) {
    GstCvNeon* self = GST_CV_NEON(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_neon_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_neon_transform_frame_ip(GstVideoFilter* filter, GstVideoFrame* frame) {
    GstCvNeon* self = GST_CV_NEON(filter);

    double low = 60.0;
    double high = 150.0;
    int glow = 11;
    double bg_dim = 0.25;
    GstCvNeonColor color = GST_CV_NEON_CYAN;
    {
        gstcv::ObjectLock lock(self);
        low = self->low_thresh;
        high = self->high_thresh;
        glow = gstcv::clamp_odd(self->glow, 3);
        bg_dim = self->bg_dim;
        color = self->color;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);

    cv::cvtColor(bgr, self->state->gray, cv::COLOR_BGR2GRAY);
    cv::GaussianBlur(self->state->gray, self->state->gray, cv::Size(5, 5), 0.0);
    cv::Canny(self->state->gray, self->state->edges, low, high);
    cv::dilate(self->state->edges, self->state->edges, cv::Mat(), cv::Point(-1, -1), 1);

    static constexpr std::array<std::array<int, 3>, 4> kNeonBgr = {{
        {255, 240, 0},  // CYAN
        {230, 40, 255}, // MAGENTA
        {40, 255, 110}, // LIME
        {20, 140, 255}, // ORANGE
    }};
    const auto idx = static_cast<std::size_t>(color);
    const auto& c = idx < kNeonBgr.size() ? kNeonBgr[idx] : kNeonBgr[0];
    const cv::Scalar tint(c[0], c[1], c[2]);

    self->state->tinted.create(bgr.size(), CV_8UC3);
    self->state->tinted.setTo(cv::Scalar(0, 0, 0));
    self->state->tinted.setTo(tint, self->state->edges);

    cv::GaussianBlur(self->state->tinted, self->state->bloom, cv::Size(glow, glow), 0.0);
    cv::addWeighted(bgr, bg_dim, self->state->bloom, 1.0, 0.0, bgr);
    cv::add(bgr, self->state->tinted, bgr);

    gstcv::from_bgr(bgr, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_neon_class_init(GstCvNeonClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_neon_set_property;
    gobject_class->get_property = gst_cv_neon_get_property;
    gobject_class->finalize = gst_cv_neon_finalize;

    g_object_class_install_property(gobject_class, PROP_LOW_THRESH,
                                    g_param_spec_double("low-thresh", "Low Threshold",
                                                        "Canny lower edge threshold", 10.0, 200.0,
                                                        60.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_HIGH_THRESH,
                                    g_param_spec_double("high-thresh", "High Threshold",
                                                        "Canny upper edge threshold", 20.0, 255.0,
                                                        150.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_GLOW,
                                    g_param_spec_int("glow", "Glow Kernel",
                                                     "Gaussian bloom kernel size", 3, 31, 11,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_BG_DIM,
                                    g_param_spec_double("bg-dim", "Background Dim",
                                                        "Original frame brightness factor", 0.0,
                                                        1.0, 0.25, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_COLOR,
                                    g_param_spec_enum("color", "Neon Color", "Neon edge glow color",
                                                      GST_TYPE_CV_NEON_COLOR, GST_CV_NEON_CYAN,
                                                      gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Neon Edge Bloom", "Filter/Effect/Video/FX",
                               "Glowing Canny neon edges with Gaussian bloom over dimmed video");

    vfilter_class->set_info = gst_cv_neon_set_info;
    vfilter_class->transform_frame_ip = gst_cv_neon_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_neon_debug, "cvneon", 0, "OpenCV neon edge bloom filter");
}

static void gst_cv_neon_init(GstCvNeon* self) {
    self->low_thresh = 60.0;
    self->high_thresh = 150.0;
    self->glow = 11;
    self->bg_dim = 0.25;
    self->color = GST_CV_NEON_CYAN;
    gstcv::init_state(self->state);
}

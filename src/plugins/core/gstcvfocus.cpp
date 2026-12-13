#include "plugins/core/gstcvfocus.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/cv_meta.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <array>
#include <cstdint>

GST_DEBUG_CATEGORY_STATIC(gst_cv_focus_debug);
#define GST_CAT_DEFAULT gst_cv_focus_debug

namespace {

constexpr std::array<std::array<uint8_t, 3>, 4> kPeakingColors = {{
    {0, 255, 80},  // GST_CV_FOCUS_COLOR_GREEN
    {255, 40, 40}, // GST_CV_FOCUS_COLOR_RED
    {0, 240, 255}, // GST_CV_FOCUS_COLOR_CYAN
    {255, 230, 0}, // GST_CV_FOCUS_COLOR_YELLOW
}};

} // namespace

enum {
    PROP_0,
    PROP_PEAKING,
    PROP_PEAKING_THRESHOLD,
    PROP_PEAKING_COLOR,
    PROP_ANALYZE_INTERVAL,
    PROP_ROI_SCALE,
};

struct FocusState {
    guint64 frame_count = 0;
    gdouble last_sharpness = 0.0;
    gdouble last_mean_luma = 0.0;
    gboolean has_metrics = FALSE;
    cv::Mat gray_scratch;
    cv::Mat small_gray;
    cv::Mat lap_16s;
    cv::Mat abs_lap_8u;
    cv::Mat peaking_mask;
};

struct _GstCvFocus {
    GstVideoFilter parent;
    gboolean peaking;
    gdouble peaking_threshold;
    GstCvFocusColor peaking_color;
    guint analyze_interval;
    gdouble roi_scale;
    FocusState* state;
};

G_DEFINE_TYPE(GstCvFocus, gst_cv_focus, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = GST_STATIC_PAD_TEMPLATE(
    "sink", GST_PAD_SINK, GST_PAD_ALWAYS,
    GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA, GRAY8, NV12, I420 }")));

static GstStaticPadTemplate src_template = GST_STATIC_PAD_TEMPLATE(
    "src", GST_PAD_SRC, GST_PAD_ALWAYS,
    GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA, GRAY8, NV12, I420 }")));

GType gst_cv_focus_color_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_FOCUS_COLOR_GREEN, "Green peaking highlight", "green"},
            {GST_CV_FOCUS_COLOR_RED, "Red peaking highlight", "red"},
            {GST_CV_FOCUS_COLOR_CYAN, "Cyan peaking highlight", "cyan"},
            {GST_CV_FOCUS_COLOR_YELLOW, "Yellow peaking highlight", "yellow"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvFocusColor", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_focus_set_property(GObject* object, guint prop_id, const GValue* value,
                                      GParamSpec* pspec) {
    GstCvFocus* self = GST_CV_FOCUS(object);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_PEAKING:
        self->peaking = g_value_get_boolean(value);
        break;
    case PROP_PEAKING_THRESHOLD:
        self->peaking_threshold = g_value_get_double(value);
        break;
    case PROP_PEAKING_COLOR:
        self->peaking_color = static_cast<GstCvFocusColor>(g_value_get_enum(value));
        break;
    case PROP_ANALYZE_INTERVAL:
        self->analyze_interval = g_value_get_uint(value);
        break;
    case PROP_ROI_SCALE:
        self->roi_scale = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void gst_cv_focus_get_property(GObject* object, guint prop_id, GValue* value,
                                      GParamSpec* pspec) {
    GstCvFocus* self = GST_CV_FOCUS(object);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_PEAKING:
        g_value_set_boolean(value, self->peaking);
        break;
    case PROP_PEAKING_THRESHOLD:
        g_value_set_double(value, self->peaking_threshold);
        break;
    case PROP_PEAKING_COLOR:
        g_value_set_enum(value, self->peaking_color);
        break;
    case PROP_ANALYZE_INTERVAL:
        g_value_set_uint(value, self->analyze_interval);
        break;
    case PROP_ROI_SCALE:
        g_value_set_double(value, self->roi_scale);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_focus_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                      GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                      GstVideoInfo* /*out_info*/
) {
    GstCvFocus* self = GST_CV_FOCUS(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static gboolean gst_cv_focus_stop(GstBaseTransform* trans) {
    GstCvFocus* self = GST_CV_FOCUS(trans);
    if (self->state) {
        self->state->frame_count = 0;
        self->state->has_metrics = FALSE;
        self->state->last_sharpness = 0.0;
        self->state->last_mean_luma = 0.0;
    }
    return TRUE;
}

static void gst_cv_focus_finalize(GObject* object) {
    GstCvFocus* self = GST_CV_FOCUS(object);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_focus_parent_class)->finalize(object);
}

static GstFlowReturn gst_cv_focus_transform_frame_ip(GstVideoFilter* filter, GstVideoFrame* frame) {
    GstCvFocus* self = GST_CV_FOCUS(filter);

    gboolean peaking = FALSE;
    gdouble threshold = 35.0;
    GstCvFocusColor color = GST_CV_FOCUS_COLOR_GREEN;
    guint interval = 1;
    gdouble roi_scale = 0.5;
    {
        gstcv::ObjectLock lock(self);
        peaking = self->peaking;
        threshold = self->peaking_threshold;
        color = self->peaking_color;
        interval = self->analyze_interval > 0 ? self->analyze_interval : 1;
        roi_scale = self->roi_scale;
    }

    cv::Mat gray = gstcv::extract_grayscale(frame, self->state->gray_scratch);
    if (gray.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }

    if ((self->state->frame_count % interval) == 0 || !self->state->has_metrics) {
        cv::Mat metric_src = gray;
        if (roi_scale < 0.99 && gray.cols >= 64 && gray.rows >= 64) {
            cv::resize(gray, self->state->small_gray, cv::Size(), roi_scale, roi_scale,
                       cv::INTER_AREA);
            metric_src = self->state->small_gray;
        }
        cv::Laplacian(metric_src, self->state->lap_16s, CV_16S, 3);
        cv::Scalar mean_val;
        cv::Scalar stddev_val;
        cv::meanStdDev(self->state->lap_16s, mean_val, stddev_val);
        self->state->last_sharpness = stddev_val[0] * stddev_val[0];
        self->state->last_mean_luma = cv::mean(metric_src)[0];
        self->state->has_metrics = TRUE;
    }

    ++self->state->frame_count;

    if (auto* meta = gst_buffer_get_or_add_cv_analysis_meta(frame->buffer)) {
        meta->has_focus_metrics = TRUE;
        meta->sharpness_score = self->state->last_sharpness;
        meta->mean_luma = self->state->last_mean_luma;
    }

    if (peaking) {
        cv::Laplacian(gray, self->state->lap_16s, CV_16S, 3);
        cv::convertScaleAbs(self->state->lap_16s, self->state->abs_lap_8u);
        cv::threshold(self->state->abs_lap_8u, self->state->peaking_mask, threshold, 255.0,
                      cv::THRESH_BINARY);

        cv::Mat dst = gstcv::wrap_plane0(frame);
        const auto idx = static_cast<std::size_t>(color);
        const auto& rgb = idx < kPeakingColors.size() ? kPeakingColors[idx] : kPeakingColors[0];
        dst.setTo(gstcv::make_color_scalar(GST_VIDEO_FRAME_FORMAT(frame), rgb[0], rgb[1], rgb[2]),
                  self->state->peaking_mask);
    }

    return GST_FLOW_OK;
}

static void gst_cv_focus_class_init(GstCvFocusClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_focus_set_property;
    gobject_class->get_property = gst_cv_focus_get_property;
    gobject_class->finalize = gst_cv_focus_finalize;

    g_object_class_install_property(gobject_class, PROP_PEAKING,
                                    g_param_spec_boolean("peaking", "Focus Peaking",
                                                         "Highlight sharp edges in-place", FALSE,
                                                         gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_PEAKING_THRESHOLD,
        g_param_spec_double("peaking-threshold", "Peaking Threshold",
                            "Laplacian magnitude threshold for focus peaking", 1.0, 255.0, 35.0,
                            gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_PEAKING_COLOR,
        g_param_spec_enum("peaking-color", "Peaking Color",
                          "Highlight color used for focus peaking", GST_TYPE_CV_FOCUS_COLOR,
                          GST_CV_FOCUS_COLOR_GREEN, gstcv::kPropReadWrite));

    g_object_class_install_property(gobject_class, PROP_ANALYZE_INTERVAL,
                                    g_param_spec_uint("analyze-interval", "Analyze Interval",
                                                      "Compute focus metrics every N frames", 1, 60,
                                                      1, gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_ROI_SCALE,
        g_param_spec_double("roi-scale", "ROI Scale", "Downscale factor for focus metric analysis",
                            0.25, 1.0, 0.5, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV Focus & Sharpness Analyzer", "Filter/Analyzer/Video",
        "Computes Laplacian sharpness and mean luma into GstCvAnalysisMeta with optional focus "
        "peaking");

    base_class->stop = gst_cv_focus_stop;
    vfilter_class->set_info = gst_cv_focus_set_info;
    vfilter_class->transform_frame_ip = gst_cv_focus_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_focus_debug, "cvfocus", 0,
                            "OpenCV focus analyzer and peaking filter");
}

static void gst_cv_focus_init(GstCvFocus* self) {
    self->peaking = FALSE;
    self->peaking_threshold = 35.0;
    self->peaking_color = GST_CV_FOCUS_COLOR_GREEN;
    self->analyze_interval = 1;
    self->roi_scale = 0.5;
    gstcv::init_state(self->state);
}

#include "plugins/studio/gstcvtiltshift.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

GST_DEBUG_CATEGORY_STATIC(gst_cv_tiltshift_debug);
#define GST_CAT_DEFAULT gst_cv_tiltshift_debug

enum {
    PROP_0,
    PROP_CENTER_Y,
    PROP_BAND,
    PROP_BLUR_SIZE,
    PROP_SATURATION,
};

struct TiltShiftState {
    cv::Mat bgr_scratch;
    cv::Mat blurred;
    cv::Mat hsv;
    std::array<cv::Mat, 3> hsv_channels;
    std::vector<float> row_weights;
    int cached_h = 0;
    double cached_cy = -1.0;
    double cached_band = -1.0;
};

struct _GstCvTiltShift {
    GstVideoFilter parent;
    gdouble center_y;
    gdouble band;
    gint blur_size;
    gdouble saturation;
    TiltShiftState* state;
};

G_DEFINE_TYPE(GstCvTiltShift, gst_cv_tiltshift, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

static void gst_cv_tiltshift_set_property(GObject* obj, guint prop_id, const GValue* value,
                                          GParamSpec* pspec) {
    GstCvTiltShift* self = GST_CV_TILTSHIFT(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_CENTER_Y:
        self->center_y = g_value_get_double(value);
        break;
    case PROP_BAND:
        self->band = g_value_get_double(value);
        break;
    case PROP_BLUR_SIZE:
        self->blur_size = g_value_get_int(value);
        break;
    case PROP_SATURATION:
        self->saturation = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_tiltshift_get_property(GObject* obj, guint prop_id, GValue* value,
                                          GParamSpec* pspec) {
    GstCvTiltShift* self = GST_CV_TILTSHIFT(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_CENTER_Y:
        g_value_set_double(value, self->center_y);
        break;
    case PROP_BAND:
        g_value_set_double(value, self->band);
        break;
    case PROP_BLUR_SIZE:
        g_value_set_int(value, self->blur_size);
        break;
    case PROP_SATURATION:
        g_value_set_double(value, self->saturation);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_tiltshift_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                          GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                          GstVideoInfo* /*out_info*/
) {
    GstCvTiltShift* self = GST_CV_TILTSHIFT(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_tiltshift_finalize(GObject* obj) {
    GstCvTiltShift* self = GST_CV_TILTSHIFT(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_tiltshift_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_tiltshift_transform_frame_ip(GstVideoFilter* filter,
                                                         GstVideoFrame* frame) {
    GstCvTiltShift* self = GST_CV_TILTSHIFT(filter);

    double cy = 0.5;
    double band = 0.18;
    int k = 21;
    double sat = 1.25;
    {
        gstcv::ObjectLock lock(self);
        cy = self->center_y;
        band = self->band;
        k = gstcv::clamp_odd(self->blur_size, 5);
        sat = self->saturation;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);

    cv::GaussianBlur(bgr, self->state->blurred, cv::Size(k, k), 0.0);

    if (self->state->cached_h != bgr.rows || std::abs(self->state->cached_cy - cy) > 1e-4 ||
        std::abs(self->state->cached_band - band) > 1e-4) {
        self->state->row_weights.resize(static_cast<std::size_t>(bgr.rows));
        const double half_band = band * 0.5;
        const double feather = std::max(0.05, band * 0.75);
        for (int y = 0; y < bgr.rows; ++y) {
            const double yn = static_cast<double>(y) / std::max(1, bgr.rows - 1);
            const double dist = std::abs(yn - cy);
            double w = 0.0;
            if (dist > half_band) {
                w = std::clamp((dist - half_band) / feather, 0.0, 1.0);
            }
            self->state->row_weights[static_cast<std::size_t>(y)] = static_cast<float>(w);
        }
        self->state->cached_h = bgr.rows;
        self->state->cached_cy = cy;
        self->state->cached_band = band;
    }

    for (int y = 0; y < bgr.rows; ++y) {
        const float w = self->state->row_weights[static_cast<std::size_t>(y)];
        if (w <= 0.001F) {
            continue;
        }
        const float inv = 1.0F - w;
        auto* drow = bgr.ptr<cv::Vec3b>(y);
        const auto* brow = self->state->blurred.ptr<cv::Vec3b>(y);
        for (int x = 0; x < bgr.cols; ++x) {
            for (int c = 0; c < 3; ++c) {
                drow[x][c] = static_cast<uint8_t>(drow[x][c] * inv + brow[x][c] * w);
            }
        }
    }

    if (sat > 1.01) {
        cv::cvtColor(bgr, self->state->hsv, cv::COLOR_BGR2HSV);
        cv::split(self->state->hsv, self->state->hsv_channels.data());
        self->state->hsv_channels[1].convertTo(self->state->hsv_channels[1], CV_8U, sat, 0.0);
        cv::merge(self->state->hsv_channels.data(), 3, self->state->hsv);
        cv::cvtColor(self->state->hsv, bgr, cv::COLOR_HSV2BGR);
    }

    gstcv::from_bgr(bgr, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_tiltshift_class_init(GstCvTiltShiftClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_tiltshift_set_property;
    gobject_class->get_property = gst_cv_tiltshift_get_property;
    gobject_class->finalize = gst_cv_tiltshift_finalize;

    g_object_class_install_property(gobject_class, PROP_CENTER_Y,
                                    g_param_spec_double("center-y", "Focus Center Y",
                                                        "Normalized vertical center of sharp band",
                                                        0.1, 0.9, 0.5, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_BAND,
                                    g_param_spec_double("band", "Sharp Band",
                                                        "Normalized height of sharp focus band",
                                                        0.05, 0.5, 0.18, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_BLUR_SIZE,
                                    g_param_spec_int("blur-size", "Blur Size",
                                                     "Out-of-focus Gaussian blur kernel size", 5,
                                                     45, 21, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SATURATION,
                                    g_param_spec_double("saturation", "Saturation",
                                                        "Miniature color saturation boost", 1.0,
                                                        1.8, 1.25, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV Miniature Tilt-Shift", "Filter/Effect/Video/Optics",
        "Selective horizontal focus band with miniature blur and saturation boost");

    vfilter_class->set_info = gst_cv_tiltshift_set_info;
    vfilter_class->transform_frame_ip = gst_cv_tiltshift_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_tiltshift_debug, "cvtiltshift", 0,
                            "OpenCV miniature tilt-shift filter");
}

static void gst_cv_tiltshift_init(GstCvTiltShift* self) {
    self->center_y = 0.5;
    self->band = 0.18;
    self->blur_size = 21;
    self->saturation = 1.25;
    gstcv::init_state(self->state);
}

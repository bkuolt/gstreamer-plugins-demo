#include "plugins/studio/gstcvnight.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

GST_DEBUG_CATEGORY_STATIC(gst_cv_night_debug);
#define GST_CAT_DEFAULT gst_cv_night_debug

enum {
    PROP_0,
    PROP_GAIN,
    PROP_PHOSPHOR,
    PROP_SCANLINES,
    PROP_NOISE,
};

struct NightState {
    uint32_t rng = 0x12345678U;
    cv::Mat gray_scratch;
    cv::Mat enhanced;
    cv::Mat bgr_out;
    cv::Ptr<cv::CLAHE> clahe;
    double cached_gain = -1.0;
};

struct _GstCvNight {
    GstVideoFilter parent;
    gdouble gain;
    GstCvNightPhosphor phosphor;
    gdouble scanlines;
    gdouble noise;
    NightState* state;
};

G_DEFINE_TYPE(GstCvNight, gst_cv_night, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_night_phosphor_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_NIGHT_GREEN, "Green night-vision phosphor", "green"},
            {GST_CV_NIGHT_AMBER, "Amber phosphor", "amber"},
            {GST_CV_NIGHT_WHITE, "White phosphor", "white"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvNightPhosphor", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_night_set_property(GObject* obj, guint prop_id, const GValue* value,
                                      GParamSpec* pspec) {
    GstCvNight* self = GST_CV_NIGHT(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_GAIN:
        self->gain = g_value_get_double(value);
        break;
    case PROP_PHOSPHOR:
        self->phosphor = static_cast<GstCvNightPhosphor>(g_value_get_enum(value));
        break;
    case PROP_SCANLINES:
        self->scanlines = g_value_get_double(value);
        break;
    case PROP_NOISE:
        self->noise = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_night_get_property(GObject* obj, guint prop_id, GValue* value,
                                      GParamSpec* pspec) {
    GstCvNight* self = GST_CV_NIGHT(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_GAIN:
        g_value_set_double(value, self->gain);
        break;
    case PROP_PHOSPHOR:
        g_value_set_enum(value, self->phosphor);
        break;
    case PROP_SCANLINES:
        g_value_set_double(value, self->scanlines);
        break;
    case PROP_NOISE:
        g_value_set_double(value, self->noise);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_night_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                      GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                      GstVideoInfo* /*out_info*/
) {
    GstCvNight* self = GST_CV_NIGHT(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_night_finalize(GObject* obj) {
    GstCvNight* self = GST_CV_NIGHT(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_night_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_night_transform_frame_ip(GstVideoFilter* filter, GstVideoFrame* frame) {
    GstCvNight* self = GST_CV_NIGHT(filter);

    double gain = 2.5;
    GstCvNightPhosphor phosphor = GST_CV_NIGHT_GREEN;
    double scanlines = 0.25;
    double noise_amp = 8.0;
    {
        gstcv::ObjectLock lock(self);
        gain = self->gain;
        phosphor = self->phosphor;
        scanlines = self->scanlines;
        noise_amp = self->noise;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);

    cv::Mat gray = gstcv::extract_grayscale(frame, self->state->gray_scratch);
    if (gray.empty()) {
        GST_ERROR_OBJECT(self, "Failed to extract grayscale plane");
        return GST_FLOW_ERROR;
    }

    if (!self->state->clahe || std::abs(self->state->cached_gain - gain) > 1e-4) {
        self->state->clahe = cv::createCLAHE(gain, cv::Size(8, 8));
        self->state->cached_gain = gain;
    }
    self->state->clahe->apply(gray, self->state->enhanced);

    float tr = 0.25F;
    float tg = 1.0F;
    float tb = 0.30F;
    if (phosphor == GST_CV_NIGHT_AMBER) {
        tr = 1.0F;
        tg = 0.72F;
        tb = 0.20F;
    } else if (phosphor == GST_CV_NIGHT_WHITE) {
        tr = 0.90F;
        tg = 0.96F;
        tb = 1.0F;
    }

    self->state->bgr_out.create(gray.size(), CV_8UC3);
    uint32_t s = self->state->rng;
    const int n_int = static_cast<int>(noise_amp);

    for (int y = 0; y < gray.rows; ++y) {
        const auto* src_row = self->state->enhanced.ptr<uint8_t>(y);
        auto* dst_row = self->state->bgr_out.ptr<cv::Vec3b>(y);
        const float row_scale = ((y & 1) == 0) ? static_cast<float>(1.0 - scanlines) : 1.0F;
        for (int x = 0; x < gray.cols; ++x) {
            int v = src_row[x];
            if (n_int > 0) {
                s = s * 1664525U + 1013904223U;
                const int delta =
                    static_cast<int>((s >> 16) % static_cast<uint32_t>(2 * n_int + 1)) - n_int;
                v = std::clamp(v + delta, 0, 255);
            }
            const float f = static_cast<float>(v) * row_scale;
            dst_row[x][0] = static_cast<uint8_t>(std::clamp(static_cast<int>(f * tb), 0, 255));
            dst_row[x][1] = static_cast<uint8_t>(std::clamp(static_cast<int>(f * tg), 0, 255));
            dst_row[x][2] = static_cast<uint8_t>(std::clamp(static_cast<int>(f * tr), 0, 255));
        }
    }
    self->state->rng = s;

    gstcv::from_bgr(self->state->bgr_out, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_night_class_init(GstCvNightClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_night_set_property;
    gobject_class->get_property = gst_cv_night_get_property;
    gobject_class->finalize = gst_cv_night_finalize;

    g_object_class_install_property(gobject_class, PROP_GAIN,
                                    g_param_spec_double("gain", "Gain", "CLAHE night-vision gain",
                                                        1.0, 6.0, 2.5, gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_PHOSPHOR,
        g_param_spec_enum("phosphor", "Phosphor", "Night-vision phosphor tint",
                          GST_TYPE_CV_NIGHT_PHOSPHOR, GST_CV_NIGHT_GREEN, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SCANLINES,
                                    g_param_spec_double("scanlines", "Scanlines",
                                                        "Horizontal scanline darkening", 0.0, 0.6,
                                                        0.25, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_NOISE,
                                    g_param_spec_double("noise", "Noise", "Sensor grain amplitude",
                                                        0.0, 30.0, 8.0, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV Night Vision", "Filter/Effect/Video/FX",
        "Night-vision CLAHE boost with phosphor tint, grain noise, and scanlines");

    vfilter_class->set_info = gst_cv_night_set_info;
    vfilter_class->transform_frame_ip = gst_cv_night_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_night_debug, "cvnight", 0, "OpenCV night vision filter");
}

static void gst_cv_night_init(GstCvNight* self) {
    self->gain = 2.5;
    self->phosphor = GST_CV_NIGHT_GREEN;
    self->scanlines = 0.25;
    self->noise = 8.0;
    gstcv::init_state(self->state);
}

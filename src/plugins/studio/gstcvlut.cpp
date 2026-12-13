#include "plugins/studio/gstcvlut.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>

GST_DEBUG_CATEGORY_STATIC(gst_cv_lut_debug);
#define GST_CAT_DEFAULT gst_cv_lut_debug

enum {
    PROP_0,
    PROP_PRESET,
    PROP_STRENGTH,
    PROP_CONTRAST,
    PROP_GAMMA,
};

struct LutState {
    cv::Mat bgr_scratch;
    cv::Mat gray_scratch;
    cv::Mat graded;
    cv::Mat out_scratch;
    cv::Mat lut;
    bool lut_valid = false;
    GstCvLutPreset cached_preset = GST_CV_LUT_TEAL_ORANGE;
    double cached_contrast = -1.0;
    double cached_gamma = -1.0;
};

struct _GstCvLut {
    GstVideoFilter parent;
    GstCvLutPreset preset;
    gdouble strength;
    gdouble contrast;
    gdouble gamma;
    LutState* state;
};

G_DEFINE_TYPE(GstCvLut, gst_cv_lut, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_lut_preset_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_LUT_TEAL_ORANGE, "Teal & Orange cinema grade", "teal-orange"},
            {GST_CV_LUT_NOIR, "High-contrast film noir", "noir"},
            {GST_CV_LUT_MATRIX, "Green Matrix tint", "matrix"},
            {GST_CV_LUT_SUNSET, "Warm golden sunset", "sunset"},
            {GST_CV_LUT_CYBER, "Cyberpunk violet-cyan", "cyber"},
            {GST_CV_LUT_KODAK, "Classic warm Kodak film", "kodak"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvLutPreset", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void build_lut(cv::Mat& lut, GstCvLutPreset preset, double contrast, double gamma) {
    lut.create(1, 256, CV_8UC3);
    auto* row = lut.ptr<cv::Vec3b>(0);
    for (int i = 0; i < 256; ++i) {
        double v = std::pow(i / 255.0, 1.0 / std::max(0.05, gamma));
        v = std::clamp((v - 0.5) * contrast + 0.5, 0.0, 1.0);
        double b = v;
        double g = v;
        double r = v;
        switch (preset) {
        case GST_CV_LUT_TEAL_ORANGE:
            r = std::clamp(std::pow(v, 0.85) * 1.08, 0.0, 1.0);
            g = std::clamp(v * 0.98 + 0.02, 0.0, 1.0);
            b = std::clamp(std::pow(v, 1.20) * 0.92 + 0.08 * (1.0 - v), 0.0, 1.0);
            break;
        case GST_CV_LUT_NOIR: {
            const double s = 1.0 / (1.0 + std::exp(-6.0 * (v - 0.5)));
            r = g = b = s;
            break;
        }
        case GST_CV_LUT_MATRIX:
            r = v * 0.55;
            g = std::clamp(std::pow(v, 0.85) * 1.15, 0.0, 1.0);
            b = v * 0.65;
            break;
        case GST_CV_LUT_SUNSET:
            r = std::clamp(std::pow(v, 0.80) * 1.12, 0.0, 1.0);
            g = std::clamp(std::pow(v, 0.95) * 0.96, 0.0, 1.0);
            b = std::clamp(v * 0.78 + 0.05, 0.0, 1.0);
            break;
        case GST_CV_LUT_CYBER:
            r = std::clamp(v * 0.95 + 0.12 * (1.0 - v), 0.0, 1.0);
            g = std::clamp(v * 0.85, 0.0, 1.0);
            b = std::clamp(std::pow(v, 0.80) * 1.15, 0.0, 1.0);
            break;
        case GST_CV_LUT_KODAK:
        default:
            r = std::clamp(v * 1.06 + 0.02, 0.0, 1.0);
            g = std::clamp(v * 1.02 + 0.01, 0.0, 1.0);
            b = std::clamp(v * 0.92 + 0.03, 0.0, 1.0);
            break;
        }
        row[i] = cv::Vec3b(static_cast<uint8_t>(std::clamp(b * 255.0, 0.0, 255.0)),
                           static_cast<uint8_t>(std::clamp(g * 255.0, 0.0, 255.0)),
                           static_cast<uint8_t>(std::clamp(r * 255.0, 0.0, 255.0)));
    }
}

static void gst_cv_lut_set_property(GObject* obj, guint prop_id, const GValue* value,
                                    GParamSpec* pspec) {
    GstCvLut* self = GST_CV_LUT(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_PRESET:
        self->preset = static_cast<GstCvLutPreset>(g_value_get_enum(value));
        break;
    case PROP_STRENGTH:
        self->strength = g_value_get_double(value);
        break;
    case PROP_CONTRAST:
        self->contrast = g_value_get_double(value);
        break;
    case PROP_GAMMA:
        self->gamma = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_lut_get_property(GObject* obj, guint prop_id, GValue* value, GParamSpec* pspec) {
    GstCvLut* self = GST_CV_LUT(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_PRESET:
        g_value_set_enum(value, self->preset);
        break;
    case PROP_STRENGTH:
        g_value_set_double(value, self->strength);
        break;
    case PROP_CONTRAST:
        g_value_set_double(value, self->contrast);
        break;
    case PROP_GAMMA:
        g_value_set_double(value, self->gamma);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_lut_before_transform(GstBaseTransform* trans, GstBuffer* /*buffer*/) {
    GstCvLut* self = GST_CV_LUT(trans);
    bool noop = false;
    {
        gstcv::ObjectLock lock(self);
        noop = (self->strength <= 0.001);
    }
    gst_base_transform_set_passthrough(trans, noop ? TRUE : FALSE);
}

static gboolean gst_cv_lut_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                    GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                    GstVideoInfo* /*out_info*/
) {
    GstCvLut* self = GST_CV_LUT(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_lut_finalize(GObject* obj) {
    GstCvLut* self = GST_CV_LUT(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_lut_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_lut_transform_frame_ip(GstVideoFilter* filter, GstVideoFrame* frame) {
    GstCvLut* self = GST_CV_LUT(filter);

    GstCvLutPreset preset = GST_CV_LUT_TEAL_ORANGE;
    double strength = 0.85;
    double contrast = 1.0;
    double gamma = 1.0;
    {
        gstcv::ObjectLock lock(self);
        preset = self->preset;
        strength = self->strength;
        contrast = self->contrast;
        gamma = self->gamma;
    }

    if (strength <= 0.001) {
        return GST_FLOW_OK;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);

    if (!self->state->lut_valid || self->state->cached_preset != preset ||
        std::abs(self->state->cached_contrast - contrast) > 1e-4 ||
        std::abs(self->state->cached_gamma - gamma) > 1e-4) {
        build_lut(self->state->lut, preset, contrast, gamma);
        self->state->lut_valid = true;
        self->state->cached_preset = preset;
        self->state->cached_contrast = contrast;
        self->state->cached_gamma = gamma;
    }

    cv::Mat src_for_lut = bgr;
    if (preset == GST_CV_LUT_NOIR) {
        cv::cvtColor(bgr, self->state->gray_scratch, cv::COLOR_BGR2GRAY);
        cv::cvtColor(self->state->gray_scratch, self->state->graded, cv::COLOR_GRAY2BGR);
        src_for_lut = self->state->graded;
    }

    cv::LUT(src_for_lut, self->state->lut, self->state->out_scratch);
    if (strength < 0.999) {
        cv::addWeighted(self->state->out_scratch, strength, bgr, 1.0 - strength, 0.0, bgr);
    } else {
        self->state->out_scratch.copyTo(bgr);
    }

    gstcv::from_bgr(bgr, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_lut_class_init(GstCvLutClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_lut_set_property;
    gobject_class->get_property = gst_cv_lut_get_property;
    gobject_class->finalize = gst_cv_lut_finalize;

    g_object_class_install_property(
        gobject_class, PROP_PRESET,
        g_param_spec_enum("preset", "Preset", "Film color grading LUT preset",
                          GST_TYPE_CV_LUT_PRESET, GST_CV_LUT_TEAL_ORANGE, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_STRENGTH,
                                    g_param_spec_double("strength", "Strength",
                                                        "LUT blend strength", 0.0, 1.0, 0.85,
                                                        gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_CONTRAST,
                                    g_param_spec_double("contrast", "Contrast",
                                                        "Contrast multiplier", 0.5, 2.0, 1.0,
                                                        gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_GAMMA,
                                    g_param_spec_double("gamma", "Gamma", "Gamma curve adjustment",
                                                        0.4, 2.2, 1.0, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Film Color Grading LUT",
                               "Filter/Effect/Video/Optics",
                               "Fast cached 256-entry 1D RGB LUT cinema color grading");

    base_class->before_transform = gst_cv_lut_before_transform;
    vfilter_class->set_info = gst_cv_lut_set_info;
    vfilter_class->transform_frame_ip = gst_cv_lut_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_lut_debug, "cvlut", 0, "OpenCV film color grading LUT");
}

static void gst_cv_lut_init(GstCvLut* self) {
    self->preset = GST_CV_LUT_TEAL_ORANGE;
    self->strength = 0.85;
    self->contrast = 1.0;
    self->gamma = 1.0;
    gstcv::init_state(self->state);
}

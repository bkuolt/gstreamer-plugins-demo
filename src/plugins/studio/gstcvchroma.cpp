#include "plugins/studio/gstcvchroma.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>

GST_DEBUG_CATEGORY_STATIC(gst_cv_chroma_debug);
#define GST_CAT_DEFAULT gst_cv_chroma_debug

enum {
    PROP_0,
    PROP_BG_MODE,
    PROP_HUE,
    PROP_HUE_TOL,
    PROP_SAT_MIN,
    PROP_VAL_MIN,
    PROP_FEATHER,
    PROP_BG_R,
    PROP_BG_G,
    PROP_BG_B,
};

struct ChromaState {
    cv::Mat bgr_scratch;
    cv::Mat hsv;
    cv::Mat mask;
    cv::Mat bg;
};

struct _GstCvChroma {
    GstVideoFilter parent;
    GstCvChromaBgMode bg_mode;
    gint hue;
    gint hue_tol;
    gint sat_min;
    gint val_min;
    gint feather;
    gint bg_r;
    gint bg_g;
    gint bg_b;
    ChromaState* state;
};

G_DEFINE_TYPE(GstCvChroma, gst_cv_chroma, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_chroma_bg_mode_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_CHROMA_BG_BLUR, "Blurred background", "blur"},
            {GST_CV_CHROMA_BG_SOLID, "Solid color background", "solid"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvChromaBgMode", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_chroma_set_property(GObject* obj, guint prop_id, const GValue* value,
                                       GParamSpec* pspec) {
    GstCvChroma* self = GST_CV_CHROMA(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_BG_MODE:
        self->bg_mode = static_cast<GstCvChromaBgMode>(g_value_get_enum(value));
        break;
    case PROP_HUE:
        self->hue = g_value_get_int(value);
        break;
    case PROP_HUE_TOL:
        self->hue_tol = g_value_get_int(value);
        break;
    case PROP_SAT_MIN:
        self->sat_min = g_value_get_int(value);
        break;
    case PROP_VAL_MIN:
        self->val_min = g_value_get_int(value);
        break;
    case PROP_FEATHER:
        self->feather = g_value_get_int(value);
        break;
    case PROP_BG_R:
        self->bg_r = g_value_get_int(value);
        break;
    case PROP_BG_G:
        self->bg_g = g_value_get_int(value);
        break;
    case PROP_BG_B:
        self->bg_b = g_value_get_int(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_chroma_get_property(GObject* obj, guint prop_id, GValue* value,
                                       GParamSpec* pspec) {
    GstCvChroma* self = GST_CV_CHROMA(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_BG_MODE:
        g_value_set_enum(value, self->bg_mode);
        break;
    case PROP_HUE:
        g_value_set_int(value, self->hue);
        break;
    case PROP_HUE_TOL:
        g_value_set_int(value, self->hue_tol);
        break;
    case PROP_SAT_MIN:
        g_value_set_int(value, self->sat_min);
        break;
    case PROP_VAL_MIN:
        g_value_set_int(value, self->val_min);
        break;
    case PROP_FEATHER:
        g_value_set_int(value, self->feather);
        break;
    case PROP_BG_R:
        g_value_set_int(value, self->bg_r);
        break;
    case PROP_BG_G:
        g_value_set_int(value, self->bg_g);
        break;
    case PROP_BG_B:
        g_value_set_int(value, self->bg_b);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_chroma_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                       GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                       GstVideoInfo* /*out_info*/
) {
    GstCvChroma* self = GST_CV_CHROMA(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_chroma_finalize(GObject* obj) {
    GstCvChroma* self = GST_CV_CHROMA(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_chroma_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_chroma_transform_frame_ip(GstVideoFilter* filter,
                                                      GstVideoFrame* frame) {
    GstCvChroma* self = GST_CV_CHROMA(filter);

    GstCvChromaBgMode bg_mode = GST_CV_CHROMA_BG_BLUR;
    int hue = 60;
    int tol = 18;
    int sat_min = 50;
    int val_min = 40;
    int feather = 5;
    int bg_r = 20;
    int bg_g = 30;
    int bg_b = 45;
    {
        gstcv::ObjectLock lock(self);
        bg_mode = self->bg_mode;
        hue = self->hue;
        tol = self->hue_tol;
        sat_min = self->sat_min;
        val_min = self->val_min;
        feather = gstcv::clamp_odd(self->feather, 1);
        bg_r = self->bg_r;
        bg_g = self->bg_g;
        bg_b = self->bg_b;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);

    cv::cvtColor(bgr, self->state->hsv, cv::COLOR_BGR2HSV);
    const int h_lo = std::clamp(hue - tol, 0, 179);
    const int h_hi = std::clamp(hue + tol, 0, 179);
    cv::inRange(self->state->hsv, cv::Scalar(h_lo, sat_min, val_min), cv::Scalar(h_hi, 255, 255),
                self->state->mask);
    cv::erode(self->state->mask, self->state->mask, cv::Mat(), cv::Point(-1, -1), 1);
    cv::dilate(self->state->mask, self->state->mask, cv::Mat(), cv::Point(-1, -1), 2);
    if (feather > 1) {
        cv::GaussianBlur(self->state->mask, self->state->mask, cv::Size(feather, feather), 0.0);
    }

    if (bg_mode == GST_CV_CHROMA_BG_BLUR) {
        cv::GaussianBlur(bgr, self->state->bg, cv::Size(31, 31), 0.0);
    } else {
        self->state->bg.create(bgr.size(), CV_8UC3);
        self->state->bg.setTo(cv::Scalar(bg_b, bg_g, bg_r));
    }

    for (int y = 0; y < bgr.rows; ++y) {
        auto* fg_row = bgr.ptr<cv::Vec3b>(y);
        const auto* bg_row = self->state->bg.ptr<cv::Vec3b>(y);
        const auto* m_row = self->state->mask.ptr<uint8_t>(y);
        for (int x = 0; x < bgr.cols; ++x) {
            const int a = m_row[x];
            if (a == 0) {
                continue;
            }
            const int inv = 255 - a;
            for (int c = 0; c < 3; ++c) {
                fg_row[x][c] = static_cast<uint8_t>((bg_row[x][c] * a + fg_row[x][c] * inv) / 255);
            }
        }
    }

    gstcv::from_bgr(bgr, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_chroma_class_init(GstCvChromaClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_chroma_set_property;
    gobject_class->get_property = gst_cv_chroma_get_property;
    gobject_class->finalize = gst_cv_chroma_finalize;

    g_object_class_install_property(
        gobject_class, PROP_BG_MODE,
        g_param_spec_enum("bg-mode", "Background Mode", "Chroma key replacement background",
                          GST_TYPE_CV_CHROMA_BG_MODE, GST_CV_CHROMA_BG_BLUR,
                          gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_HUE,
                                    g_param_spec_int("hue", "Key Hue",
                                                     "HSV key hue (0..179, green ~60)", 0, 179, 60,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_HUE_TOL,
                                    g_param_spec_int("hue-tol", "Hue Tolerance",
                                                     "HSV hue tolerance", 5, 60, 18,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SAT_MIN,
                                    g_param_spec_int("sat-min", "Min Saturation",
                                                     "Minimum saturation for key", 0, 255, 50,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_VAL_MIN,
                                    g_param_spec_int("val-min", "Min Value",
                                                     "Minimum brightness value for key", 0, 255, 40,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_FEATHER,
                                    g_param_spec_int("feather", "Edge Feather",
                                                     "Soft matte Gaussian feather size", 1, 21, 5,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_BG_R,
                                    g_param_spec_int("bg-r", "Background Red", "Solid background R",
                                                     0, 255, 20, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_BG_G,
                                    g_param_spec_int("bg-g", "Background Green",
                                                     "Solid background G", 0, 255, 30,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_BG_B,
                                    g_param_spec_int("bg-b", "Background Blue",
                                                     "Solid background B", 0, 255, 45,
                                                     gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV Chroma Key / Virtual Background", "Filter/Effect/Video/Studio",
        "HSV chroma key with soft matte compositing over blurred or solid background");

    vfilter_class->set_info = gst_cv_chroma_set_info;
    vfilter_class->transform_frame_ip = gst_cv_chroma_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_chroma_debug, "cvchroma", 0,
                            "OpenCV chroma key and virtual background");
}

static void gst_cv_chroma_init(GstCvChroma* self) {
    self->bg_mode = GST_CV_CHROMA_BG_BLUR;
    self->hue = 60;
    self->hue_tol = 18;
    self->sat_min = 50;
    self->val_min = 40;
    self->feather = 5;
    self->bg_r = 20;
    self->bg_g = 30;
    self->bg_b = 45;
    gstcv::init_state(self->state);
}

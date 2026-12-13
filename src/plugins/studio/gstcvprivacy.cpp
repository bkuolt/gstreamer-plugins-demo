#include "plugins/studio/gstcvprivacy.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/cv_meta.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>

GST_DEBUG_CATEGORY_STATIC(gst_cv_privacy_debug);
#define GST_CAT_DEFAULT gst_cv_privacy_debug

enum {
    PROP_0,
    PROP_MODE,
    PROP_BLUR_STRENGTH,
    PROP_PADDING,
    PROP_FALLBACK_FULL,
};

struct PrivacyState {
    cv::Mat bgr_scratch;
    cv::Mat blurred;
};

struct _GstCvPrivacy {
    GstVideoFilter parent;
    GstCvPrivacyMode mode;
    gint blur_strength;
    gint padding;
    gboolean fallback_full;
    PrivacyState* state;
};

G_DEFINE_TYPE(GstCvPrivacy, gst_cv_privacy, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_privacy_mode_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_PRIVACY_MOTION, "Blur motion metadata boxes", "motion"},
            {GST_CV_PRIVACY_FULL, "Blur full frame", "full"},
            {GST_CV_PRIVACY_BORDER, "Blur outer 15% frame border", "border"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvPrivacyMode", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_privacy_set_property(GObject* obj, guint prop_id, const GValue* value,
                                        GParamSpec* pspec) {
    GstCvPrivacy* self = GST_CV_PRIVACY(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        self->mode = static_cast<GstCvPrivacyMode>(g_value_get_enum(value));
        break;
    case PROP_BLUR_STRENGTH:
        self->blur_strength = g_value_get_int(value);
        break;
    case PROP_PADDING:
        self->padding = g_value_get_int(value);
        break;
    case PROP_FALLBACK_FULL:
        self->fallback_full = g_value_get_boolean(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_privacy_get_property(GObject* obj, guint prop_id, GValue* value,
                                        GParamSpec* pspec) {
    GstCvPrivacy* self = GST_CV_PRIVACY(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        g_value_set_enum(value, self->mode);
        break;
    case PROP_BLUR_STRENGTH:
        g_value_set_int(value, self->blur_strength);
        break;
    case PROP_PADDING:
        g_value_set_int(value, self->padding);
        break;
    case PROP_FALLBACK_FULL:
        g_value_set_boolean(value, self->fallback_full);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_privacy_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                        GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                        GstVideoInfo* /*out_info*/
) {
    GstCvPrivacy* self = GST_CV_PRIVACY(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_privacy_finalize(GObject* obj) {
    GstCvPrivacy* self = GST_CV_PRIVACY(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_privacy_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_privacy_transform_frame_ip(GstVideoFilter* filter,
                                                       GstVideoFrame* frame) {
    GstCvPrivacy* self = GST_CV_PRIVACY(filter);

    GstCvPrivacyMode mode = GST_CV_PRIVACY_MOTION;
    int k = 35;
    int pad = 16;
    gboolean fallback_full = FALSE;
    {
        gstcv::ObjectLock lock(self);
        mode = self->mode;
        k = gstcv::clamp_odd(self->blur_strength, 3);
        pad = self->padding;
        fallback_full = self->fallback_full;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);
    const cv::Rect bounds(0, 0, bgr.cols, bgr.rows);

    if (mode == GST_CV_PRIVACY_FULL) {
        cv::GaussianBlur(bgr, bgr, cv::Size(k, k), 0.0);
    } else if (mode == GST_CV_PRIVACY_BORDER) {
        cv::GaussianBlur(bgr, self->state->blurred, cv::Size(k, k), 0.0);
        const int bx = static_cast<int>(bgr.cols * 0.15);
        const int by = static_cast<int>(bgr.rows * 0.15);
        cv::Rect inner(bx, by, std::max(1, bgr.cols - 2 * bx), std::max(1, bgr.rows - 2 * by));
        inner &= bounds;
        bgr(inner).copyTo(self->state->blurred(inner));
        self->state->blurred.copyTo(bgr);
    } else {
        const GstCvAnalysisMeta* meta = gst_buffer_get_cv_analysis_meta(frame->buffer);
        if (meta && meta->has_motion_boxes && meta->num_boxes > 0) {
            const guint count = std::min<guint>(meta->num_boxes, GST_CV_MAX_BOXES);
            for (guint i = 0; i < count; ++i) {
                const GstCvBox& b = meta->boxes[i];
                cv::Rect r(b.x - pad, b.y - pad, b.width + 2 * pad, b.height + 2 * pad);
                r &= bounds;
                if (r.width > 0 && r.height > 0) {
                    cv::Mat roi = bgr(r);
                    cv::GaussianBlur(roi, roi, cv::Size(k, k), 0.0);
                }
            }
        } else if (fallback_full) {
            cv::GaussianBlur(bgr, bgr, cv::Size(k, k), 0.0);
        }
    }

    gstcv::from_bgr(bgr, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_privacy_class_init(GstCvPrivacyClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_privacy_set_property;
    gobject_class->get_property = gst_cv_privacy_get_property;
    gobject_class->finalize = gst_cv_privacy_finalize;

    g_object_class_install_property(
        gobject_class, PROP_MODE,
        g_param_spec_enum("mode", "Mode", "Privacy blur region mode", GST_TYPE_CV_PRIVACY_MODE,
                          GST_CV_PRIVACY_MOTION, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_BLUR_STRENGTH,
                                    g_param_spec_int("blur-strength", "Blur Strength",
                                                     "Gaussian blur kernel size", 3, 99, 35,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_PADDING,
                                    g_param_spec_int("padding", "Padding",
                                                     "Extra pixel padding around motion boxes", 0,
                                                     60, 16, gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_FALLBACK_FULL,
        g_param_spec_boolean("fallback-full", "Fallback Full",
                             "Blur full frame when no motion boxes are present", FALSE,
                             gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Privacy Blur Shield",
                               "Filter/Effect/Video/Studio",
                               "Blurs motion ROIs, frame borders, or full frame for privacy");

    vfilter_class->set_info = gst_cv_privacy_set_info;
    vfilter_class->transform_frame_ip = gst_cv_privacy_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_privacy_debug, "cvprivacy", 0, "OpenCV privacy blur shield");
}

static void gst_cv_privacy_init(GstCvPrivacy* self) {
    self->mode = GST_CV_PRIVACY_MOTION;
    self->blur_strength = 35;
    self->padding = 16;
    self->fallback_full = FALSE;
    gstcv::init_state(self->state);
}

#include "plugins/studio/gstcvscope.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>

GST_DEBUG_CATEGORY_STATIC(gst_cv_scope_debug);
#define GST_CAT_DEFAULT gst_cv_scope_debug

enum {
    PROP_0,
    PROP_MODE,
    PROP_OPACITY,
    PROP_FULL_SCREEN,
};

struct ScopeState {
    cv::Mat bgr_scratch;
    cv::Mat canvas;
};

struct _GstCvScope {
    GstVideoFilter parent;
    GstCvScopeMode mode;
    gdouble opacity;
    gboolean full_screen;
    ScopeState* state;
};

G_DEFINE_TYPE(GstCvScope, gst_cv_scope, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_scope_mode_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_SCOPE_WAVEFORM, "Luminance waveform", "waveform"},
            {GST_CV_SCOPE_PARADE, "RGB parade", "parade"},
            {GST_CV_SCOPE_BOTH, "Waveform and RGB parade", "both"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvScopeMode", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_scope_set_property(GObject* obj, guint prop_id, const GValue* value,
                                      GParamSpec* pspec) {
    GstCvScope* self = GST_CV_SCOPE(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        self->mode = static_cast<GstCvScopeMode>(g_value_get_enum(value));
        break;
    case PROP_OPACITY:
        self->opacity = g_value_get_double(value);
        break;
    case PROP_FULL_SCREEN:
        self->full_screen = g_value_get_boolean(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_scope_get_property(GObject* obj, guint prop_id, GValue* value,
                                      GParamSpec* pspec) {
    GstCvScope* self = GST_CV_SCOPE(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        g_value_set_enum(value, self->mode);
        break;
    case PROP_OPACITY:
        g_value_set_double(value, self->opacity);
        break;
    case PROP_FULL_SCREEN:
        g_value_set_boolean(value, self->full_screen);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_scope_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                      GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                      GstVideoInfo* /*out_info*/
) {
    GstCvScope* self = GST_CV_SCOPE(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_scope_finalize(GObject* obj) {
    GstCvScope* self = GST_CV_SCOPE(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_scope_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_scope_transform_frame_ip(GstVideoFilter* filter, GstVideoFrame* frame) {
    GstCvScope* self = GST_CV_SCOPE(filter);

    GstCvScopeMode mode = GST_CV_SCOPE_BOTH;
    double opacity = 0.75;
    gboolean full_screen = FALSE;
    {
        gstcv::ObjectLock lock(self);
        mode = self->mode;
        opacity = self->opacity;
        full_screen = self->full_screen;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    if (!full_screen && (img.cols < 200 || img.rows < 120)) {
        return GST_FLOW_OK;
    }

    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);

    cv::Rect box = full_screen ? cv::Rect(0, 0, bgr.cols, bgr.rows)
                               : cv::Rect(8, bgr.rows - 108, std::min(300, bgr.cols - 16), 100);
    box &= cv::Rect(0, 0, bgr.cols, bgr.rows);
    if (box.width < 24 || box.height < 24) {
        return GST_FLOW_OK;
    }

    self->state->canvas.create(box.size(), CV_8UC3);
    self->state->canvas.setTo(cv::Scalar(10, 14, 18));

    // Graticule lines at 25%, 50%, 75%
    for (int g = 1; g <= 3; ++g) {
        const int gy = (box.height * g) / 4;
        cv::line(self->state->canvas, {0, gy}, {box.width - 1, gy}, cv::Scalar(36, 44, 52), 1);
    }

    const int step_y = std::max(1, bgr.rows / 64);
    const int step_x = std::max(1, bgr.cols / std::max(1, box.width));

    auto plot_dot = [&](int sx, int val, const cv::Vec3b& col) {
        const int px = std::clamp(sx, 0, box.width - 1);
        const int py =
            std::clamp(box.height - 1 - (val * (box.height - 1)) / 255, 0, box.height - 1);
        auto& dst = self->state->canvas.at<cv::Vec3b>(py, px);
        dst[0] = static_cast<uint8_t>(std::min(255, dst[0] + col[0]));
        dst[1] = static_cast<uint8_t>(std::min(255, dst[1] + col[1]));
        dst[2] = static_cast<uint8_t>(std::min(255, dst[2] + col[2]));
    };

    const bool draw_wave = (mode == GST_CV_SCOPE_WAVEFORM || mode == GST_CV_SCOPE_BOTH);
    const bool draw_parade = (mode == GST_CV_SCOPE_PARADE || mode == GST_CV_SCOPE_BOTH);
    const int wave_w = (draw_wave && draw_parade) ? (box.width / 2 - 2) : box.width;
    const int parade_x0 = (draw_wave && draw_parade) ? (box.width / 2 + 2) : 0;
    const int parade_w = std::max(3, box.width - parade_x0);
    const int seg_w = std::max(1, parade_w / 3);

    for (int y = 0; y < bgr.rows; y += step_y) {
        const auto* row = bgr.ptr<cv::Vec3b>(y);
        for (int x = 0; x < bgr.cols; x += step_x) {
            const cv::Vec3b px = row[x];
            if (draw_wave) {
                const int luma = static_cast<int>(0.114 * px[0] + 0.587 * px[1] + 0.299 * px[2]);
                const int sx = (x * wave_w) / std::max(1, bgr.cols);
                plot_dot(sx, luma, cv::Vec3b(45, 90, 55));
            }
            if (draw_parade) {
                const int rel = (x * seg_w) / std::max(1, bgr.cols);
                plot_dot(parade_x0 + rel, px[2], cv::Vec3b(15, 20, 95));
                plot_dot(parade_x0 + seg_w + rel, px[1], cv::Vec3b(20, 95, 20));
                plot_dot(parade_x0 + 2 * seg_w + rel, px[0], cv::Vec3b(95, 35, 15));
            }
        }
    }

    cv::rectangle(self->state->canvas, cv::Rect(0, 0, box.width, box.height),
                  cv::Scalar(70, 85, 105), 1);

    cv::Mat roi = bgr(box);
    if (full_screen) {
        self->state->canvas.copyTo(roi);
    } else {
        cv::addWeighted(self->state->canvas, opacity, roi, 1.0 - opacity, 0.0, roi);
    }

    gstcv::from_bgr(bgr, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_scope_class_init(GstCvScopeClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_scope_set_property;
    gobject_class->get_property = gst_cv_scope_get_property;
    gobject_class->finalize = gst_cv_scope_finalize;

    g_object_class_install_property(
        gobject_class, PROP_MODE,
        g_param_spec_enum("mode", "Mode", "Broadcast scope display mode", GST_TYPE_CV_SCOPE_MODE,
                          GST_CV_SCOPE_BOTH, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_OPACITY,
                                    g_param_spec_double("opacity", "Opacity",
                                                        "Scope overlay background opacity", 0.2,
                                                        1.0, 0.75, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_FULL_SCREEN,
                                    g_param_spec_boolean("full-screen", "Full Screen",
                                                         "Render scope across the entire frame",
                                                         FALSE, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Broadcast Waveform & RGB Parade",
                               "Filter/Effect/Video/Telemetry",
                               "Live luminance waveform and RGB parade broadcast video scopes");

    vfilter_class->set_info = gst_cv_scope_set_info;
    vfilter_class->transform_frame_ip = gst_cv_scope_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_scope_debug, "cvscope", 0, "OpenCV broadcast waveform scopes");
}

static void gst_cv_scope_init(GstCvScope* self) {
    self->mode = GST_CV_SCOPE_BOTH;
    self->opacity = 0.75;
    self->full_screen = FALSE;
    gstcv::init_state(self->state);
}

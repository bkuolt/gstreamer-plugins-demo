#include "plugins/studio/gstcvkaleido.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>

GST_DEBUG_CATEGORY_STATIC(gst_cv_kaleido_debug);
#define GST_CAT_DEFAULT gst_cv_kaleido_debug

enum {
    PROP_0,
    PROP_MODE,
    PROP_SECTORS,
};

struct KaleidoState {
    cv::Mat copy;
    cv::Mat flip_scratch;
    cv::Mat map_x;
    cv::Mat map_y;
    int cached_w = 0;
    int cached_h = 0;
    int cached_sectors = 0;
};

struct _GstCvKaleido {
    GstVideoFilter parent;
    GstCvKaleidoMode mode;
    gint sectors;
    KaleidoState* state;
};

G_DEFINE_TYPE(GstCvKaleido, gst_cv_kaleido, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_kaleido_mode_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_KALEIDO_MIRROR_H, "Horizontal mirror", "mirror-h"},
            {GST_CV_KALEIDO_MIRROR_V, "Vertical mirror", "mirror-v"},
            {GST_CV_KALEIDO_QUAD, "Quad 4-way mirror", "quad"},
            {GST_CV_KALEIDO_SECTORS, "Radial kaleidoscope", "kaleido-6"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvKaleidoMode", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_kaleido_set_property(GObject* obj, guint prop_id, const GValue* value,
                                        GParamSpec* pspec) {
    GstCvKaleido* self = GST_CV_KALEIDO(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        self->mode = static_cast<GstCvKaleidoMode>(g_value_get_enum(value));
        break;
    case PROP_SECTORS:
        self->sectors = g_value_get_int(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_kaleido_get_property(GObject* obj, guint prop_id, GValue* value,
                                        GParamSpec* pspec) {
    GstCvKaleido* self = GST_CV_KALEIDO(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        g_value_set_enum(value, self->mode);
        break;
    case PROP_SECTORS:
        g_value_set_int(value, self->sectors);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_kaleido_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                        GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                        GstVideoInfo* /*out_info*/
) {
    GstCvKaleido* self = GST_CV_KALEIDO(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_kaleido_finalize(GObject* obj) {
    GstCvKaleido* self = GST_CV_KALEIDO(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_kaleido_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_kaleido_transform_frame_ip(GstVideoFilter* filter,
                                                       GstVideoFrame* frame) {
    GstCvKaleido* self = GST_CV_KALEIDO(filter);

    GstCvKaleidoMode mode = GST_CV_KALEIDO_SECTORS;
    int sectors = 6;
    {
        gstcv::ObjectLock lock(self);
        mode = self->mode;
        sectors = std::clamp(self->sectors, 4, 12);
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    if (img.cols < 4 || img.rows < 4) {
        return GST_FLOW_OK;
    }

    const int half_w = img.cols / 2;
    const int half_h = img.rows / 2;

    if (mode == GST_CV_KALEIDO_MIRROR_H) {
        const cv::Mat left = img(cv::Rect(0, 0, half_w, img.rows));
        cv::flip(left, self->state->flip_scratch, 1);
        self->state->flip_scratch.copyTo(img(cv::Rect(img.cols - half_w, 0, half_w, img.rows)));
    } else if (mode == GST_CV_KALEIDO_MIRROR_V) {
        const cv::Mat top = img(cv::Rect(0, 0, img.cols, half_h));
        cv::flip(top, self->state->flip_scratch, 0);
        self->state->flip_scratch.copyTo(img(cv::Rect(0, img.rows - half_h, img.cols, half_h)));
    } else if (mode == GST_CV_KALEIDO_QUAD) {
        const cv::Mat left = img(cv::Rect(0, 0, half_w, img.rows));
        cv::flip(left, self->state->flip_scratch, 1);
        self->state->flip_scratch.copyTo(img(cv::Rect(img.cols - half_w, 0, half_w, img.rows)));

        const cv::Mat top = img(cv::Rect(0, 0, img.cols, half_h));
        cv::flip(top, self->state->flip_scratch, 0);
        self->state->flip_scratch.copyTo(img(cv::Rect(0, img.rows - half_h, img.cols, half_h)));
    } else {
        if (self->state->cached_w != img.cols || self->state->cached_h != img.rows ||
            self->state->cached_sectors != sectors) {
            self->state->map_x.create(img.rows, img.cols, CV_32FC1);
            self->state->map_y.create(img.rows, img.cols, CV_32FC1);
            const float cx = img.cols * 0.5F;
            const float cy = img.rows * 0.5F;
            constexpr float kTwoPi = 6.28318530718F;
            const float sector_angle = kTwoPi / static_cast<float>(sectors);
            for (int y = 0; y < img.rows; ++y) {
                auto* mx = self->state->map_x.ptr<float>(y);
                auto* my = self->state->map_y.ptr<float>(y);
                const float dy = static_cast<float>(y) - cy;
                for (int x = 0; x < img.cols; ++x) {
                    const float dx = static_cast<float>(x) - cx;
                    const float r = std::hypot(dx, dy);
                    float theta = std::atan2(dy, dx);
                    if (theta < 0.0F) {
                        theta += kTwoPi;
                    }
                    const int seg = static_cast<int>(theta / sector_angle);
                    float local = theta - static_cast<float>(seg) * sector_angle;
                    if ((seg & 1) != 0) {
                        local = sector_angle - local;
                    }
                    mx[x] = std::clamp(cx + r * std::cos(local), 0.0F,
                                       static_cast<float>(img.cols - 1));
                    my[x] = std::clamp(cy + r * std::sin(local), 0.0F,
                                       static_cast<float>(img.rows - 1));
                }
            }
            self->state->cached_w = img.cols;
            self->state->cached_h = img.rows;
            self->state->cached_sectors = sectors;
        }
        img.copyTo(self->state->copy);
        cv::remap(self->state->copy, img, self->state->map_x, self->state->map_y, cv::INTER_LINEAR);
    }

    return GST_FLOW_OK;
}

static void gst_cv_kaleido_class_init(GstCvKaleidoClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_kaleido_set_property;
    gobject_class->get_property = gst_cv_kaleido_get_property;
    gobject_class->finalize = gst_cv_kaleido_finalize;

    g_object_class_install_property(
        gobject_class, PROP_MODE,
        g_param_spec_enum("mode", "Mode", "Mirror or radial kaleidoscope mode",
                          GST_TYPE_CV_KALEIDO_MODE, GST_CV_KALEIDO_SECTORS, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SECTORS,
                                    g_param_spec_int("sectors", "Sectors",
                                                     "Number of radial kaleidoscope sectors", 4, 12,
                                                     6, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Kaleidoscope & Mirror",
                               "Filter/Effect/Video/FX",
                               "Horizontal, vertical, quad mirror, and radial sector kaleidoscope");

    vfilter_class->set_info = gst_cv_kaleido_set_info;
    vfilter_class->transform_frame_ip = gst_cv_kaleido_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_kaleido_debug, "cvkaleido", 0,
                            "OpenCV kaleidoscope and mirror filter");
}

static void gst_cv_kaleido_init(GstCvKaleido* self) {
    self->mode = GST_CV_KALEIDO_SECTORS;
    self->sectors = 6;
    gstcv::init_state(self->state);
}

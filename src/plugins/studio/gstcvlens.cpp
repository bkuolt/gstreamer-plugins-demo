#include "plugins/studio/gstcvlens.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>

GST_DEBUG_CATEGORY_STATIC(gst_cv_lens_debug);
#define GST_CAT_DEFAULT gst_cv_lens_debug

enum {
    PROP_0,
    PROP_K1,
    PROP_K2,
    PROP_ZOOM,
};

struct LensState {
    cv::Mat copy;
    cv::Mat map_x;
    cv::Mat map_y;
    int cached_w = 0;
    int cached_h = 0;
    double cached_k1 = 0.0;
    double cached_k2 = 0.0;
    double cached_zoom = 0.0;
};

struct _GstCvLens {
    GstVideoFilter parent;
    gdouble k1;
    gdouble k2;
    gdouble zoom;
    LensState* state;
};

G_DEFINE_TYPE(GstCvLens, gst_cv_lens, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

static void gst_cv_lens_set_property(GObject* obj, guint prop_id, const GValue* value,
                                     GParamSpec* pspec) {
    GstCvLens* self = GST_CV_LENS(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_K1:
        self->k1 = g_value_get_double(value);
        break;
    case PROP_K2:
        self->k2 = g_value_get_double(value);
        break;
    case PROP_ZOOM:
        self->zoom = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_lens_get_property(GObject* obj, guint prop_id, GValue* value,
                                     GParamSpec* pspec) {
    GstCvLens* self = GST_CV_LENS(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_K1:
        g_value_set_double(value, self->k1);
        break;
    case PROP_K2:
        g_value_set_double(value, self->k2);
        break;
    case PROP_ZOOM:
        g_value_set_double(value, self->zoom);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_lens_before_transform(GstBaseTransform* trans, GstBuffer* /*buffer*/) {
    GstCvLens* self = GST_CV_LENS(trans);
    bool noop = false;
    {
        gstcv::ObjectLock lock(self);
        noop = (std::abs(self->k1) < 1e-5 && std::abs(self->k2) < 1e-5 &&
                std::abs(self->zoom - 1.0) < 1e-5);
    }
    gst_base_transform_set_passthrough(trans, noop ? TRUE : FALSE);
}

static gboolean gst_cv_lens_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                     GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                     GstVideoInfo* /*out_info*/
) {
    GstCvLens* self = GST_CV_LENS(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_lens_finalize(GObject* obj) {
    GstCvLens* self = GST_CV_LENS(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_lens_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_lens_transform_frame_ip(GstVideoFilter* filter, GstVideoFrame* frame) {
    GstCvLens* self = GST_CV_LENS(filter);

    double k1 = -0.35;
    double k2 = 0.0;
    double zoom = 1.0;
    {
        gstcv::ObjectLock lock(self);
        k1 = self->k1;
        k2 = self->k2;
        zoom = std::clamp(self->zoom, 0.5, 2.0);
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }

    if (self->state->cached_w != img.cols || self->state->cached_h != img.rows ||
        std::abs(self->state->cached_k1 - k1) > 1e-5 ||
        std::abs(self->state->cached_k2 - k2) > 1e-5 ||
        std::abs(self->state->cached_zoom - zoom) > 1e-5) {
        self->state->map_x.create(img.rows, img.cols, CV_32FC1);
        self->state->map_y.create(img.rows, img.cols, CV_32FC1);
        const float cx = img.cols * 0.5F;
        const float cy = img.rows * 0.5F;
        const float inv_r = 1.0F / std::max(1.0F, std::hypot(cx, cy));
        const auto inv_zoom = static_cast<float>(1.0 / zoom);
        for (int y = 0; y < img.rows; ++y) {
            auto* mx = self->state->map_x.ptr<float>(y);
            auto* my = self->state->map_y.ptr<float>(y);
            const float dy = static_cast<float>(y) - cy;
            const float ny = dy * inv_r * inv_zoom;
            for (int x = 0; x < img.cols; ++x) {
                const float dx = static_cast<float>(x) - cx;
                const float nx = dx * inv_r * inv_zoom;
                const float r2 = nx * nx + ny * ny;
                const auto factor = static_cast<float>(1.0 + k1 * r2 + k2 * r2 * r2);
                mx[x] = cx + dx * inv_zoom * factor;
                my[x] = cy + dy * inv_zoom * factor;
            }
        }
        self->state->cached_w = img.cols;
        self->state->cached_h = img.rows;
        self->state->cached_k1 = k1;
        self->state->cached_k2 = k2;
        self->state->cached_zoom = zoom;
    }

    img.copyTo(self->state->copy);
    cv::remap(self->state->copy, img, self->state->map_x, self->state->map_y, cv::INTER_LINEAR,
              cv::BORDER_CONSTANT, cv::Scalar(0, 0, 0, 255));
    return GST_FLOW_OK;
}

static void gst_cv_lens_class_init(GstCvLensClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_lens_set_property;
    gobject_class->get_property = gst_cv_lens_get_property;
    gobject_class->finalize = gst_cv_lens_finalize;

    g_object_class_install_property(
        gobject_class, PROP_K1,
        g_param_spec_double("k1", "Radial k1", "Primary barrel/pincushion distortion coefficient",
                            -0.8, 0.8, -0.35, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_K2,
                                    g_param_spec_double("k2", "Radial k2",
                                                        "Secondary radial distortion coefficient",
                                                        -0.5, 0.5, 0.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_ZOOM,
                                    g_param_spec_double("zoom", "Zoom",
                                                        "Optical scale compensation", 0.5, 2.0, 1.0,
                                                        gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Fisheye & Lens Distortion",
                               "Filter/Effect/Video/Optics",
                               "Cached radial barrel/pincushion/fisheye lens remap");

    base_class->before_transform = gst_cv_lens_before_transform;
    vfilter_class->set_info = gst_cv_lens_set_info;
    vfilter_class->transform_frame_ip = gst_cv_lens_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_lens_debug, "cvlens", 0, "OpenCV radial lens distortion filter");
}

static void gst_cv_lens_init(GstCvLens* self) {
    self->k1 = -0.35;
    self->k2 = 0.0;
    self->zoom = 1.0;
    gstcv::init_state(self->state);
}

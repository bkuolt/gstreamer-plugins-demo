#include "plugins/studio/gstcvrelight.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <cmath>

GST_DEBUG_CATEGORY_STATIC(gst_cv_relight_debug);
#define GST_CAT_DEFAULT gst_cv_relight_debug

enum {
    PROP_0,
    PROP_CLIP_LIMIT,
    PROP_TILE_SIZE,
    PROP_WARMTH,
    PROP_VIGNETTE,
};

struct RelightState {
    cv::Mat bgr_scratch;
    cv::Mat lab;
    std::array<cv::Mat, 3> lab_channels;
    cv::Mat f32_scratch;
    cv::Mat vignette_mask;
    cv::Ptr<cv::CLAHE> clahe;
    double cached_clip = -1.0;
    int cached_tile = -1;
    int cached_w = 0;
    int cached_h = 0;
    double cached_vignette = -1.0;
};

struct _GstCvRelight {
    GstVideoFilter parent;
    gdouble clip_limit;
    gint tile_size;
    gdouble warmth;
    gdouble vignette;
    RelightState* state;
};

G_DEFINE_TYPE(GstCvRelight, gst_cv_relight, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

static void gst_cv_relight_set_property(GObject* obj, guint prop_id, const GValue* value,
                                        GParamSpec* pspec) {
    GstCvRelight* self = GST_CV_RELIGHT(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_CLIP_LIMIT:
        self->clip_limit = g_value_get_double(value);
        break;
    case PROP_TILE_SIZE:
        self->tile_size = g_value_get_int(value);
        break;
    case PROP_WARMTH:
        self->warmth = g_value_get_double(value);
        break;
    case PROP_VIGNETTE:
        self->vignette = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_relight_get_property(GObject* obj, guint prop_id, GValue* value,
                                        GParamSpec* pspec) {
    GstCvRelight* self = GST_CV_RELIGHT(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_CLIP_LIMIT:
        g_value_set_double(value, self->clip_limit);
        break;
    case PROP_TILE_SIZE:
        g_value_set_int(value, self->tile_size);
        break;
    case PROP_WARMTH:
        g_value_set_double(value, self->warmth);
        break;
    case PROP_VIGNETTE:
        g_value_set_double(value, self->vignette);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_relight_before_transform(GstBaseTransform* trans, GstBuffer* /*buffer*/) {
    GstCvRelight* self = GST_CV_RELIGHT(trans);
    bool noop = false;
    {
        gstcv::ObjectLock lock(self);
        noop =
            (self->clip_limit <= 0.501 && std::abs(self->warmth) <= 0.1 && self->vignette <= 0.001);
    }
    gst_base_transform_set_passthrough(trans, noop ? TRUE : FALSE);
}

static gboolean gst_cv_relight_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                        GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                        GstVideoInfo* /*out_info*/
) {
    GstCvRelight* self = GST_CV_RELIGHT(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_relight_finalize(GObject* obj) {
    GstCvRelight* self = GST_CV_RELIGHT(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_relight_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_relight_transform_frame_ip(GstVideoFilter* filter,
                                                       GstVideoFrame* frame) {
    GstCvRelight* self = GST_CV_RELIGHT(filter);

    double clip_limit = 2.2;
    int tile = 8;
    double warmth = 4.0;
    double vignette = 0.25;
    {
        gstcv::ObjectLock lock(self);
        clip_limit = self->clip_limit;
        tile = self->tile_size;
        warmth = self->warmth;
        vignette = self->vignette;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);

    cv::cvtColor(bgr, self->state->lab, cv::COLOR_BGR2Lab);
    cv::split(self->state->lab, self->state->lab_channels.data());

    if (!self->state->clahe || std::abs(self->state->cached_clip - clip_limit) > 1e-4 ||
        self->state->cached_tile != tile) {
        self->state->clahe = cv::createCLAHE(clip_limit, cv::Size(tile, tile));
        self->state->cached_clip = clip_limit;
        self->state->cached_tile = tile;
    }
    self->state->clahe->apply(self->state->lab_channels[0], self->state->lab_channels[0]);

    if (std::abs(warmth) > 0.1) {
        self->state->lab_channels[1].convertTo(self->state->lab_channels[1], CV_8U, 1.0,
                                               warmth * 0.25);
        self->state->lab_channels[2].convertTo(self->state->lab_channels[2], CV_8U, 1.0,
                                               warmth * 0.5);
    }

    cv::merge(self->state->lab_channels.data(), 3, self->state->lab);
    cv::cvtColor(self->state->lab, bgr, cv::COLOR_Lab2BGR);

    if (vignette > 0.001) {
        if (self->state->cached_w != bgr.cols || self->state->cached_h != bgr.rows ||
            std::abs(self->state->cached_vignette - vignette) > 1e-4) {
            self->state->vignette_mask.create(bgr.rows, bgr.cols, CV_32FC3);
            const float cx = bgr.cols * 0.5F;
            const float cy = bgr.rows * 0.5F;
            const float inv_r2 = 1.0F / std::max(1.0F, cx * cx + cy * cy);
            for (int y = 0; y < bgr.rows; ++y) {
                auto* row = self->state->vignette_mask.ptr<cv::Vec3f>(y);
                const float dy = static_cast<float>(y) - cy;
                for (int x = 0; x < bgr.cols; ++x) {
                    const float dx = static_cast<float>(x) - cx;
                    const float r2 = (dx * dx + dy * dy) * inv_r2;
                    const float w = std::max(0.0F, 1.0F - static_cast<float>(vignette) * r2);
                    row[x] = cv::Vec3f(w, w, w);
                }
            }
            self->state->cached_w = bgr.cols;
            self->state->cached_h = bgr.rows;
            self->state->cached_vignette = vignette;
        }
        bgr.convertTo(self->state->f32_scratch, CV_32FC3);
        cv::multiply(self->state->f32_scratch, self->state->vignette_mask,
                     self->state->f32_scratch);
        self->state->f32_scratch.convertTo(bgr, CV_8UC3);
    }

    gstcv::from_bgr(bgr, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_relight_class_init(GstCvRelightClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_relight_set_property;
    gobject_class->get_property = gst_cv_relight_get_property;
    gobject_class->finalize = gst_cv_relight_finalize;

    g_object_class_install_property(gobject_class, PROP_CLIP_LIMIT,
                                    g_param_spec_double("clip-limit", "Clip Limit",
                                                        "CLAHE contrast clip limit", 0.5, 8.0, 2.2,
                                                        gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_TILE_SIZE,
                                    g_param_spec_int("tile-size", "Tile Size",
                                                     "CLAHE grid tile size", 4, 16, 8,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_WARMTH,
                                    g_param_spec_double("warmth", "Warmth",
                                                        "Color temperature warmth shift", -30.0,
                                                        30.0, 4.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_VIGNETTE,
                                    g_param_spec_double("vignette", "Vignette",
                                                        "Radial corner darkening strength", 0.0,
                                                        0.8, 0.25, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV Studio Relight", "Filter/Effect/Video/Studio",
        "Applies Lab CLAHE key-light enhancement, warmth shift, and studio vignette");

    base_class->before_transform = gst_cv_relight_before_transform;
    vfilter_class->set_info = gst_cv_relight_set_info;
    vfilter_class->transform_frame_ip = gst_cv_relight_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_relight_debug, "cvrelight", 0, "OpenCV studio relight filter");
}

static void gst_cv_relight_init(GstCvRelight* self) {
    self->clip_limit = 2.2;
    self->tile_size = 8;
    self->warmth = 4.0;
    self->vignette = 0.25;
    gstcv::init_state(self->state);
}

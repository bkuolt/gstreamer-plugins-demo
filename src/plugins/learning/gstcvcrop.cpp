#include "plugins/learning/gstcvcrop.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>

GST_DEBUG_CATEGORY_STATIC(gst_cv_crop_debug);
#define GST_CAT_DEFAULT gst_cv_crop_debug

enum {
    PROP_0,
    PROP_MODE,
    PROP_TARGET_ASPECT,
};

struct CropState {
    cv::Mat in_bgr;
    cv::Mat resized;
    cv::Mat out_bgr;
    GstVideoInfo in_info{};
    GstVideoInfo out_info{};
};

struct _GstCvCrop {
    GstVideoFilter parent;
    GstCvCropMode mode;
    GstCvCropAspect target_aspect;
    CropState* state;
};

G_DEFINE_TYPE(GstCvCrop, gst_cv_crop, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_crop_mode_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_CROP_CENTER, "Center crop to target aspect", "center-crop"},
            {GST_CV_CROP_LETTERBOX, "Letterbox/pillarbox with black bars", "letterbox"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvCropMode", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

GType gst_cv_crop_aspect_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_CROP_ASPECT_SOURCE, "Keep source dimensions", "source"},
            {GST_CV_CROP_ASPECT_1_1, "Square 1:1", "1:1"},
            {GST_CV_CROP_ASPECT_4_3, "Standard 4:3", "4:3"},
            {GST_CV_CROP_ASPECT_16_9, "Widescreen 16:9", "16:9"},
            {GST_CV_CROP_ASPECT_9_16, "Vertical 9:16", "9:16"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvCropAspect", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void compute_target_dims(int in_w, int in_h, GstCvCropAspect aspect, int& out_w,
                                int& out_h) noexcept {
    double target_ar = 0.0;
    switch (aspect) {
    case GST_CV_CROP_ASPECT_1_1:
        target_ar = 1.0;
        break;
    case GST_CV_CROP_ASPECT_4_3:
        target_ar = 4.0 / 3.0;
        break;
    case GST_CV_CROP_ASPECT_16_9:
        target_ar = 16.0 / 9.0;
        break;
    case GST_CV_CROP_ASPECT_9_16:
        target_ar = 9.0 / 16.0;
        break;
    case GST_CV_CROP_ASPECT_SOURCE:
    default:
        out_w = std::max(2, in_w);
        out_h = std::max(2, in_h);
        return;
    }

    const double src_ar = static_cast<double>(in_w) / std::max(1.0, static_cast<double>(in_h));
    if (src_ar > target_ar) {
        out_h = in_h;
        out_w = static_cast<int>(std::lround(static_cast<double>(in_h) * target_ar));
    } else {
        out_w = in_w;
        out_h = static_cast<int>(std::lround(static_cast<double>(in_w) / target_ar));
    }
    out_w = std::max(2, out_w & ~1);
    out_h = std::max(2, out_h & ~1);
}

static void gst_cv_crop_set_property(GObject* obj, guint prop_id, const GValue* value,
                                     GParamSpec* pspec) {
    GstCvCrop* self = GST_CV_CROP(obj);
    bool reconfigure = false;
    {
        gstcv::ObjectLock lock(self);
        switch (prop_id) {
        case PROP_MODE:
            self->mode = static_cast<GstCvCropMode>(g_value_get_enum(value));
            reconfigure = true;
            break;
        case PROP_TARGET_ASPECT:
            self->target_aspect = static_cast<GstCvCropAspect>(g_value_get_enum(value));
            reconfigure = true;
            break;
        default:
            G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
            break;
        }
    }
    if (reconfigure) {
        gst_base_transform_reconfigure_src(GST_BASE_TRANSFORM(self));
    }
}

static void gst_cv_crop_get_property(GObject* obj, guint prop_id, GValue* value,
                                     GParamSpec* pspec) {
    GstCvCrop* self = GST_CV_CROP(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        g_value_set_enum(value, self->mode);
        break;
    case PROP_TARGET_ASPECT:
        g_value_set_enum(value, self->target_aspect);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static GstCaps* gst_cv_crop_transform_caps(GstBaseTransform* /*trans*/,
                                           GstPadDirection /*direction*/, GstCaps* caps,
                                           GstCaps* filter) {
    GstCaps* res = gst_caps_copy(caps);
    const guint n = gst_caps_get_size(res);
    for (guint i = 0; i < n; ++i) {
        GstStructure* st = gst_caps_get_structure(res, i);
        gst_structure_remove_fields(st, "width", "height", nullptr);
    }
    if (filter != nullptr) {
        GstCaps* inter = gst_caps_intersect_full(filter, res, GST_CAPS_INTERSECT_FIRST);
        gst_caps_unref(res);
        return inter;
    }
    return res;
}

static GstCaps* gst_cv_crop_fixate_caps(GstBaseTransform* trans, GstPadDirection direction,
                                        GstCaps* caps, GstCaps* othercaps) {
    GstCvCrop* self = GST_CV_CROP(trans);
    if (direction == GST_PAD_SINK) {
        GstCvCropAspect aspect = GST_CV_CROP_ASPECT_1_1;
        {
            gstcv::ObjectLock lock(self);
            aspect = self->target_aspect;
        }
        const GstStructure* in_st = gst_caps_get_structure(caps, 0);
        gint in_w = 0;
        gint in_h = 0;
        if (gst_structure_get_int(in_st, "width", &in_w) &&
            gst_structure_get_int(in_st, "height", &in_h) && in_w > 0 && in_h > 0) {
            int out_w = in_w;
            int out_h = in_h;
            compute_target_dims(in_w, in_h, aspect, out_w, out_h);
            othercaps = gst_caps_make_writable(othercaps);
            GstStructure* out_st = gst_caps_get_structure(othercaps, 0);
            gst_structure_fixate_field_nearest_int(out_st, "width", out_w);
            gst_structure_fixate_field_nearest_int(out_st, "height", out_h);
        }
    }
    return GST_BASE_TRANSFORM_CLASS(gst_cv_crop_parent_class)
        ->fixate_caps(trans, direction, caps, othercaps);
}

static gboolean gst_cv_crop_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                     GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                     GstVideoInfo* out_info) {
    GstCvCrop* self = GST_CV_CROP(filter);
    self->state->in_info = *in_info;
    self->state->out_info = *out_info;
    GST_INFO_OBJECT(self, "Negotiated %dx%d -> %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info), GST_VIDEO_INFO_WIDTH(out_info),
                    GST_VIDEO_INFO_HEIGHT(out_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_crop_before_transform(GstBaseTransform* trans, GstBuffer* /*buffer*/) {
    GstCvCrop* self = GST_CV_CROP(trans);
    const bool same = (GST_VIDEO_INFO_WIDTH(&self->state->in_info) ==
                           GST_VIDEO_INFO_WIDTH(&self->state->out_info) &&
                       GST_VIDEO_INFO_HEIGHT(&self->state->in_info) ==
                           GST_VIDEO_INFO_HEIGHT(&self->state->out_info));
    gst_base_transform_set_passthrough(trans, same ? TRUE : FALSE);
}

static void gst_cv_crop_finalize(GObject* obj) {
    GstCvCrop* self = GST_CV_CROP(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_crop_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_crop_transform_frame(GstVideoFilter* filter, GstVideoFrame* inframe,
                                                 GstVideoFrame* outframe) {
    GstCvCrop* self = GST_CV_CROP(filter);
    GstCvCropMode mode = GST_CV_CROP_CENTER;
    {
        gstcv::ObjectLock lock(self);
        mode = self->mode;
    }

    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(inframe);
    cv::Mat src = gstcv::wrap_plane0(inframe);
    cv::Mat dst = gstcv::wrap_plane0(outframe);
    if (src.empty() || dst.empty()) {
        return GST_FLOW_ERROR;
    }

    if (dst.channels() == 4) {
        dst.setTo(cv::Scalar(0, 0, 0, 255));
    }

    auto& st = *self->state;
    cv::Mat bgr = gstcv::to_bgr(src, fmt, st.in_bgr);
    if (bgr.empty()) {
        return GST_FLOW_ERROR;
    }

    const int ow = dst.cols;
    const int oh = dst.rows;
    const double sx = static_cast<double>(ow) / static_cast<double>(bgr.cols);
    const double sy = static_cast<double>(oh) / static_cast<double>(bgr.rows);

    if (mode == GST_CV_CROP_CENTER) {
        const double scale = std::max(sx, sy);
        const int rw = std::max(ow, static_cast<int>(std::lround(bgr.cols * scale)));
        const int rh = std::max(oh, static_cast<int>(std::lround(bgr.rows * scale)));
        cv::resize(bgr, st.resized, cv::Size(rw, rh), 0.0, 0.0, cv::INTER_LINEAR);
        const int ox = std::max(0, (rw - ow) / 2);
        const int oy = std::max(0, (rh - oh) / 2);
        st.out_bgr = st.resized(cv::Rect(ox, oy, ow, oh));
    } else {
        const double scale = std::min(sx, sy);
        const int rw = std::clamp(static_cast<int>(std::lround(bgr.cols * scale)), 1, ow);
        const int rh = std::clamp(static_cast<int>(std::lround(bgr.rows * scale)), 1, oh);
        cv::resize(bgr, st.resized, cv::Size(rw, rh), 0.0, 0.0, cv::INTER_AREA);
        const int left = (ow - rw) / 2;
        const int right = ow - rw - left;
        const int top = (oh - rh) / 2;
        const int bottom = oh - rh - top;
        cv::copyMakeBorder(st.resized, st.out_bgr, top, bottom, left, right, cv::BORDER_CONSTANT,
                           cv::Scalar(0, 0, 0));
    }

    gstcv::from_bgr(st.out_bgr, dst, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_crop_class_init(GstCvCropClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_crop_set_property;
    gobject_class->get_property = gst_cv_crop_get_property;
    gobject_class->finalize = gst_cv_crop_finalize;

    g_object_class_install_property(
        gobject_class, PROP_MODE,
        g_param_spec_enum("mode", "Mode", "Center crop or letterbox fit mode",
                          GST_TYPE_CV_CROP_MODE, GST_CV_CROP_CENTER, gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_TARGET_ASPECT,
        g_param_spec_enum("target-aspect", "Target Aspect", "Output aspect ratio preset",
                          GST_TYPE_CV_CROP_ASPECT, GST_CV_CROP_ASPECT_1_1, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Aspect Crop & Letterbox",
                               "Filter/Video/Geometry",
                               "Aspect-ratio cropping and letterboxing with caps negotiation");

    base_class->transform_caps = gst_cv_crop_transform_caps;
    base_class->fixate_caps = gst_cv_crop_fixate_caps;
    base_class->before_transform = gst_cv_crop_before_transform;
    vfilter_class->set_info = gst_cv_crop_set_info;
    vfilter_class->transform_frame = gst_cv_crop_transform_frame;

    GST_DEBUG_CATEGORY_INIT(gst_cv_crop_debug, "cvcrop", 0, "OpenCV aspect crop & letterbox");
}

static void gst_cv_crop_init(GstCvCrop* self) {
    self->mode = GST_CV_CROP_CENTER;
    self->target_aspect = GST_CV_CROP_ASPECT_1_1;
    gstcv::init_state(self->state);
}

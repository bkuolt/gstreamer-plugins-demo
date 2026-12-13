#include "plugins/learning/gstcvcropmeta.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_meta.hpp"
#include "common/gst_raii.hpp"

#include <gst/video/video.h>

#include <algorithm>

GST_DEBUG_CATEGORY_STATIC(gst_cv_crop_meta_debug);
#define GST_CAT_DEFAULT gst_cv_crop_meta_debug

enum {
    PROP_0,
    PROP_LEFT,
    PROP_TOP,
    PROP_RIGHT,
    PROP_BOTTOM,
    PROP_AUTO_MOTION_ROI,
    PROP_DOWNSTREAM_SUPPORTED,
};

struct CropMetaState {
    GstVideoInfo info{};
    gboolean downstream_supported = FALSE;
};

struct _GstCvCropMeta {
    GstBaseTransform parent;
    guint left;
    guint top;
    guint right;
    guint bottom;
    gboolean auto_motion_roi;
    CropMetaState* state;
};

G_DEFINE_TYPE(GstCvCropMeta, gst_cv_crop_meta, GST_TYPE_BASE_TRANSFORM)

static GstStaticPadTemplate sink_template = GST_STATIC_PAD_TEMPLATE(
    "sink", GST_PAD_SINK, GST_PAD_ALWAYS,
    GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA, I420, NV12 }")));
static GstStaticPadTemplate src_template = GST_STATIC_PAD_TEMPLATE(
    "src", GST_PAD_SRC, GST_PAD_ALWAYS,
    GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA, I420, NV12 }")));

static void gst_cv_crop_meta_set_property(GObject* obj, guint prop_id, const GValue* value,
                                          GParamSpec* pspec) {
    GstCvCropMeta* self = GST_CV_CROP_META(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_LEFT:
        self->left = g_value_get_uint(value);
        break;
    case PROP_TOP:
        self->top = g_value_get_uint(value);
        break;
    case PROP_RIGHT:
        self->right = g_value_get_uint(value);
        break;
    case PROP_BOTTOM:
        self->bottom = g_value_get_uint(value);
        break;
    case PROP_AUTO_MOTION_ROI:
        self->auto_motion_roi = g_value_get_boolean(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_crop_meta_get_property(GObject* obj, guint prop_id, GValue* value,
                                          GParamSpec* pspec) {
    GstCvCropMeta* self = GST_CV_CROP_META(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_LEFT:
        g_value_set_uint(value, self->left);
        break;
    case PROP_TOP:
        g_value_set_uint(value, self->top);
        break;
    case PROP_RIGHT:
        g_value_set_uint(value, self->right);
        break;
    case PROP_BOTTOM:
        g_value_set_uint(value, self->bottom);
        break;
    case PROP_AUTO_MOTION_ROI:
        g_value_set_boolean(value, self->auto_motion_roi);
        break;
    case PROP_DOWNSTREAM_SUPPORTED:
        g_value_set_boolean(value, self->state->downstream_supported);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_crop_meta_set_caps(GstBaseTransform* trans, GstCaps* incaps,
                                          GstCaps* /*outcaps*/) {
    GstCvCropMeta* self = GST_CV_CROP_META(trans);
    if (!gst_video_info_from_caps(&self->state->info, incaps)) {
        GST_ERROR_OBJECT(self, "Failed to parse video info from caps");
        return FALSE;
    }
    return TRUE;
}

static gboolean gst_cv_crop_meta_decide_allocation(GstBaseTransform* trans, GstQuery* query) {
    GstCvCropMeta* self = GST_CV_CROP_META(trans);
    const gboolean has_crop =
        gst_query_find_allocation_meta(query, GST_VIDEO_CROP_META_API_TYPE, nullptr);
    {
        gstcv::ObjectLock lock(self);
        self->state->downstream_supported = has_crop;
    }
    GST_INFO_OBJECT(self, "Downstream GstVideoCropMeta support: %s", has_crop ? "yes" : "no");
    return GST_BASE_TRANSFORM_CLASS(gst_cv_crop_meta_parent_class)->decide_allocation(trans, query);
}

static void gst_cv_crop_meta_finalize(GObject* obj) {
    GstCvCropMeta* self = GST_CV_CROP_META(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_crop_meta_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_crop_meta_transform_ip(GstBaseTransform* trans, GstBuffer* buf) {
    GstCvCropMeta* self = GST_CV_CROP_META(trans);

    guint left = 0;
    guint top = 0;
    guint right = 0;
    guint bottom = 0;
    bool auto_roi = false;
    {
        gstcv::ObjectLock lock(self);
        left = self->left;
        top = self->top;
        right = self->right;
        bottom = self->bottom;
        auto_roi = (self->auto_motion_roi != FALSE);
    }

    const int frame_w = GST_VIDEO_INFO_WIDTH(&self->state->info);
    const int frame_h = GST_VIDEO_INFO_HEIGHT(&self->state->info);
    if (frame_w <= 0 || frame_h <= 0) {
        return GST_FLOW_OK;
    }

    int x = static_cast<int>(std::min<guint>(left, static_cast<guint>(frame_w - 1)));
    int y = static_cast<int>(std::min<guint>(top, static_cast<guint>(frame_h - 1)));
    int w = std::max(1, frame_w - x - static_cast<int>(right));
    int h = std::max(1, frame_h - y - static_cast<int>(bottom));

    if (auto_roi) {
        GstCvAnalysisMeta* ameta = gst_buffer_get_cv_analysis_meta(buf);
        if (ameta != nullptr && ameta->has_motion_boxes && ameta->num_boxes > 0) {
            const GstCvBox& b = ameta->boxes[0];
            x = std::clamp(b.x, 0, frame_w - 1);
            y = std::clamp(b.y, 0, frame_h - 1);
            w = std::clamp(b.width, 1, frame_w - x);
            h = std::clamp(b.height, 1, frame_h - y);
        }
    }

    GstVideoCropMeta* cmeta = gst_buffer_get_video_crop_meta(buf);
    if (cmeta == nullptr) {
        cmeta = gst_buffer_add_video_crop_meta(buf);
    }
    if (cmeta != nullptr) {
        cmeta->x = static_cast<guint>(x);
        cmeta->y = static_cast<guint>(y);
        cmeta->width = static_cast<guint>(w);
        cmeta->height = static_cast<guint>(h);
    }

    return GST_FLOW_OK;
}

static void gst_cv_crop_meta_class_init(GstCvCropMetaClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);

    gobject_class->set_property = gst_cv_crop_meta_set_property;
    gobject_class->get_property = gst_cv_crop_meta_get_property;
    gobject_class->finalize = gst_cv_crop_meta_finalize;

    g_object_class_install_property(gobject_class, PROP_LEFT,
                                    g_param_spec_uint("left", "Left", "Left crop margin in pixels",
                                                      0, 2000, 0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_TOP,
                                    g_param_spec_uint("top", "Top", "Top crop margin in pixels", 0,
                                                      2000, 0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_RIGHT,
                                    g_param_spec_uint("right", "Right",
                                                      "Right crop margin in pixels", 0, 2000, 0,
                                                      gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_BOTTOM,
                                    g_param_spec_uint("bottom", "Bottom",
                                                      "Bottom crop margin in pixels", 0, 2000, 0,
                                                      gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_AUTO_MOTION_ROI,
        g_param_spec_boolean("auto-motion-roi", "Auto Motion ROI",
                             "Use first GstCvAnalysisMeta box as crop ROI", FALSE,
                             gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_DOWNSTREAM_SUPPORTED,
        g_param_spec_boolean("downstream-supported", "Downstream Supported",
                             "Whether downstream allocation advertised GstVideoCropMeta", FALSE,
                             static_cast<GParamFlags>(G_PARAM_READABLE | G_PARAM_STATIC_STRINGS)));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Zero-Copy Crop Meta", "Filter/Video/Metadata",
                               "Attaches GstVideoCropMeta without copying frame pixels");

    base_class->set_caps = gst_cv_crop_meta_set_caps;
    base_class->decide_allocation = gst_cv_crop_meta_decide_allocation;
    base_class->transform_ip = gst_cv_crop_meta_transform_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_crop_meta_debug, "cvcropmeta", 0,
                            "OpenCV zero-copy GstVideoCropMeta filter");
}

static void gst_cv_crop_meta_init(GstCvCropMeta* self) {
    self->left = 0;
    self->top = 0;
    self->right = 0;
    self->bottom = 0;
    self->auto_motion_roi = FALSE;
    gstcv::init_state(self->state);
    gst_base_transform_set_in_place(GST_BASE_TRANSFORM(self), TRUE);
}

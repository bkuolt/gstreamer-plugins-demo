#include "plugins/studio/gstcvptz.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/cv_meta.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>

GST_DEBUG_CATEGORY_STATIC(gst_cv_ptz_debug);
#define GST_CAT_DEFAULT gst_cv_ptz_debug

enum {
    PROP_0,
    PROP_AUTO_FOLLOW,
    PROP_ZOOM,
    PROP_PAN_X,
    PROP_PAN_Y,
    PROP_SMOOTHING,
};

struct PtzState {
    bool initialized = false;
    double cx = 0.5;
    double cy = 0.5;
    cv::Mat crop_copy;
};

struct _GstCvPtz {
    GstVideoFilter parent;
    gboolean auto_follow;
    gdouble zoom;
    gdouble pan_x;
    gdouble pan_y;
    gdouble smoothing;
    PtzState* state;
};

G_DEFINE_TYPE(GstCvPtz, gst_cv_ptz, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

static void gst_cv_ptz_set_property(GObject* obj, guint prop_id, const GValue* value,
                                    GParamSpec* pspec) {
    GstCvPtz* self = GST_CV_PTZ(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_AUTO_FOLLOW:
        self->auto_follow = g_value_get_boolean(value);
        break;
    case PROP_ZOOM:
        self->zoom = g_value_get_double(value);
        break;
    case PROP_PAN_X:
        self->pan_x = g_value_get_double(value);
        break;
    case PROP_PAN_Y:
        self->pan_y = g_value_get_double(value);
        break;
    case PROP_SMOOTHING:
        self->smoothing = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_ptz_get_property(GObject* obj, guint prop_id, GValue* value, GParamSpec* pspec) {
    GstCvPtz* self = GST_CV_PTZ(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_AUTO_FOLLOW:
        g_value_set_boolean(value, self->auto_follow);
        break;
    case PROP_ZOOM:
        g_value_set_double(value, self->zoom);
        break;
    case PROP_PAN_X:
        g_value_set_double(value, self->pan_x);
        break;
    case PROP_PAN_Y:
        g_value_set_double(value, self->pan_y);
        break;
    case PROP_SMOOTHING:
        g_value_set_double(value, self->smoothing);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_ptz_before_transform(GstBaseTransform* trans, GstBuffer* /*buffer*/) {
    GstCvPtz* self = GST_CV_PTZ(trans);
    bool noop = false;
    {
        gstcv::ObjectLock lock(self);
        noop = (!self->auto_follow && self->zoom <= 1.001 && std::abs(self->pan_x) < 1e-3 &&
                std::abs(self->pan_y) < 1e-3);
    }
    gst_base_transform_set_passthrough(trans, noop ? TRUE : FALSE);
}

static gboolean gst_cv_ptz_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                    GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                    GstVideoInfo* /*out_info*/
) {
    GstCvPtz* self = GST_CV_PTZ(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static gboolean gst_cv_ptz_stop(GstBaseTransform* trans) {
    GstCvPtz* self = GST_CV_PTZ(trans);
    if (self->state) {
        self->state->initialized = false;
        self->state->cx = 0.5;
        self->state->cy = 0.5;
    }
    return TRUE;
}

static void gst_cv_ptz_finalize(GObject* obj) {
    GstCvPtz* self = GST_CV_PTZ(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_ptz_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_ptz_transform_frame_ip(GstVideoFilter* filter, GstVideoFrame* frame) {
    GstCvPtz* self = GST_CV_PTZ(filter);

    gboolean auto_follow = TRUE;
    double zoom = 1.35;
    double pan_x = 0.0;
    double pan_y = 0.0;
    double smoothing = 0.12;
    {
        gstcv::ObjectLock lock(self);
        auto_follow = self->auto_follow;
        zoom = std::clamp(self->zoom, 1.0, 3.0);
        pan_x = self->pan_x;
        pan_y = self->pan_y;
        smoothing = self->smoothing;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    if (zoom <= 1.001) {
        return GST_FLOW_OK;
    }

    double target_x = 0.5 + pan_x * 0.5;
    double target_y = 0.5 + pan_y * 0.5;

    if (auto_follow) {
        const GstCvAnalysisMeta* meta = gst_buffer_get_cv_analysis_meta(frame->buffer);
        if (meta && meta->has_motion_boxes && meta->num_boxes > 0) {
            double sum_w = 0.0;
            double sum_x = 0.0;
            double sum_y = 0.0;
            const guint count = std::min<guint>(meta->num_boxes, GST_CV_MAX_BOXES);
            for (guint i = 0; i < count; ++i) {
                const GstCvBox& b = meta->boxes[i];
                const double w = std::max(1.0, static_cast<double>(b.area));
                sum_x += (b.x + b.width * 0.5) * w;
                sum_y += (b.y + b.height * 0.5) * w;
                sum_w += w;
            }
            if (sum_w > 0.0) {
                target_x = (sum_x / sum_w) / std::max(1, img.cols);
                target_y = (sum_y / sum_w) / std::max(1, img.rows);
            }
        }
    }

    if (!self->state->initialized) {
        self->state->cx = target_x;
        self->state->cy = target_y;
        self->state->initialized = true;
    } else {
        self->state->cx += (target_x - self->state->cx) * smoothing;
        self->state->cy += (target_y - self->state->cy) * smoothing;
    }

    const int crop_w = std::clamp(static_cast<int>(std::lround(img.cols / zoom)), 16, img.cols);
    const int crop_h = std::clamp(static_cast<int>(std::lround(img.rows / zoom)), 16, img.rows);
    int x0 = static_cast<int>(std::lround(self->state->cx * img.cols - crop_w * 0.5));
    int y0 = static_cast<int>(std::lround(self->state->cy * img.rows - crop_h * 0.5));
    x0 = std::clamp(x0, 0, img.cols - crop_w);
    y0 = std::clamp(y0, 0, img.rows - crop_h);

    cv::Rect roi(x0, y0, crop_w, crop_h);
    roi &= cv::Rect(0, 0, img.cols, img.rows);
    if (roi.width > 0 && roi.height > 0) {
        img(roi).copyTo(self->state->crop_copy);
        cv::resize(self->state->crop_copy, img, img.size(), 0.0, 0.0, cv::INTER_LINEAR);
    }

    return GST_FLOW_OK;
}

static void gst_cv_ptz_class_init(GstCvPtzClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_ptz_set_property;
    gobject_class->get_property = gst_cv_ptz_get_property;
    gobject_class->finalize = gst_cv_ptz_finalize;

    g_object_class_install_property(gobject_class, PROP_AUTO_FOLLOW,
                                    g_param_spec_boolean("auto-follow", "Auto Follow",
                                                         "Track motion metadata centroid", TRUE,
                                                         gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_ZOOM,
                                    g_param_spec_double("zoom", "Zoom", "Digital zoom factor", 1.0,
                                                        3.0, 1.35, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_PAN_X,
                                    g_param_spec_double("pan-x", "Pan X",
                                                        "Manual horizontal pan (-1..1)", -1.0, 1.0,
                                                        0.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_PAN_Y,
                                    g_param_spec_double("pan-y", "Pan Y",
                                                        "Manual vertical pan (-1..1)", -1.0, 1.0,
                                                        0.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SMOOTHING,
                                    g_param_spec_double("smoothing", "Smoothing",
                                                        "EMA tracking smoothing factor", 0.02, 0.5,
                                                        0.12, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV Auto-PTZ Tracker", "Filter/Effect/Video/Studio",
        "Smooth digital pan/tilt/zoom tracking on GstCvAnalysisMeta motion centroids");

    base_class->before_transform = gst_cv_ptz_before_transform;
    base_class->stop = gst_cv_ptz_stop;
    vfilter_class->set_info = gst_cv_ptz_set_info;
    vfilter_class->transform_frame_ip = gst_cv_ptz_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_ptz_debug, "cvptz", 0, "OpenCV auto-PTZ tracker");
}

static void gst_cv_ptz_init(GstCvPtz* self) {
    self->auto_follow = TRUE;
    self->zoom = 1.35;
    self->pan_x = 0.0;
    self->pan_y = 0.0;
    self->smoothing = 0.12;
    gstcv::init_state(self->state);
}

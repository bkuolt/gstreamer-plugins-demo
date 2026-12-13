#include "plugins/studio/gstcvtrails.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>

GST_DEBUG_CATEGORY_STATIC(gst_cv_trails_debug);
#define GST_CAT_DEFAULT gst_cv_trails_debug

enum {
    PROP_0,
    PROP_MODE,
    PROP_DECAY,
    PROP_STROBE_INTERVAL,
};

struct TrailsState {
    cv::Mat bgr_scratch;
    cv::Mat accum;
    guint64 frame_count = 0;
};

struct _GstCvTrails {
    GstVideoFilter parent;
    GstCvTrailsMode mode;
    gdouble decay;
    gint strobe_interval;
    TrailsState* state;
};

G_DEFINE_TYPE(GstCvTrails, gst_cv_trails, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_trails_mode_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_TRAILS_ECHO, "Temporal motion echo", "echo"},
            {GST_CV_TRAILS_LIGHT_PAINT, "Light-paint peak trails", "light-paint"},
            {GST_CV_TRAILS_STROBE, "Frame strobe freeze", "strobe"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvTrailsMode", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_trails_set_property(GObject* obj, guint prop_id, const GValue* value,
                                       GParamSpec* pspec) {
    GstCvTrails* self = GST_CV_TRAILS(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        self->mode = static_cast<GstCvTrailsMode>(g_value_get_enum(value));
        break;
    case PROP_DECAY:
        self->decay = g_value_get_double(value);
        break;
    case PROP_STROBE_INTERVAL:
        self->strobe_interval = g_value_get_int(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_trails_get_property(GObject* obj, guint prop_id, GValue* value,
                                       GParamSpec* pspec) {
    GstCvTrails* self = GST_CV_TRAILS(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        g_value_set_enum(value, self->mode);
        break;
    case PROP_DECAY:
        g_value_set_double(value, self->decay);
        break;
    case PROP_STROBE_INTERVAL:
        g_value_set_int(value, self->strobe_interval);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_trails_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                       GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                       GstVideoInfo* /*out_info*/
) {
    GstCvTrails* self = GST_CV_TRAILS(filter);
    if (self->state) {
        self->state->accum.release();
        self->state->frame_count = 0;
    }
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static gboolean gst_cv_trails_stop(GstBaseTransform* trans) {
    GstCvTrails* self = GST_CV_TRAILS(trans);
    if (self->state) {
        self->state->accum.release();
        self->state->frame_count = 0;
    }
    return TRUE;
}

static void gst_cv_trails_finalize(GObject* obj) {
    GstCvTrails* self = GST_CV_TRAILS(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_trails_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_trails_transform_frame_ip(GstVideoFilter* filter,
                                                      GstVideoFrame* frame) {
    GstCvTrails* self = GST_CV_TRAILS(filter);

    GstCvTrailsMode mode = GST_CV_TRAILS_ECHO;
    double decay = 0.82;
    int interval = 6;
    {
        gstcv::ObjectLock lock(self);
        mode = self->mode;
        decay = std::clamp(self->decay, 0.1, 0.97);
        interval = std::max(2, self->strobe_interval);
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);

    if (self->state->accum.empty() || self->state->accum.size() != bgr.size()) {
        bgr.copyTo(self->state->accum);
    } else if (mode == GST_CV_TRAILS_ECHO) {
        cv::addWeighted(bgr, 1.0 - decay, self->state->accum, decay, 0.0, self->state->accum);
    } else if (mode == GST_CV_TRAILS_LIGHT_PAINT) {
        self->state->accum.convertTo(self->state->accum, CV_8UC3, decay, 0.0);
        cv::max(self->state->accum, bgr, self->state->accum);
    } else {
        if ((self->state->frame_count % static_cast<guint64>(interval)) == 0) {
            bgr.copyTo(self->state->accum);
        }
    }
    ++self->state->frame_count;

    gstcv::from_bgr(self->state->accum, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_trails_class_init(GstCvTrailsClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_trails_set_property;
    gobject_class->get_property = gst_cv_trails_get_property;
    gobject_class->finalize = gst_cv_trails_finalize;

    g_object_class_install_property(gobject_class, PROP_MODE,
                                    g_param_spec_enum("mode", "Mode", "Temporal trail mode",
                                                      GST_TYPE_CV_TRAILS_MODE, GST_CV_TRAILS_ECHO,
                                                      gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_DECAY,
                                    g_param_spec_double("decay", "Decay",
                                                        "Temporal persistence decay factor", 0.1,
                                                        0.97, 0.82, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_STROBE_INTERVAL,
                                    g_param_spec_int("strobe-interval", "Strobe Interval",
                                                     "Frames between strobe updates", 2, 30, 6,
                                                     gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Motion Echo & Light Trails",
                               "Filter/Effect/Video/Telemetry",
                               "Temporal echo, light-paint peak trails, and strobe frame hold");

    base_class->stop = gst_cv_trails_stop;
    vfilter_class->set_info = gst_cv_trails_set_info;
    vfilter_class->transform_frame_ip = gst_cv_trails_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_trails_debug, "cvtrails", 0, "OpenCV motion echo and trails");
}

static void gst_cv_trails_init(GstCvTrails* self) {
    self->mode = GST_CV_TRAILS_ECHO;
    self->decay = 0.82;
    self->strobe_interval = 6;
    gstcv::init_state(self->state);
}

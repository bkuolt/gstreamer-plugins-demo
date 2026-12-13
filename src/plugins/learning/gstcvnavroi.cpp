#include "plugins/learning/gstcvnavroi.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/cv_meta.hpp"
#include "common/gst_raii.hpp"

#include <gst/video/navigation.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cstdio>
#include <cstring>

GST_DEBUG_CATEGORY_STATIC(gst_cv_nav_roi_debug);
#define GST_CAT_DEFAULT gst_cv_nav_roi_debug

enum {
    PROP_0,
    PROP_ENABLED,
    PROP_DRAW_ROI,
    PROP_ROI_X,
    PROP_ROI_Y,
    PROP_ROI_W,
    PROP_ROI_H,
};

struct NavRoiState {
    cv::Mat bgr_scratch;
    bool dragging = false;
    double drag_start_x = 0.0;
    double drag_start_y = 0.0;
    int width = 0;
    int height = 0;
};

struct _GstCvNavRoi {
    GstVideoFilter parent;
    gboolean enabled;
    gboolean draw_roi;
    gdouble roi_x;
    gdouble roi_y;
    gdouble roi_w;
    gdouble roi_h;
    NavRoiState* state;
};

G_DEFINE_TYPE(GstCvNavRoi, gst_cv_nav_roi, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

static void gst_cv_nav_roi_set_property(GObject* obj, guint prop_id, const GValue* value,
                                        GParamSpec* pspec) {
    GstCvNavRoi* self = GST_CV_NAV_ROI(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_ENABLED:
        self->enabled = g_value_get_boolean(value);
        break;
    case PROP_DRAW_ROI:
        self->draw_roi = g_value_get_boolean(value);
        break;
    case PROP_ROI_X:
        self->roi_x = g_value_get_double(value);
        break;
    case PROP_ROI_Y:
        self->roi_y = g_value_get_double(value);
        break;
    case PROP_ROI_W:
        self->roi_w = g_value_get_double(value);
        break;
    case PROP_ROI_H:
        self->roi_h = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_nav_roi_get_property(GObject* obj, guint prop_id, GValue* value,
                                        GParamSpec* pspec) {
    GstCvNavRoi* self = GST_CV_NAV_ROI(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_ENABLED:
        g_value_set_boolean(value, self->enabled);
        break;
    case PROP_DRAW_ROI:
        g_value_set_boolean(value, self->draw_roi);
        break;
    case PROP_ROI_X:
        g_value_set_double(value, self->roi_x);
        break;
    case PROP_ROI_Y:
        g_value_set_double(value, self->roi_y);
        break;
    case PROP_ROI_W:
        g_value_set_double(value, self->roi_w);
        break;
    case PROP_ROI_H:
        g_value_set_double(value, self->roi_h);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_nav_roi_src_event(GstBaseTransform* trans, GstEvent* event) {
    GstCvNavRoi* self = GST_CV_NAV_ROI(trans);
    if (GST_EVENT_TYPE(event) == GST_EVENT_NAVIGATION) {
        const GstNavigationEventType nav_type = gst_navigation_event_get_type(event);
        bool consumed = false;
        {
            gstcv::ObjectLock lock(self);
            if (self->enabled != FALSE && self->state->width > 0 && self->state->height > 0) {
                const auto inv_w = 1.0 / static_cast<double>(self->state->width);
                const auto inv_h = 1.0 / static_cast<double>(self->state->height);

                if (nav_type == GST_NAVIGATION_EVENT_MOUSE_BUTTON_PRESS) {
                    gint button = 0;
                    gdouble x = 0.0;
                    gdouble y = 0.0;
                    if (gst_navigation_event_parse_mouse_button_event(event, &button, &x, &y) &&
                        button == 1) {
                        self->state->dragging = true;
                        self->state->drag_start_x = std::clamp(x * inv_w, 0.0, 1.0);
                        self->state->drag_start_y = std::clamp(y * inv_h, 0.0, 1.0);
                        self->roi_x = self->state->drag_start_x;
                        self->roi_y = self->state->drag_start_y;
                        self->roi_w = 0.0;
                        self->roi_h = 0.0;
                        consumed = true;
                    }
                } else if (nav_type == GST_NAVIGATION_EVENT_MOUSE_MOVE && self->state->dragging) {
                    gdouble x = 0.0;
                    gdouble y = 0.0;
                    if (gst_navigation_event_parse_mouse_move_event(event, &x, &y)) {
                        const double nx = std::clamp(x * inv_w, 0.0, 1.0);
                        const double ny = std::clamp(y * inv_h, 0.0, 1.0);
                        self->roi_x = std::min(self->state->drag_start_x, nx);
                        self->roi_y = std::min(self->state->drag_start_y, ny);
                        self->roi_w = std::abs(nx - self->state->drag_start_x);
                        self->roi_h = std::abs(ny - self->state->drag_start_y);
                        consumed = true;
                    }
                } else if (nav_type == GST_NAVIGATION_EVENT_MOUSE_BUTTON_RELEASE &&
                           self->state->dragging) {
                    gint button = 0;
                    gdouble x = 0.0;
                    gdouble y = 0.0;
                    if (gst_navigation_event_parse_mouse_button_event(event, &button, &x, &y) &&
                        button == 1) {
                        const double nx = std::clamp(x * inv_w, 0.0, 1.0);
                        const double ny = std::clamp(y * inv_h, 0.0, 1.0);
                        self->roi_x = std::min(self->state->drag_start_x, nx);
                        self->roi_y = std::min(self->state->drag_start_y, ny);
                        self->roi_w = std::abs(nx - self->state->drag_start_x);
                        self->roi_h = std::abs(ny - self->state->drag_start_y);
                        self->state->dragging = false;
                        consumed = true;
                    }
                } else if (nav_type == GST_NAVIGATION_EVENT_KEY_PRESS) {
                    const gchar* key = nullptr;
                    if (gst_navigation_event_parse_key_event(event, &key) && key != nullptr &&
                        (std::strcmp(key, "r") == 0 || std::strcmp(key, "Escape") == 0)) {
                        self->roi_w = 0.0;
                        self->roi_h = 0.0;
                        self->state->dragging = false;
                        consumed = true;
                    }
                }
            }
        }
        if (consumed) {
            gst_event_unref(event);
            return TRUE;
        }
    }
    return GST_BASE_TRANSFORM_CLASS(gst_cv_nav_roi_parent_class)->src_event(trans, event);
}

static gboolean gst_cv_nav_roi_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                        GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                        GstVideoInfo* /*out_info*/) {
    GstCvNavRoi* self = GST_CV_NAV_ROI(filter);
    {
        gstcv::ObjectLock lock(self);
        self->state->width = GST_VIDEO_INFO_WIDTH(in_info);
        self->state->height = GST_VIDEO_INFO_HEIGHT(in_info);
    }
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_nav_roi_before_transform(GstBaseTransform* trans, GstBuffer* /*buffer*/) {
    GstCvNavRoi* self = GST_CV_NAV_ROI(trans);
    bool noop = false;
    {
        gstcv::ObjectLock lock(self);
        noop = (self->enabled == FALSE || self->roi_w <= 1e-5 || self->roi_h <= 1e-5);
    }
    gst_base_transform_set_passthrough(trans, noop ? TRUE : FALSE);
}

static void gst_cv_nav_roi_finalize(GObject* obj) {
    GstCvNavRoi* self = GST_CV_NAV_ROI(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_nav_roi_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_nav_roi_transform_frame_ip(GstVideoFilter* filter,
                                                       GstVideoFrame* frame) {
    GstCvNavRoi* self = GST_CV_NAV_ROI(filter);

    bool enabled = true;
    bool draw = true;
    double rx = 0.0;
    double ry = 0.0;
    double rw = 0.0;
    double rh = 0.0;
    {
        gstcv::ObjectLock lock(self);
        enabled = (self->enabled != FALSE);
        draw = (self->draw_roi != FALSE);
        rx = std::clamp(self->roi_x, 0.0, 1.0);
        ry = std::clamp(self->roi_y, 0.0, 1.0);
        rw = std::clamp(self->roi_w, 0.0, 1.0);
        rh = std::clamp(self->roi_h, 0.0, 1.0);
    }

    if (!enabled || rw <= 1e-5 || rh <= 1e-5) {
        return GST_FLOW_OK;
    }

    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        return GST_FLOW_ERROR;
    }

    const int x = std::clamp(static_cast<int>(rx * img.cols), 0, img.cols - 1);
    const int y = std::clamp(static_cast<int>(ry * img.rows), 0, img.rows - 1);
    const int w = std::clamp(static_cast<int>(rw * img.cols), 1, img.cols - x);
    const int h = std::clamp(static_cast<int>(rh * img.rows), 1, img.rows - y);
    const cv::Rect rect(x, y, w, h);

    if (frame->buffer != nullptr && gst_buffer_is_writable(frame->buffer)) {
        GstCvAnalysisMeta* meta = gst_buffer_get_or_add_cv_analysis_meta(frame->buffer);
        if (meta != nullptr) {
            meta->has_motion_boxes = TRUE;
            meta->num_boxes = 1;
            meta->boxes[0].x = rect.x;
            meta->boxes[0].y = rect.y;
            meta->boxes[0].width = rect.width;
            meta->boxes[0].height = rect.height;
            meta->boxes[0].area = static_cast<guint32>(rect.area());
            meta->boxes[0].score = 1.0F;
            std::snprintf(meta->boxes[0].label, GST_CV_BOX_LABEL_LEN, "nav-roi");
        }
    }

    if (draw) {
        cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);
        if (!bgr.empty()) {
            cv::rectangle(bgr, rect, cv::Scalar(255, 180, 0), 2);
            gstcv::from_bgr(bgr, img, fmt);
        }
    }

    return GST_FLOW_OK;
}

static void gst_cv_nav_roi_class_init(GstCvNavRoiClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_nav_roi_set_property;
    gobject_class->get_property = gst_cv_nav_roi_get_property;
    gobject_class->finalize = gst_cv_nav_roi_finalize;

    g_object_class_install_property(
        gobject_class, PROP_ENABLED,
        g_param_spec_boolean("enabled", "Enabled", "Enable ROI selection and metadata emission",
                             TRUE, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_DRAW_ROI,
                                    g_param_spec_boolean("draw-roi", "Draw ROI",
                                                         "Draw active ROI rectangle on frame", TRUE,
                                                         gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_ROI_X,
                                    g_param_spec_double("roi-x", "ROI X",
                                                        "Normalized ROI left coordinate", 0.0, 1.0,
                                                        0.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_ROI_Y,
                                    g_param_spec_double("roi-y", "ROI Y",
                                                        "Normalized ROI top coordinate", 0.0, 1.0,
                                                        0.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_ROI_W,
                                    g_param_spec_double("roi-w", "ROI Width",
                                                        "Normalized ROI width", 0.0, 1.0, 0.0,
                                                        gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_ROI_H,
                                    g_param_spec_double("roi-h", "ROI Height",
                                                        "Normalized ROI height", 0.0, 1.0, 0.0,
                                                        gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Navigation ROI Selector",
                               "Filter/Effect/Video/Studio",
                               "Interactive mouse/key ROI selection via GstNavigation events");

    base_class->src_event = gst_cv_nav_roi_src_event;
    base_class->before_transform = gst_cv_nav_roi_before_transform;
    vfilter_class->set_info = gst_cv_nav_roi_set_info;
    vfilter_class->transform_frame_ip = gst_cv_nav_roi_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_nav_roi_debug, "cvnavroi", 0,
                            "OpenCV GstNavigation ROI selector");
}

static void gst_cv_nav_roi_init(GstCvNavRoi* self) {
    self->enabled = TRUE;
    self->draw_roi = TRUE;
    self->roi_x = 0.0;
    self->roi_y = 0.0;
    self->roi_w = 0.0;
    self->roi_h = 0.0;
    gstcv::init_state(self->state);
}

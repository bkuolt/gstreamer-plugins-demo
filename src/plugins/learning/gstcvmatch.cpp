#include "plugins/learning/gstcvmatch.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/cv_meta.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cstdio>

GST_DEBUG_CATEGORY_STATIC(gst_cv_match_debug);
#define GST_CAT_DEFAULT gst_cv_match_debug

enum {
    PROP_0,
    PROP_FREEZE_TEMPLATE,
    PROP_ROI_X,
    PROP_ROI_Y,
    PROP_ROI_W,
    PROP_ROI_H,
    PROP_THRESHOLD,
    PROP_DRAW_BOX,
    PROP_WRITE_META,
};

struct MatchState {
    cv::Mat bgr_scratch;
    cv::Mat small;
    cv::Mat tmpl;
    cv::Mat result;
    int cached_w = 0;
    int cached_h = 0;
};

struct _GstCvMatch {
    GstVideoFilter parent;
    gboolean freeze_template;
    gdouble roi_x;
    gdouble roi_y;
    gdouble roi_w;
    gdouble roi_h;
    gdouble threshold;
    gboolean draw_box;
    gboolean write_meta;
    MatchState* state;
};

G_DEFINE_TYPE(GstCvMatch, gst_cv_match, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

static void gst_cv_match_set_property(GObject* obj, guint prop_id, const GValue* value,
                                      GParamSpec* pspec) {
    GstCvMatch* self = GST_CV_MATCH(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_FREEZE_TEMPLATE:
        self->freeze_template = g_value_get_boolean(value);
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
    case PROP_THRESHOLD:
        self->threshold = g_value_get_double(value);
        break;
    case PROP_DRAW_BOX:
        self->draw_box = g_value_get_boolean(value);
        break;
    case PROP_WRITE_META:
        self->write_meta = g_value_get_boolean(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_match_get_property(GObject* obj, guint prop_id, GValue* value,
                                      GParamSpec* pspec) {
    GstCvMatch* self = GST_CV_MATCH(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_FREEZE_TEMPLATE:
        g_value_set_boolean(value, self->freeze_template);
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
    case PROP_THRESHOLD:
        g_value_set_double(value, self->threshold);
        break;
    case PROP_DRAW_BOX:
        g_value_set_boolean(value, self->draw_box);
        break;
    case PROP_WRITE_META:
        g_value_set_boolean(value, self->write_meta);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_match_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                      GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                      GstVideoInfo* /*out_info*/) {
    GstCvMatch* self = GST_CV_MATCH(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_match_finalize(GObject* obj) {
    GstCvMatch* self = GST_CV_MATCH(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_match_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_match_transform_frame_ip(GstVideoFilter* filter, GstVideoFrame* frame) {
    GstCvMatch* self = GST_CV_MATCH(filter);

    bool freeze_tmpl = false;
    double rx = 0.4;
    double ry = 0.4;
    double rw = 0.2;
    double rh = 0.2;
    double thresh = 0.7;
    bool draw_box = true;
    bool write_meta = true;
    {
        gstcv::ObjectLock lock(self);
        freeze_tmpl = (self->freeze_template != FALSE);
        rx = std::clamp(self->roi_x, 0.05, 0.95);
        ry = std::clamp(self->roi_y, 0.05, 0.95);
        rw = std::clamp(self->roi_w, 0.05, 0.95);
        rh = std::clamp(self->roi_h, 0.05, 0.95);
        thresh = std::clamp(self->threshold, 0.1, 0.99);
        draw_box = (self->draw_box != FALSE);
        write_meta = (self->write_meta != FALSE);
    }

    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }

    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);
    if (bgr.empty()) {
        return GST_FLOW_ERROR;
    }

    auto& st = *self->state;
    if (st.cached_w != bgr.cols || st.cached_h != bgr.rows) {
        st.tmpl.release();
        st.cached_w = bgr.cols;
        st.cached_h = bgr.rows;
    }

    const int sw = std::max(16, bgr.cols / 2);
    const int sh = std::max(16, bgr.rows / 2);
    cv::resize(bgr, st.small, cv::Size(sw, sh), 0.0, 0.0, cv::INTER_AREA);

    const int tw = std::clamp(static_cast<int>(rw * sw), 8, std::max(8, sw - 2));
    const int th = std::clamp(static_cast<int>(rh * sh), 8, std::max(8, sh - 2));
    const int tx = std::clamp(static_cast<int>(rx * sw), 0, std::max(0, sw - tw));
    const int ty = std::clamp(static_cast<int>(ry * sh), 0, std::max(0, sh - th));
    const cv::Rect roi_small(tx, ty, tw, th);

    if (!freeze_tmpl || st.tmpl.empty()) {
        st.tmpl = st.small(roi_small).clone();
        if (draw_box) {
            const cv::Rect full_roi =
                cv::Rect(tx * 2, ty * 2, tw * 2, th * 2) & cv::Rect(0, 0, bgr.cols, bgr.rows);
            cv::rectangle(bgr, full_roi, cv::Scalar(255, 220, 0), 2);
            gstcv::from_bgr(bgr, img, fmt);
        }
        return GST_FLOW_OK;
    }

    if (st.tmpl.cols < st.small.cols && st.tmpl.rows < st.small.rows) {
        cv::matchTemplate(st.small, st.tmpl, st.result, cv::TM_CCOEFF_NORMED);
        double max_val = 0.0;
        cv::Point max_loc;
        cv::minMaxLoc(st.result, nullptr, &max_val, nullptr, &max_loc);

        if (max_val >= thresh) {
            const cv::Rect box =
                cv::Rect(max_loc.x * 2, max_loc.y * 2, st.tmpl.cols * 2, st.tmpl.rows * 2) &
                cv::Rect(0, 0, bgr.cols, bgr.rows);

            if (write_meta && box.area() > 0 && frame->buffer != nullptr &&
                gst_buffer_is_writable(frame->buffer)) {
                GstCvAnalysisMeta* meta = gst_buffer_get_or_add_cv_analysis_meta(frame->buffer);
                if (meta != nullptr) {
                    meta->has_motion_boxes = TRUE;
                    meta->num_boxes = 1;
                    meta->boxes[0].x = box.x;
                    meta->boxes[0].y = box.y;
                    meta->boxes[0].width = box.width;
                    meta->boxes[0].height = box.height;
                    meta->boxes[0].area = static_cast<guint32>(box.area());
                    meta->boxes[0].score = static_cast<gfloat>(max_val);
                    std::snprintf(meta->boxes[0].label, GST_CV_BOX_LABEL_LEN, "match");
                }
            }

            if (draw_box && box.area() > 0) {
                cv::rectangle(bgr, box, cv::Scalar(0, 255, 128), 2);
                char txt[32];
                std::snprintf(txt, sizeof(txt), "match %.2f", max_val);
                cv::putText(bgr, txt, cv::Point(box.x, std::max(14, box.y - 6)),
                            cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(0, 255, 128), 1, cv::LINE_AA);
                gstcv::from_bgr(bgr, img, fmt);
            }
        }
    }

    return GST_FLOW_OK;
}

static void gst_cv_match_class_init(GstCvMatchClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_match_set_property;
    gobject_class->get_property = gst_cv_match_get_property;
    gobject_class->finalize = gst_cv_match_finalize;

    g_object_class_install_property(
        gobject_class, PROP_FREEZE_TEMPLATE,
        g_param_spec_boolean("freeze-template", "Freeze Template",
                             "Lock current ROI as template and track it across frames", FALSE,
                             gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_ROI_X,
                                    g_param_spec_double("roi-x", "ROI X",
                                                        "Normalized template ROI X", 0.05, 0.95,
                                                        0.4, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_ROI_Y,
                                    g_param_spec_double("roi-y", "ROI Y",
                                                        "Normalized template ROI Y", 0.05, 0.95,
                                                        0.4, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_ROI_W,
                                    g_param_spec_double("roi-w", "ROI Width",
                                                        "Normalized template ROI width", 0.05, 0.95,
                                                        0.2, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_ROI_H,
                                    g_param_spec_double("roi-h", "ROI Height",
                                                        "Normalized template ROI height", 0.05,
                                                        0.95, 0.2, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_THRESHOLD,
                                    g_param_spec_double("threshold", "Threshold",
                                                        "Minimum normalized correlation score", 0.1,
                                                        0.99, 0.70, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_DRAW_BOX,
                                    g_param_spec_boolean("draw-box", "Draw Box",
                                                         "Draw matched bounding box", TRUE,
                                                         gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_WRITE_META,
                                    g_param_spec_boolean("write-meta", "Write Meta",
                                                         "Write match box into GstCvAnalysisMeta",
                                                         TRUE, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Template Match Tracker",
                               "Filter/Effect/Video/Telemetry",
                               "Normalized cross-correlation template matching tracker");

    vfilter_class->set_info = gst_cv_match_set_info;
    vfilter_class->transform_frame_ip = gst_cv_match_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_match_debug, "cvmatch", 0, "OpenCV template match filter");
}

static void gst_cv_match_init(GstCvMatch* self) {
    self->freeze_template = FALSE;
    self->roi_x = 0.4;
    self->roi_y = 0.4;
    self->roi_w = 0.2;
    self->roi_h = 0.2;
    self->threshold = 0.70;
    self->draw_box = TRUE;
    self->write_meta = TRUE;
    gstcv::init_state(self->state);
}

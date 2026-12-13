#include "plugins/learning/gstcvscenecut.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <gst/video/video.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>

GST_DEBUG_CATEGORY_STATIC(gst_cv_scene_cut_debug);
#define GST_CAT_DEFAULT gst_cv_scene_cut_debug

enum {
    PROP_0,
    PROP_THRESHOLD,
    PROP_COOLDOWN_FRAMES,
    PROP_EMIT_BUS_MSG,
    PROP_FORCE_KEYFRAME,
};

struct SceneCutState {
    cv::Mat bgr_scratch;
    cv::Mat small;
    cv::Mat hsv;
    cv::Mat prev_hist;
    cv::Mat curr_hist;
    bool has_prev = false;
    int cooldown_left = 0;
};

struct _GstCvSceneCut {
    GstVideoFilter parent;
    gdouble threshold;
    gint cooldown_frames;
    gboolean emit_bus_msg;
    gboolean force_keyframe;
    SceneCutState* state;
};

G_DEFINE_TYPE(GstCvSceneCut, gst_cv_scene_cut, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

static void gst_cv_scene_cut_set_property(GObject* obj, guint prop_id, const GValue* value,
                                          GParamSpec* pspec) {
    GstCvSceneCut* self = GST_CV_SCENE_CUT(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_THRESHOLD:
        self->threshold = g_value_get_double(value);
        break;
    case PROP_COOLDOWN_FRAMES:
        self->cooldown_frames = g_value_get_int(value);
        break;
    case PROP_EMIT_BUS_MSG:
        self->emit_bus_msg = g_value_get_boolean(value);
        break;
    case PROP_FORCE_KEYFRAME:
        self->force_keyframe = g_value_get_boolean(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_scene_cut_get_property(GObject* obj, guint prop_id, GValue* value,
                                          GParamSpec* pspec) {
    GstCvSceneCut* self = GST_CV_SCENE_CUT(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_THRESHOLD:
        g_value_set_double(value, self->threshold);
        break;
    case PROP_COOLDOWN_FRAMES:
        g_value_set_int(value, self->cooldown_frames);
        break;
    case PROP_EMIT_BUS_MSG:
        g_value_set_boolean(value, self->emit_bus_msg);
        break;
    case PROP_FORCE_KEYFRAME:
        g_value_set_boolean(value, self->force_keyframe);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_scene_cut_start(GstBaseTransform* trans) {
    GstCvSceneCut* self = GST_CV_SCENE_CUT(trans);
    self->state->has_prev = false;
    self->state->cooldown_left = 0;
    return TRUE;
}

static gboolean gst_cv_scene_cut_sink_event(GstBaseTransform* trans, GstEvent* event) {
    if (GST_EVENT_TYPE(event) == GST_EVENT_FLUSH_STOP) {
        GstCvSceneCut* self = GST_CV_SCENE_CUT(trans);
        self->state->has_prev = false;
        self->state->cooldown_left = 0;
    }
    return GST_BASE_TRANSFORM_CLASS(gst_cv_scene_cut_parent_class)->sink_event(trans, event);
}

static gboolean gst_cv_scene_cut_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                          GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                          GstVideoInfo* /*out_info*/) {
    GstCvSceneCut* self = GST_CV_SCENE_CUT(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_scene_cut_finalize(GObject* obj) {
    GstCvSceneCut* self = GST_CV_SCENE_CUT(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_scene_cut_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_scene_cut_transform_frame_ip(GstVideoFilter* filter,
                                                         GstVideoFrame* frame) {
    GstCvSceneCut* self = GST_CV_SCENE_CUT(filter);

    double threshold = 0.35;
    int cooldown = 15;
    bool emit_bus = true;
    bool force_kf = true;
    {
        gstcv::ObjectLock lock(self);
        threshold = std::clamp(self->threshold, 0.05, 1.0);
        cooldown = std::clamp(self->cooldown_frames, 1, 120);
        emit_bus = (self->emit_bus_msg != FALSE);
        force_kf = (self->force_keyframe != FALSE);
    }

    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        return GST_FLOW_ERROR;
    }

    auto& st = *self->state;
    cv::Mat bgr = gstcv::to_bgr(img, fmt, st.bgr_scratch);
    if (bgr.empty()) {
        return GST_FLOW_ERROR;
    }

    cv::resize(bgr, st.small, cv::Size(160, 120), 0.0, 0.0, cv::INTER_AREA);
    cv::cvtColor(st.small, st.hsv, cv::COLOR_BGR2HSV);

    const int channels[] = {0, 1};
    const int hist_size[] = {16, 16};
    const float h_range[] = {0.0F, 180.0F};
    const float s_range[] = {0.0F, 256.0F};
    const float* ranges[] = {h_range, s_range};
    cv::calcHist(&st.hsv, 1, channels, cv::Mat(), st.curr_hist, 2, hist_size, ranges, true, false);
    cv::normalize(st.curr_hist, st.curr_hist, 1.0, 0.0, cv::NORM_L1);

    if (st.cooldown_left > 0) {
        --st.cooldown_left;
    }

    if (st.has_prev && st.cooldown_left == 0) {
        const double dist = cv::compareHist(st.prev_hist, st.curr_hist, cv::HISTCMP_BHATTACHARYYA);
        if (dist >= threshold) {
            st.cooldown_left = cooldown;
            const GstClockTime pts =
                (frame->buffer != nullptr) ? GST_BUFFER_PTS(frame->buffer) : GST_CLOCK_TIME_NONE;
            GST_INFO_OBJECT(self, "Scene cut detected: distance=%.3f pts=%llu", dist,
                            static_cast<unsigned long long>(pts));

            if (emit_bus) {
                GstStructure* s = gst_structure_new("cv-scene-cut", "distance", G_TYPE_DOUBLE, dist,
                                                    "pts", G_TYPE_UINT64, pts, nullptr);
                gst_element_post_message(GST_ELEMENT(self),
                                         gst_message_new_element(GST_OBJECT(self), s));
            }
            if (force_kf) {
                GstEvent* kf = gst_video_event_new_downstream_force_key_unit(
                    pts, GST_CLOCK_TIME_NONE, GST_CLOCK_TIME_NONE, TRUE, 0);
                gst_pad_push_event(GST_BASE_TRANSFORM_SRC_PAD(self), kf);
            }
        }
    }

    st.curr_hist.copyTo(st.prev_hist);
    st.has_prev = true;
    return GST_FLOW_OK;
}

static void gst_cv_scene_cut_class_init(GstCvSceneCutClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_scene_cut_set_property;
    gobject_class->get_property = gst_cv_scene_cut_get_property;
    gobject_class->finalize = gst_cv_scene_cut_finalize;

    g_object_class_install_property(
        gobject_class, PROP_THRESHOLD,
        g_param_spec_double("threshold", "Threshold", "Bhattacharyya histogram distance threshold",
                            0.05, 1.0, 0.35, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_COOLDOWN_FRAMES,
                                    g_param_spec_int("cooldown-frames", "Cooldown Frames",
                                                     "Minimum frames between detected scene cuts",
                                                     1, 120, 15, gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_EMIT_BUS_MSG,
        g_param_spec_boolean("emit-bus-msg", "Emit Bus Message",
                             "Post cv-scene-cut element message to pipeline bus", TRUE,
                             gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_FORCE_KEYFRAME,
        g_param_spec_boolean("force-keyframe", "Force Keyframe",
                             "Push downstream force-key-unit event on scene cut", TRUE,
                             gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Scene-Cut Detector",
                               "Filter/Effect/Video/Telemetry",
                               "HSV histogram shot-boundary detector with bus messages and events");

    base_class->start = gst_cv_scene_cut_start;
    base_class->sink_event = gst_cv_scene_cut_sink_event;
    vfilter_class->set_info = gst_cv_scene_cut_set_info;
    vfilter_class->transform_frame_ip = gst_cv_scene_cut_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_scene_cut_debug, "cvscenecut", 0,
                            "OpenCV scene-cut detector filter");
}

static void gst_cv_scene_cut_init(GstCvSceneCut* self) {
    self->threshold = 0.35;
    self->cooldown_frames = 15;
    self->emit_bus_msg = TRUE;
    self->force_keyframe = TRUE;
    gstcv::init_state(self->state);
}

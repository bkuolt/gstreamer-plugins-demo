#include "plugins/lab/gstcvsynthsrc.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <gst/video/video.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>

GST_DEBUG_CATEGORY_STATIC(gst_cv_synth_src_debug);
#define GST_CAT_DEFAULT gst_cv_synth_src_debug

enum {
    PROP_0,
    PROP_PATTERN,
    PROP_IS_LIVE,
    PROP_SPEED,
};

struct SynthSrcState {
    GstVideoInfo info{};
    cv::Mat bgr;
    guint64 frame_idx = 0;
};

struct _GstCvSynthSrc {
    GstPushSrc parent;
    GstCvSynthPattern pattern;
    gboolean is_live;
    gdouble speed;
    SynthSrcState* state;
};

G_DEFINE_TYPE(GstCvSynthSrc, gst_cv_synth_src, GST_TYPE_PUSH_SRC)

static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_synth_pattern_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_SYNTH_SIEMENS_STAR, "Rotating Siemens star", "siemens-star"},
            {GST_CV_SYNTH_MOTION_TARGET, "Bouncing motion target", "motion-target"},
            {GST_CV_SYNTH_COLOR_BARS, "Animated color bars & luma ramp", "color-bars"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvSynthPattern", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_synth_src_set_property(GObject* obj, guint prop_id, const GValue* value,
                                          GParamSpec* pspec) {
    GstCvSynthSrc* self = GST_CV_SYNTH_SRC(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_PATTERN:
        self->pattern = static_cast<GstCvSynthPattern>(g_value_get_enum(value));
        break;
    case PROP_IS_LIVE:
        self->is_live = g_value_get_boolean(value);
        break;
    case PROP_SPEED:
        self->speed = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_synth_src_get_property(GObject* obj, guint prop_id, GValue* value,
                                          GParamSpec* pspec) {
    GstCvSynthSrc* self = GST_CV_SYNTH_SRC(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_PATTERN:
        g_value_set_enum(value, self->pattern);
        break;
    case PROP_IS_LIVE:
        g_value_set_boolean(value, self->is_live);
        break;
    case PROP_SPEED:
        g_value_set_double(value, self->speed);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_synth_src_start(GstBaseSrc* bsrc) {
    GstCvSynthSrc* self = GST_CV_SYNTH_SRC(bsrc);
    self->state->frame_idx = 0;
    gboolean live = FALSE;
    {
        gstcv::ObjectLock lock(self);
        live = self->is_live;
    }
    gst_base_src_set_live(bsrc, live);
    return TRUE;
}

static GstCaps* gst_cv_synth_src_fixate(GstBaseSrc* bsrc, GstCaps* caps) {
    caps = gst_caps_make_writable(caps);
    GstStructure* st = gst_caps_get_structure(caps, 0);
    gst_structure_fixate_field_nearest_int(st, "width", 640);
    gst_structure_fixate_field_nearest_int(st, "height", 480);
    gst_structure_fixate_field_nearest_fraction(st, "framerate", 30, 1);
    gst_structure_fixate_field_string(st, "format", "BGR");
    return GST_BASE_SRC_CLASS(gst_cv_synth_src_parent_class)->fixate(bsrc, caps);
}

static gboolean gst_cv_synth_src_set_caps(GstBaseSrc* bsrc, GstCaps* caps) {
    GstCvSynthSrc* self = GST_CV_SYNTH_SRC(bsrc);
    if (!gst_video_info_from_caps(&self->state->info, caps)) {
        return FALSE;
    }
    gst_base_src_set_blocksize(bsrc, static_cast<guint>(GST_VIDEO_INFO_SIZE(&self->state->info)));
    GST_INFO_OBJECT(self, "Negotiated %dx%d@%d/%d (%s)", GST_VIDEO_INFO_WIDTH(&self->state->info),
                    GST_VIDEO_INFO_HEIGHT(&self->state->info),
                    GST_VIDEO_INFO_FPS_N(&self->state->info),
                    GST_VIDEO_INFO_FPS_D(&self->state->info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(&self->state->info)));
    return TRUE;
}

static gboolean gst_cv_synth_src_query(GstBaseSrc* bsrc, GstQuery* query) {
    GstCvSynthSrc* self = GST_CV_SYNTH_SRC(bsrc);
    if (GST_QUERY_TYPE(query) == GST_QUERY_LATENCY) {
        const gboolean live = gst_base_src_is_live(bsrc);
        const gint fps_n = std::max(1, GST_VIDEO_INFO_FPS_N(&self->state->info));
        const gint fps_d = std::max(1, GST_VIDEO_INFO_FPS_D(&self->state->info));
        const GstClockTime dur = gst_util_uint64_scale(1, GST_SECOND * static_cast<guint64>(fps_d),
                                                       static_cast<guint64>(fps_n));
        gst_query_set_latency(query, live, live ? dur : 0, live ? dur : GST_CLOCK_TIME_NONE);
        return TRUE;
    }
    return GST_BASE_SRC_CLASS(gst_cv_synth_src_parent_class)->query(bsrc, query);
}

static void gst_cv_synth_src_finalize(GObject* obj) {
    GstCvSynthSrc* self = GST_CV_SYNTH_SRC(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_synth_src_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_synth_src_fill(GstPushSrc* psrc, GstBuffer* buf) {
    GstCvSynthSrc* self = GST_CV_SYNTH_SRC(psrc);

    GstCvSynthPattern pattern = GST_CV_SYNTH_SIEMENS_STAR;
    double speed = 1.0;
    {
        gstcv::ObjectLock lock(self);
        pattern = self->pattern;
        speed = std::clamp(self->speed, 0.0, 5.0);
    }

    auto& st = *self->state;
    const int w = GST_VIDEO_INFO_WIDTH(&st.info);
    const int h = GST_VIDEO_INFO_HEIGHT(&st.info);
    if (w <= 0 || h <= 0) {
        return GST_FLOW_NOT_NEGOTIATED;
    }

    st.bgr.create(h, w, CV_8UC3);
    const double phase = static_cast<double>(st.frame_idx) * 0.06 * speed;

    if (pattern == GST_CV_SYNTH_SIEMENS_STAR) {
        const double cx = w * 0.5;
        const double cy = h * 0.5;
        for (int y = 0; y < h; ++y) {
            auto* row = st.bgr.ptr<cv::Vec3b>(y);
            const double dy = static_cast<double>(y) - cy;
            for (int x = 0; x < w; ++x) {
                const double dx = static_cast<double>(x) - cx;
                const double ang = std::atan2(dy, dx) + phase;
                const double val = 127.5 + 127.5 * std::sin(16.0 * ang);
                const auto v = cv::saturate_cast<uchar>(val);
                row[x] = cv::Vec3b(v, v, v);
            }
        }
    } else if (pattern == GST_CV_SYNTH_MOTION_TARGET) {
        st.bgr.setTo(cv::Scalar(18, 22, 28));
        const int r = std::max(10, std::min(w, h) / 10);
        const int bx = static_cast<int>(w * 0.5 + (w * 0.35) * std::sin(phase));
        const int by = static_cast<int>(h * 0.5 + (h * 0.30) * std::cos(phase * 1.3));
        cv::circle(st.bgr, cv::Point(bx, by), r, cv::Scalar(40, 220, 255), cv::FILLED, cv::LINE_AA);
        cv::circle(st.bgr, cv::Point(bx, by), r / 2, cv::Scalar(255, 255, 255), 2, cv::LINE_AA);
    } else {
        const int shift = static_cast<int>(phase * 40.0) % std::max(1, w);
        const int bar_h = (h * 3) / 4;
        const cv::Vec3b cols[7] = {
            {235, 235, 235}, {0, 235, 235}, {235, 235, 0}, {0, 235, 0},
            {235, 0, 235},   {0, 0, 235},   {235, 0, 0},
        };
        for (int y = 0; y < bar_h; ++y) {
            auto* row = st.bgr.ptr<cv::Vec3b>(y);
            for (int x = 0; x < w; ++x) {
                const int idx = (((x + shift) % w) * 7) / w;
                row[x] = cols[std::clamp(idx, 0, 6)];
            }
        }
        for (int y = bar_h; y < h; ++y) {
            auto* row = st.bgr.ptr<cv::Vec3b>(y);
            for (int x = 0; x < w; ++x) {
                const auto v = static_cast<uchar>((x * 255) / std::max(1, w - 1));
                row[x] = cv::Vec3b(v, v, v);
            }
        }
    }

    GstVideoFrame vf{};
    if (!gst_video_frame_map(&vf, &st.info, buf, GST_MAP_WRITE)) {
        return GST_FLOW_ERROR;
    }
    cv::Mat dst = gstcv::wrap_plane0(&vf);
    if (dst.channels() == 4) {
        dst.setTo(cv::Scalar(0, 0, 0, 255));
    }
    gstcv::from_bgr(st.bgr, dst, GST_VIDEO_INFO_FORMAT(&st.info));
    gst_video_frame_unmap(&vf);

    const auto fps_n = static_cast<guint64>(std::max(1, GST_VIDEO_INFO_FPS_N(&st.info)));
    const auto fps_d = static_cast<guint64>(std::max(1, GST_VIDEO_INFO_FPS_D(&st.info)));
    GST_BUFFER_PTS(buf) = gst_util_uint64_scale(st.frame_idx, GST_SECOND * fps_d, fps_n);
    GST_BUFFER_DURATION(buf) = gst_util_uint64_scale(1, GST_SECOND * fps_d, fps_n);
    GST_BUFFER_OFFSET(buf) = st.frame_idx;
    GST_BUFFER_OFFSET_END(buf) = st.frame_idx + 1;
    ++st.frame_idx;

    return GST_FLOW_OK;
}

static void gst_cv_synth_src_class_init(GstCvSynthSrcClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseSrcClass* bsrc_class = GST_BASE_SRC_CLASS(klass);
    GstPushSrcClass* psrc_class = GST_PUSH_SRC_CLASS(klass);

    gobject_class->set_property = gst_cv_synth_src_set_property;
    gobject_class->get_property = gst_cv_synth_src_get_property;
    gobject_class->finalize = gst_cv_synth_src_finalize;

    g_object_class_install_property(
        gobject_class, PROP_PATTERN,
        g_param_spec_enum("pattern", "Pattern", "Procedural test pattern",
                          GST_TYPE_CV_SYNTH_PATTERN, GST_CV_SYNTH_SIEMENS_STAR,
                          gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_IS_LIVE,
                                    g_param_spec_boolean("is-live", "Is Live",
                                                         "Operate as live clock-paced video source",
                                                         FALSE, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SPEED,
                                    g_param_spec_double("speed", "Speed",
                                                        "Pattern animation speed multiplier", 0.0,
                                                        5.0, 1.0, gstcv::kPropReadWrite));

    gst_element_class_add_static_pad_template(element_class, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Procedural Video Source", "Source/Video",
                               "Generates animated OpenCV calibration and benchmark patterns");

    bsrc_class->start = gst_cv_synth_src_start;
    bsrc_class->fixate = gst_cv_synth_src_fixate;
    bsrc_class->set_caps = gst_cv_synth_src_set_caps;
    bsrc_class->query = gst_cv_synth_src_query;
    psrc_class->fill = gst_cv_synth_src_fill;

    GST_DEBUG_CATEGORY_INIT(gst_cv_synth_src_debug, "cvsynthsrc", 0,
                            "OpenCV procedural video source");
}

static void gst_cv_synth_src_init(GstCvSynthSrc* self) {
    self->pattern = GST_CV_SYNTH_SIEMENS_STAR;
    self->is_live = FALSE;
    self->speed = 1.0;
    gstcv::init_state(self->state);
    gst_base_src_set_format(GST_BASE_SRC(self), GST_FORMAT_TIME);
}

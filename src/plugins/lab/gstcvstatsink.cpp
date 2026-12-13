#include "plugins/lab/gstcvstatsink.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <gst/video/video.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>

GST_DEBUG_CATEGORY_STATIC(gst_cv_stat_sink_debug);
#define GST_CAT_DEFAULT gst_cv_stat_sink_debug

enum {
    PROP_0,
    PROP_MODE,
    PROP_COLS,
    PROP_PRINT_INTERVAL,
    PROP_FRAMES_RENDERED,
    PROP_LAST_HASH,
};

struct StatSinkState {
    GstVideoInfo info{};
    cv::Mat bgr_scratch;
    cv::Mat small;
    std::string ansi_buf;
    std::atomic<guint64> frames_rendered{0};
    std::atomic<guint64> last_hash{0};
};

struct _GstCvStatSink {
    GstVideoSink parent;
    GstCvStatSinkMode mode;
    gint cols;
    gint print_interval;
    StatSinkState* state;
};

G_DEFINE_TYPE(GstCvStatSink, gst_cv_stat_sink, GST_TYPE_VIDEO_SINK)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();

GType gst_cv_stat_sink_mode_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_STAT_SINK_TELEMETRY, "Periodic frame telemetry logging", "telemetry-only"},
            {GST_CV_STAT_SINK_ASCII_ANSI, "24-bit ANSI half-block terminal render", "ascii-ansi"},
            {GST_CV_STAT_SINK_FRAME_HASH, "Deterministic stride-free FNV-1a frame hash",
             "frame-hash"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvStatSinkMode", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static guint64 fnv1a_frame_hash(const cv::Mat& img) noexcept {
    constexpr uint64_t kOffset = 14695981039346656037ULL;
    constexpr uint64_t kPrime = 1099511628211ULL;
    uint64_t h = kOffset;
    const size_t row_bytes = static_cast<size_t>(img.cols) * img.elemSize();
    for (int y = 0; y < img.rows; ++y) {
        const auto* ptr = img.ptr<uint8_t>(y);
        for (size_t i = 0; i < row_bytes; ++i) {
            h ^= static_cast<uint64_t>(ptr[i]);
            h *= kPrime;
        }
    }
    return h;
}

static void gst_cv_stat_sink_set_property(GObject* obj, guint prop_id, const GValue* value,
                                          GParamSpec* pspec) {
    GstCvStatSink* self = GST_CV_STAT_SINK(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        self->mode = static_cast<GstCvStatSinkMode>(g_value_get_enum(value));
        break;
    case PROP_COLS:
        self->cols = g_value_get_int(value);
        break;
    case PROP_PRINT_INTERVAL:
        self->print_interval = g_value_get_int(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_stat_sink_get_property(GObject* obj, guint prop_id, GValue* value,
                                          GParamSpec* pspec) {
    GstCvStatSink* self = GST_CV_STAT_SINK(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        g_value_set_enum(value, self->mode);
        break;
    case PROP_COLS:
        g_value_set_int(value, self->cols);
        break;
    case PROP_PRINT_INTERVAL:
        g_value_set_int(value, self->print_interval);
        break;
    case PROP_FRAMES_RENDERED:
        g_value_set_uint64(value, self->state->frames_rendered.load(std::memory_order_relaxed));
        break;
    case PROP_LAST_HASH:
        g_value_set_uint64(value, self->state->last_hash.load(std::memory_order_relaxed));
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_stat_sink_start(GstBaseSink* bsink) {
    GstCvStatSink* self = GST_CV_STAT_SINK(bsink);
    self->state->frames_rendered.store(0, std::memory_order_relaxed);
    self->state->last_hash.store(0, std::memory_order_relaxed);
    return TRUE;
}

static gboolean gst_cv_stat_sink_set_info(GstVideoSink* vsink, GstCaps* /*caps*/,
                                          const GstVideoInfo* info) {
    GstCvStatSink* self = GST_CV_STAT_SINK(vsink);
    self->state->info = *info;
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(info),
                    GST_VIDEO_INFO_HEIGHT(info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(info)));
    return TRUE;
}

static void gst_cv_stat_sink_finalize(GObject* obj) {
    GstCvStatSink* self = GST_CV_STAT_SINK(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_stat_sink_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_stat_sink_show_frame(GstVideoSink* vsink, GstBuffer* buf) {
    GstCvStatSink* self = GST_CV_STAT_SINK(vsink);

    GstCvStatSinkMode mode = GST_CV_STAT_SINK_TELEMETRY;
    int cols = 80;
    int interval = 30;
    {
        gstcv::ObjectLock lock(self);
        mode = self->mode;
        cols = std::clamp(self->cols, 20, 160);
        interval = std::clamp(self->print_interval, 1, 120);
    }

    auto& st = *self->state;
    GstVideoFrame vf{};
    if (!gst_video_frame_map(&vf, &st.info, buf, GST_MAP_READ)) {
        return GST_FLOW_ERROR;
    }

    cv::Mat img = gstcv::wrap_plane0(&vf);
    if (!img.empty()) {
        const guint64 count = st.frames_rendered.fetch_add(1, std::memory_order_relaxed) + 1;
        const guint64 hash = fnv1a_frame_hash(img);
        st.last_hash.store(hash, std::memory_order_relaxed);

        if (mode == GST_CV_STAT_SINK_ASCII_ANSI) {
            cv::Mat bgr = gstcv::to_bgr(img, GST_VIDEO_INFO_FORMAT(&st.info), st.bgr_scratch);
            if (!bgr.empty()) {
                const int rows = std::max(1, (cols * bgr.rows) / std::max(1, 2 * bgr.cols));
                cv::resize(bgr, st.small, cv::Size(cols, rows * 2), 0.0, 0.0, cv::INTER_AREA);
                st.ansi_buf.clear();
                st.ansi_buf.append("\x1b[H");
                char esc[48];
                for (int r = 0; r < rows; ++r) {
                    const auto* top = st.small.ptr<cv::Vec3b>(r * 2);
                    const auto* bot = st.small.ptr<cv::Vec3b>(r * 2 + 1);
                    for (int c = 0; c < cols; ++c) {
                        const int n = std::snprintf(
                            esc, sizeof(esc), "\x1b[38;2;%u;%u;%um\x1b[48;2;%u;%u;%um\xe2\x96\x80",
                            top[c][2], top[c][1], top[c][0], bot[c][2], bot[c][1], bot[c][0]);
                        if (n > 0) {
                            st.ansi_buf.append(esc, static_cast<size_t>(n));
                        }
                    }
                    st.ansi_buf.append("\x1b[0m\n");
                }
                std::fwrite(st.ansi_buf.data(), 1, st.ansi_buf.size(), stdout);
                std::fflush(stdout);
            }
        } else if (count % static_cast<guint64>(interval) == 0) {
            GST_INFO_OBJECT(self, "frame=%llu pts=%llu hash=0x%016llx",
                            static_cast<unsigned long long>(count),
                            static_cast<unsigned long long>(GST_BUFFER_PTS(buf)),
                            static_cast<unsigned long long>(hash));
        }
    }

    gst_video_frame_unmap(&vf);
    return GST_FLOW_OK;
}

static void gst_cv_stat_sink_class_init(GstCvStatSinkClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseSinkClass* bsink_class = GST_BASE_SINK_CLASS(klass);
    GstVideoSinkClass* vsink_class = GST_VIDEO_SINK_CLASS(klass);

    gobject_class->set_property = gst_cv_stat_sink_set_property;
    gobject_class->get_property = gst_cv_stat_sink_get_property;
    gobject_class->finalize = gst_cv_stat_sink_finalize;

    g_object_class_install_property(
        gobject_class, PROP_MODE,
        g_param_spec_enum("mode", "Mode", "Diagnostic output mode", GST_TYPE_CV_STAT_SINK_MODE,
                          GST_CV_STAT_SINK_TELEMETRY, gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_COLS,
        g_param_spec_int("cols", "Columns", "Terminal width in columns for ascii-ansi mode", 20,
                         160, 80, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_PRINT_INTERVAL,
                                    g_param_spec_int("print-interval", "Print Interval",
                                                     "Log telemetry every N frames", 1, 120, 30,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_FRAMES_RENDERED,
        g_param_spec_uint64("frames-rendered", "Frames Rendered", "Total frames shown", 0,
                            G_MAXUINT64, 0,
                            static_cast<GParamFlags>(G_PARAM_READABLE | G_PARAM_STATIC_STRINGS)));
    g_object_class_install_property(
        gobject_class, PROP_LAST_HASH,
        g_param_spec_uint64("last-hash", "Last Hash", "FNV-1a 64-bit hash of last rendered frame",
                            0, G_MAXUINT64, 0,
                            static_cast<GParamFlags>(G_PARAM_READABLE | G_PARAM_STATIC_STRINGS)));

    gst_element_class_add_static_pad_template(element_class, &sink_template);
    gstcv::set_element_details(element_class, "OpenCV Telemetry & ASCII Video Sink", "Sink/Video",
                               "Diagnostic telemetry, frame hashing, and ANSI terminal video sink");

    bsink_class->start = gst_cv_stat_sink_start;
    vsink_class->set_info = gst_cv_stat_sink_set_info;
    vsink_class->show_frame = gst_cv_stat_sink_show_frame;

    GST_DEBUG_CATEGORY_INIT(gst_cv_stat_sink_debug, "cvstatsink", 0,
                            "OpenCV telemetry and ASCII video sink");
}

static void gst_cv_stat_sink_init(GstCvStatSink* self) {
    self->mode = GST_CV_STAT_SINK_TELEMETRY;
    self->cols = 80;
    self->print_interval = 30;
    gstcv::init_state(self->state);
}

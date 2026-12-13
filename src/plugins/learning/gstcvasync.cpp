#include "plugins/learning/gstcvasync.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <gst/video/video.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

GST_DEBUG_CATEGORY_STATIC(gst_cv_async_debug);
#define GST_CAT_DEFAULT gst_cv_async_debug

enum {
    PROP_0,
    PROP_SIMULATED_WORK_MS,
    PROP_DROP_WHEN_BUSY,
    PROP_REPORTED_LATENCY_MS,
};

struct AsyncState {
    GstVideoInfo info{};
    cv::Mat gray_scratch;
    std::thread worker;
    std::mutex q_mtx;
    std::condition_variable q_cv;
    cv::Mat pending_gray;
    int pending_work_ms = 10;
    bool has_job = false;
    bool busy = false;
    bool stopping = false;
    bool flushing = false;
    std::atomic<double> last_edge_density{0.0};
    std::atomic<guint64> last_work_ms{0};

    void stop_worker() {
        {
            std::scoped_lock lk(q_mtx);
            stopping = true;
            flushing = true;
        }
        q_cv.notify_all();
        if (worker.joinable()) {
            worker.join();
        }
        {
            std::scoped_lock lk(q_mtx);
            stopping = false;
            flushing = false;
            has_job = false;
            busy = false;
        }
    }

    ~AsyncState() { stop_worker(); }
};

struct _GstCvAsync {
    GstBaseTransform parent;
    gint simulated_work_ms;
    gboolean drop_when_busy;
    AsyncState* state;
};

G_DEFINE_TYPE(GstCvAsync, gst_cv_async, GST_TYPE_BASE_TRANSFORM)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

static void worker_loop(AsyncState* st) {
    cv::Mat edges;
    while (true) {
        cv::Mat job;
        int work_ms = 0;
        {
            std::unique_lock<std::mutex> lk(st->q_mtx);
            st->q_cv.wait(lk, [st]() { return st->stopping || st->has_job; });
            if (st->stopping) {
                break;
            }
            job = std::move(st->pending_gray);
            work_ms = st->pending_work_ms;
            st->has_job = false;
            st->busy = true;
        }

        const auto t0 = std::chrono::steady_clock::now();
        if (!job.empty()) {
            cv::Canny(job, edges, 60.0, 150.0);
            const double density = static_cast<double>(cv::countNonZero(edges)) /
                                   std::max(1.0, static_cast<double>(edges.total()));
            st->last_edge_density.store(density, std::memory_order_relaxed);
        }
        if (work_ms > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(work_ms));
        }
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - t0)
                                 .count();
        st->last_work_ms.store(static_cast<guint64>(std::max<long long>(0, elapsed)),
                               std::memory_order_relaxed);

        {
            std::scoped_lock lk(st->q_mtx);
            st->busy = false;
        }
        st->q_cv.notify_all();
    }
}

static void gst_cv_async_set_property(GObject* obj, guint prop_id, const GValue* value,
                                      GParamSpec* pspec) {
    GstCvAsync* self = GST_CV_ASYNC(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_SIMULATED_WORK_MS:
        self->simulated_work_ms = g_value_get_int(value);
        break;
    case PROP_DROP_WHEN_BUSY:
        self->drop_when_busy = g_value_get_boolean(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_async_get_property(GObject* obj, guint prop_id, GValue* value,
                                      GParamSpec* pspec) {
    GstCvAsync* self = GST_CV_ASYNC(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_SIMULATED_WORK_MS:
        g_value_set_int(value, self->simulated_work_ms);
        break;
    case PROP_DROP_WHEN_BUSY:
        g_value_set_boolean(value, self->drop_when_busy);
        break;
    case PROP_REPORTED_LATENCY_MS:
        g_value_set_uint64(value, self->state->last_work_ms.load(std::memory_order_relaxed));
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_async_start(GstBaseTransform* trans) {
    GstCvAsync* self = GST_CV_ASYNC(trans);
    auto& st = *self->state;
    st.stop_worker();
    st.worker = std::thread(worker_loop, &st);
    return TRUE;
}

static gboolean gst_cv_async_stop(GstBaseTransform* trans) {
    GstCvAsync* self = GST_CV_ASYNC(trans);
    self->state->stop_worker();
    return TRUE;
}

static gboolean gst_cv_async_set_caps(GstBaseTransform* trans, GstCaps* incaps,
                                      GstCaps* /*outcaps*/) {
    GstCvAsync* self = GST_CV_ASYNC(trans);
    return gst_video_info_from_caps(&self->state->info, incaps) ? TRUE : FALSE;
}

static gboolean gst_cv_async_sink_event(GstBaseTransform* trans, GstEvent* event) {
    GstCvAsync* self = GST_CV_ASYNC(trans);
    if (GST_EVENT_TYPE(event) == GST_EVENT_FLUSH_START) {
        {
            std::scoped_lock lk(self->state->q_mtx);
            self->state->flushing = true;
        }
        self->state->q_cv.notify_all();
    } else if (GST_EVENT_TYPE(event) == GST_EVENT_FLUSH_STOP) {
        std::scoped_lock lk(self->state->q_mtx);
        self->state->flushing = false;
    }
    return GST_BASE_TRANSFORM_CLASS(gst_cv_async_parent_class)->sink_event(trans, event);
}

static gboolean gst_cv_async_query(GstBaseTransform* trans, GstPadDirection direction,
                                   GstQuery* query) {
    GstCvAsync* self = GST_CV_ASYNC(trans);
    const gboolean ret =
        GST_BASE_TRANSFORM_CLASS(gst_cv_async_parent_class)->query(trans, direction, query);
    if (ret && GST_QUERY_TYPE(query) == GST_QUERY_LATENCY) {
        gboolean live = FALSE;
        GstClockTime min_lat = 0;
        GstClockTime max_lat = GST_CLOCK_TIME_NONE;
        gst_query_parse_latency(query, &live, &min_lat, &max_lat);

        int work_ms = 10;
        {
            gstcv::ObjectLock lock(self);
            work_ms = std::clamp(self->simulated_work_ms, 0, 200);
        }
        const GstClockTime own = static_cast<GstClockTime>(work_ms) * GST_MSECOND;
        min_lat += own;
        if (GST_CLOCK_TIME_IS_VALID(max_lat)) {
            max_lat += own;
        }
        gst_query_set_latency(query, live, min_lat, max_lat);
    }
    return ret;
}

static void gst_cv_async_finalize(GObject* obj) {
    GstCvAsync* self = GST_CV_ASYNC(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_async_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_async_transform_ip(GstBaseTransform* trans, GstBuffer* buf) {
    GstCvAsync* self = GST_CV_ASYNC(trans);

    int work_ms = 10;
    bool drop_busy = true;
    {
        gstcv::ObjectLock lock(self);
        work_ms = std::clamp(self->simulated_work_ms, 0, 200);
        drop_busy = (self->drop_when_busy != FALSE);
    }

    auto& st = *self->state;
    GstVideoFrame vf{};
    if (!gst_video_frame_map(&vf, &st.info, buf, GST_MAP_READ)) {
        return GST_FLOW_ERROR;
    }
    cv::Mat gray = gstcv::extract_grayscale(&vf, st.gray_scratch);
    cv::Mat cloned = gray.empty() ? cv::Mat() : gray.clone();
    gst_video_frame_unmap(&vf);

    if (!cloned.empty()) {
        std::unique_lock<std::mutex> lk(st.q_mtx);
        if (!drop_busy) {
            st.q_cv.wait(
                lk, [&st]() { return (!st.busy && !st.has_job) || st.stopping || st.flushing; });
        }
        if (!st.stopping && !st.flushing && (!drop_busy || (!st.busy && !st.has_job))) {
            st.pending_gray = std::move(cloned);
            st.pending_work_ms = work_ms;
            st.has_job = true;
            lk.unlock();
            st.q_cv.notify_one();
        }
    }

    return GST_FLOW_OK;
}

static void gst_cv_async_class_init(GstCvAsyncClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);

    gobject_class->set_property = gst_cv_async_set_property;
    gobject_class->get_property = gst_cv_async_get_property;
    gobject_class->finalize = gst_cv_async_finalize;

    g_object_class_install_property(
        gobject_class, PROP_SIMULATED_WORK_MS,
        g_param_spec_int("simulated-work-ms", "Simulated Work (ms)",
                         "Artificial background worker compute time in milliseconds", 0, 200, 10,
                         gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_DROP_WHEN_BUSY,
        g_param_spec_boolean("drop-when-busy", "Drop When Busy",
                             "Skip submitting frame to worker when worker is busy", TRUE,
                             gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_REPORTED_LATENCY_MS,
        g_param_spec_uint64("reported-latency-ms", "Reported Latency (ms)",
                            "Last measured background worker duration in milliseconds", 0,
                            G_MAXUINT64, 0,
                            static_cast<GParamFlags>(G_PARAM_READABLE | G_PARAM_STATIC_STRINGS)));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Async Worker & Latency Monitor",
                               "Filter/Effect/Video/Telemetry",
                               "Offloads CV analysis to a worker thread and reports latency");

    base_class->start = gst_cv_async_start;
    base_class->stop = gst_cv_async_stop;
    base_class->set_caps = gst_cv_async_set_caps;
    base_class->sink_event = gst_cv_async_sink_event;
    base_class->query = gst_cv_async_query;
    base_class->transform_ip = gst_cv_async_transform_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_async_debug, "cvasync", 0,
                            "OpenCV async worker and latency monitor");
}

static void gst_cv_async_init(GstCvAsync* self) {
    self->simulated_work_ms = 10;
    self->drop_when_busy = TRUE;
    gstcv::init_state(self->state);
    gst_base_transform_set_in_place(GST_BASE_TRANSFORM(self), TRUE);
}

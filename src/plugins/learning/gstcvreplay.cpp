#include "plugins/learning/gstcvreplay.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/gst_raii.hpp"

#include <algorithm>
#include <cstring>
#include <deque>

GST_DEBUG_CATEGORY_STATIC(gst_cv_replay_debug);
#define GST_CAT_DEFAULT gst_cv_replay_debug

enum {
    PROP_0,
    PROP_MODE,
    PROP_BUFFER_FRAMES,
};

struct ReplayState {
    std::deque<GstBuffer*> ring;
    size_t replay_idx = 0;

    void clear_ring() noexcept {
        for (GstBuffer* b : ring) {
            gst_buffer_unref(b);
        }
        ring.clear();
        replay_idx = 0;
    }

    ~ReplayState() { clear_ring(); }
};

struct _GstCvReplay {
    GstBaseTransform parent;
    GstCvReplayMode mode;
    gint buffer_frames;
    ReplayState* state;
};

G_DEFINE_TYPE(GstCvReplay, gst_cv_replay, GST_TYPE_BASE_TRANSFORM)

static GstStaticPadTemplate sink_template =
    GST_STATIC_PAD_TEMPLATE("sink", GST_PAD_SINK, GST_PAD_ALWAYS, GST_STATIC_CAPS("video/x-raw"));
static GstStaticPadTemplate src_template =
    GST_STATIC_PAD_TEMPLATE("src", GST_PAD_SRC, GST_PAD_ALWAYS, GST_STATIC_CAPS("video/x-raw"));

GType gst_cv_replay_mode_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_REPLAY_LIVE, "Live pass-through while recording ring", "live"},
            {GST_CV_REPLAY_FREEZE, "Freeze last recorded frame", "freeze"},
            {GST_CV_REPLAY_LOOP, "Loop over recorded ring buffer", "loop-replay"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvReplayMode", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_replay_set_property(GObject* obj, guint prop_id, const GValue* value,
                                       GParamSpec* pspec) {
    GstCvReplay* self = GST_CV_REPLAY(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        self->mode = static_cast<GstCvReplayMode>(g_value_get_enum(value));
        break;
    case PROP_BUFFER_FRAMES:
        self->buffer_frames = g_value_get_int(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_replay_get_property(GObject* obj, guint prop_id, GValue* value,
                                       GParamSpec* pspec) {
    GstCvReplay* self = GST_CV_REPLAY(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        g_value_set_enum(value, self->mode);
        break;
    case PROP_BUFFER_FRAMES:
        g_value_set_int(value, self->buffer_frames);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_replay_sink_event(GstBaseTransform* trans, GstEvent* event) {
    if (GST_EVENT_TYPE(event) == GST_EVENT_FLUSH_STOP) {
        GstCvReplay* self = GST_CV_REPLAY(trans);
        self->state->clear_ring();
    }
    return GST_BASE_TRANSFORM_CLASS(gst_cv_replay_parent_class)->sink_event(trans, event);
}

static gboolean gst_cv_replay_stop(GstBaseTransform* trans) {
    GstCvReplay* self = GST_CV_REPLAY(trans);
    self->state->clear_ring();
    return TRUE;
}

static void gst_cv_replay_finalize(GObject* obj) {
    GstCvReplay* self = GST_CV_REPLAY(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_replay_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_replay_transform(GstBaseTransform* trans, GstBuffer* inbuf,
                                             GstBuffer* outbuf) {
    GstCvReplay* self = GST_CV_REPLAY(trans);

    GstCvReplayMode mode = GST_CV_REPLAY_LIVE;
    size_t max_frames = 45;
    {
        gstcv::ObjectLock lock(self);
        mode = self->mode;
        max_frames = static_cast<size_t>(std::clamp(self->buffer_frames, 5, 120));
    }

    auto& st = *self->state;
    GstBuffer* src_buf = inbuf;

    if (mode == GST_CV_REPLAY_LIVE) {
        GstBuffer* copy = gst_buffer_copy_deep(inbuf);
        if (copy != nullptr) {
            st.ring.push_back(copy);
            while (st.ring.size() > max_frames) {
                gst_buffer_unref(st.ring.front());
                st.ring.pop_front();
            }
        }
        st.replay_idx = 0;
        src_buf = inbuf;
    } else if (mode == GST_CV_REPLAY_FREEZE) {
        if (!st.ring.empty()) {
            src_buf = st.ring.back();
        }
    } else if (mode == GST_CV_REPLAY_LOOP) {
        if (!st.ring.empty()) {
            src_buf = st.ring[st.replay_idx % st.ring.size()];
            ++st.replay_idx;
        }
    }

    GstMapInfo in_map{};
    GstMapInfo out_map{};
    if (!gst_buffer_map(src_buf, &in_map, GST_MAP_READ)) {
        return GST_FLOW_ERROR;
    }
    if (!gst_buffer_map(outbuf, &out_map, GST_MAP_WRITE)) {
        gst_buffer_unmap(src_buf, &in_map);
        return GST_FLOW_ERROR;
    }
    std::memcpy(out_map.data, in_map.data, std::min(in_map.size, out_map.size));
    gst_buffer_unmap(outbuf, &out_map);
    gst_buffer_unmap(src_buf, &in_map);

    return GST_FLOW_OK;
}

static void gst_cv_replay_class_init(GstCvReplayClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);

    gobject_class->set_property = gst_cv_replay_set_property;
    gobject_class->get_property = gst_cv_replay_get_property;
    gobject_class->finalize = gst_cv_replay_finalize;

    g_object_class_install_property(
        gobject_class, PROP_MODE,
        g_param_spec_enum("mode", "Mode", "Live recording, freeze, or loop replay",
                          GST_TYPE_CV_REPLAY_MODE, GST_CV_REPLAY_LIVE, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_BUFFER_FRAMES,
                                    g_param_spec_int("buffer-frames", "Buffer Frames",
                                                     "Maximum frames kept in ring buffer", 5, 120,
                                                     45, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Temporal Ring-Buffer Replay",
                               "Filter/Effect/Video/Time",
                               "Format-agnostic ring buffer for instant freeze and loop replay");

    base_class->sink_event = gst_cv_replay_sink_event;
    base_class->stop = gst_cv_replay_stop;
    base_class->transform = gst_cv_replay_transform;

    GST_DEBUG_CATEGORY_INIT(gst_cv_replay_debug, "cvreplay", 0,
                            "OpenCV temporal ring-buffer replay filter");
}

static void gst_cv_replay_init(GstCvReplay* self) {
    self->mode = GST_CV_REPLAY_LIVE;
    self->buffer_frames = 45;
    gstcv::init_state(self->state);
    gst_base_transform_set_in_place(GST_BASE_TRANSFORM(self), FALSE);
}

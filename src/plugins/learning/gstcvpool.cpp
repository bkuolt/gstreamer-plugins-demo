#include "plugins/learning/gstcvpool.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/gst_raii.hpp"

#include <gst/video/video.h>

#include <algorithm>
#include <atomic>

GST_DEBUG_CATEGORY_STATIC(gst_cv_pool_debug);
#define GST_CAT_DEFAULT gst_cv_pool_debug

// ---------------------------------------------------------------------------
// Internal custom GstBufferPool subclass (kept local to .cpp)
// ---------------------------------------------------------------------------
struct GstCvAlignedBufferPool {
    GstBufferPool parent;
    std::atomic<guint64>* alloc_counter;
    std::atomic<guint64>* acquire_counter;
};

struct GstCvAlignedBufferPoolClass {
    GstBufferPoolClass parent_class;
};

G_DEFINE_TYPE(GstCvAlignedBufferPool, gst_cv_aligned_buffer_pool, GST_TYPE_BUFFER_POOL)

static GstFlowReturn gst_cv_aligned_buffer_pool_alloc_buffer(GstBufferPool* pool,
                                                             GstBuffer** buffer,
                                                             GstBufferPoolAcquireParams* params) {
    auto* self = reinterpret_cast<GstCvAlignedBufferPool*>(pool);
    const GstFlowReturn ret = GST_BUFFER_POOL_CLASS(gst_cv_aligned_buffer_pool_parent_class)
                                  ->alloc_buffer(pool, buffer, params);
    if (ret == GST_FLOW_OK && self->alloc_counter != nullptr) {
        self->alloc_counter->fetch_add(1, std::memory_order_relaxed);
    }
    return ret;
}

static GstFlowReturn gst_cv_aligned_buffer_pool_acquire_buffer(GstBufferPool* pool,
                                                               GstBuffer** buffer,
                                                               GstBufferPoolAcquireParams* params) {
    auto* self = reinterpret_cast<GstCvAlignedBufferPool*>(pool);
    const GstFlowReturn ret = GST_BUFFER_POOL_CLASS(gst_cv_aligned_buffer_pool_parent_class)
                                  ->acquire_buffer(pool, buffer, params);
    if (ret == GST_FLOW_OK && self->acquire_counter != nullptr) {
        self->acquire_counter->fetch_add(1, std::memory_order_relaxed);
    }
    return ret;
}

static void gst_cv_aligned_buffer_pool_class_init(GstCvAlignedBufferPoolClass* klass) {
    GstBufferPoolClass* pool_class = GST_BUFFER_POOL_CLASS(klass);
    pool_class->alloc_buffer = gst_cv_aligned_buffer_pool_alloc_buffer;
    pool_class->acquire_buffer = gst_cv_aligned_buffer_pool_acquire_buffer;
}

static void gst_cv_aligned_buffer_pool_init(GstCvAlignedBufferPool* self) {
    self->alloc_counter = nullptr;
    self->acquire_counter = nullptr;
}

// ---------------------------------------------------------------------------
// GstCvPool element
// ---------------------------------------------------------------------------
enum {
    PROP_0,
    PROP_ALIGNMENT,
    PROP_MIN_BUFFERS,
    PROP_MAX_BUFFERS,
    PROP_ALLOC_COUNT,
    PROP_ACQUIRE_COUNT,
};

struct PoolState {
    GstVideoInfo info{};
    std::atomic<guint64> alloc_count{0};
    std::atomic<guint64> acquire_count{0};
};

struct _GstCvPool {
    GstBaseTransform parent;
    GstCvPoolAlignment alignment;
    guint min_buffers;
    guint max_buffers;
    PoolState* state;
};

G_DEFINE_TYPE(GstCvPool, gst_cv_pool, GST_TYPE_BASE_TRANSFORM)

static GstStaticPadTemplate sink_template = GST_STATIC_PAD_TEMPLATE(
    "sink", GST_PAD_SINK, GST_PAD_ALWAYS,
    GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA, I420, NV12 }")));
static GstStaticPadTemplate src_template = GST_STATIC_PAD_TEMPLATE(
    "src", GST_PAD_SRC, GST_PAD_ALWAYS,
    GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA, I420, NV12 }")));

GType gst_cv_pool_alignment_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_POOL_ALIGN_16, "16-byte alignment", "16"},
            {GST_CV_POOL_ALIGN_32, "32-byte alignment", "32"},
            {GST_CV_POOL_ALIGN_64, "64-byte alignment", "64"},
            {GST_CV_POOL_ALIGN_128, "128-byte alignment", "128"},
            {GST_CV_POOL_ALIGN_256, "256-byte alignment", "256"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvPoolAlignment", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_pool_set_property(GObject* obj, guint prop_id, const GValue* value,
                                     GParamSpec* pspec) {
    GstCvPool* self = GST_CV_POOL(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_ALIGNMENT:
        self->alignment = static_cast<GstCvPoolAlignment>(g_value_get_enum(value));
        break;
    case PROP_MIN_BUFFERS:
        self->min_buffers = g_value_get_uint(value);
        break;
    case PROP_MAX_BUFFERS:
        self->max_buffers = g_value_get_uint(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_pool_get_property(GObject* obj, guint prop_id, GValue* value,
                                     GParamSpec* pspec) {
    GstCvPool* self = GST_CV_POOL(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_ALIGNMENT:
        g_value_set_enum(value, self->alignment);
        break;
    case PROP_MIN_BUFFERS:
        g_value_set_uint(value, self->min_buffers);
        break;
    case PROP_MAX_BUFFERS:
        g_value_set_uint(value, self->max_buffers);
        break;
    case PROP_ALLOC_COUNT:
        g_value_set_uint64(value, self->state->alloc_count.load(std::memory_order_relaxed));
        break;
    case PROP_ACQUIRE_COUNT:
        g_value_set_uint64(value, self->state->acquire_count.load(std::memory_order_relaxed));
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_pool_set_caps(GstBaseTransform* trans, GstCaps* incaps,
                                     GstCaps* /*outcaps*/) {
    GstCvPool* self = GST_CV_POOL(trans);
    if (!gst_video_info_from_caps(&self->state->info, incaps)) {
        GST_ERROR_OBJECT(self, "Failed to parse video info from caps");
        return FALSE;
    }
    return TRUE;
}

static gboolean gst_cv_pool_decide_allocation(GstBaseTransform* trans, GstQuery* query) {
    GstCvPool* self = GST_CV_POOL(trans);

    guint alignment = 64;
    guint min_bufs = 4;
    guint max_bufs = 8;
    {
        gstcv::ObjectLock lock(self);
        alignment = static_cast<guint>(self->alignment);
        min_bufs = std::clamp(self->min_buffers, 1U, 16U);
        max_bufs = self->max_buffers;
    }

    GstCaps* outcaps = nullptr;
    gst_query_parse_allocation(query, &outcaps, nullptr);
    GstVideoInfo info{};
    if (outcaps == nullptr || !gst_video_info_from_caps(&info, outcaps)) {
        return GST_BASE_TRANSFORM_CLASS(gst_cv_pool_parent_class)->decide_allocation(trans, query);
    }

    const auto size = static_cast<guint>(GST_VIDEO_INFO_SIZE(&info));
    const guint eff_max = (max_bufs > 0U) ? std::max(min_bufs, max_bufs) : 0U;

    auto* pool =
        static_cast<GstBufferPool*>(g_object_new(gst_cv_aligned_buffer_pool_get_type(), nullptr));
    auto* aligned_pool = reinterpret_cast<GstCvAlignedBufferPool*>(pool);
    aligned_pool->alloc_counter = &self->state->alloc_count;
    aligned_pool->acquire_counter = &self->state->acquire_count;

    GstStructure* config = gst_buffer_pool_get_config(pool);
    gst_buffer_pool_config_set_params(config, outcaps, size, min_bufs, eff_max);

    GstAllocationParams alloc_params{};
    gst_allocation_params_init(&alloc_params);
    alloc_params.align = static_cast<gsize>(alignment - 1U);
    gst_buffer_pool_config_set_allocator(config, nullptr, &alloc_params);
    gst_buffer_pool_set_config(pool, config);

    if (gst_query_get_n_allocation_pools(query) > 0) {
        gst_query_set_nth_allocation_pool(query, 0, pool, size, min_bufs, eff_max);
    } else {
        gst_query_add_allocation_pool(query, pool, size, min_bufs, eff_max);
    }
    gst_object_unref(pool);

    GST_INFO_OBJECT(self, "Configured aligned pool: align=%u min=%u max=%u size=%u", alignment,
                    min_bufs, eff_max, size);
    return GST_BASE_TRANSFORM_CLASS(gst_cv_pool_parent_class)->decide_allocation(trans, query);
}

static void gst_cv_pool_finalize(GObject* obj) {
    GstCvPool* self = GST_CV_POOL(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_pool_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_pool_transform(GstBaseTransform* trans, GstBuffer* inbuf,
                                           GstBuffer* outbuf) {
    GstCvPool* self = GST_CV_POOL(trans);
    GstVideoFrame in_vf{};
    GstVideoFrame out_vf{};
    if (!gst_video_frame_map(&in_vf, &self->state->info, inbuf, GST_MAP_READ)) {
        return GST_FLOW_ERROR;
    }
    if (!gst_video_frame_map(&out_vf, &self->state->info, outbuf, GST_MAP_WRITE)) {
        gst_video_frame_unmap(&in_vf);
        return GST_FLOW_ERROR;
    }
    const gboolean ok = gst_video_frame_copy(&out_vf, &in_vf);
    gst_video_frame_unmap(&out_vf);
    gst_video_frame_unmap(&in_vf);
    return ok ? GST_FLOW_OK : GST_FLOW_ERROR;
}

static void gst_cv_pool_class_init(GstCvPoolClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);

    gobject_class->set_property = gst_cv_pool_set_property;
    gobject_class->get_property = gst_cv_pool_get_property;
    gobject_class->finalize = gst_cv_pool_finalize;

    g_object_class_install_property(
        gobject_class, PROP_ALIGNMENT,
        g_param_spec_enum("alignment", "Alignment", "Power-of-two buffer memory alignment in bytes",
                          GST_TYPE_CV_POOL_ALIGNMENT, GST_CV_POOL_ALIGN_64, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_MIN_BUFFERS,
                                    g_param_spec_uint("min-buffers", "Min Buffers",
                                                      "Minimum preallocated pool buffers", 1, 16, 4,
                                                      gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_MAX_BUFFERS,
                                    g_param_spec_uint("max-buffers", "Max Buffers",
                                                      "Maximum pool buffers (0 = unlimited)", 0, 32,
                                                      8, gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_ALLOC_COUNT,
        g_param_spec_uint64("alloc-count", "Alloc Count", "Number of pool buffer allocations", 0,
                            G_MAXUINT64, 0,
                            static_cast<GParamFlags>(G_PARAM_READABLE | G_PARAM_STATIC_STRINGS)));
    g_object_class_install_property(
        gobject_class, PROP_ACQUIRE_COUNT,
        g_param_spec_uint64("acquire-count", "Acquire Count", "Number of pool buffer acquisitions",
                            0, G_MAXUINT64, 0,
                            static_cast<GParamFlags>(G_PARAM_READABLE | G_PARAM_STATIC_STRINGS)));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Aligned Buffer Pool",
                               "Filter/Video/Telemetry",
                               "Custom aligned GstBufferPool allocation and reuse inspector");

    base_class->set_caps = gst_cv_pool_set_caps;
    base_class->decide_allocation = gst_cv_pool_decide_allocation;
    base_class->transform = gst_cv_pool_transform;

    GST_DEBUG_CATEGORY_INIT(gst_cv_pool_debug, "cvpool", 0, "OpenCV custom aligned GstBufferPool");
}

static void gst_cv_pool_init(GstCvPool* self) {
    self->alignment = GST_CV_POOL_ALIGN_64;
    self->min_buffers = 4;
    self->max_buffers = 8;
    gstcv::init_state(self->state);
    gst_base_transform_set_in_place(GST_BASE_TRANSFORM(self), FALSE);
}

#include "plugins/studio/gstcvglitch.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cstdint>

GST_DEBUG_CATEGORY_STATIC(gst_cv_glitch_debug);
#define GST_CAT_DEFAULT gst_cv_glitch_debug

enum {
    PROP_0,
    PROP_CHROMA_SHIFT,
    PROP_SLICE_INTENSITY,
    PROP_SCANLINES,
};

struct GlitchState {
    uint64_t frame_idx = 0;
    cv::Mat bgr_scratch;
    cv::Mat copy;
};

struct _GstCvGlitch {
    GstVideoFilter parent;
    gint chroma_shift;
    gdouble slice_intensity;
    gboolean scanlines;
    GlitchState* state;
};

G_DEFINE_TYPE(GstCvGlitch, gst_cv_glitch, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

static void gst_cv_glitch_set_property(GObject* obj, guint prop_id, const GValue* value,
                                       GParamSpec* pspec) {
    GstCvGlitch* self = GST_CV_GLITCH(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_CHROMA_SHIFT:
        self->chroma_shift = g_value_get_int(value);
        break;
    case PROP_SLICE_INTENSITY:
        self->slice_intensity = g_value_get_double(value);
        break;
    case PROP_SCANLINES:
        self->scanlines = g_value_get_boolean(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_glitch_get_property(GObject* obj, guint prop_id, GValue* value,
                                       GParamSpec* pspec) {
    GstCvGlitch* self = GST_CV_GLITCH(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_CHROMA_SHIFT:
        g_value_set_int(value, self->chroma_shift);
        break;
    case PROP_SLICE_INTENSITY:
        g_value_set_double(value, self->slice_intensity);
        break;
    case PROP_SCANLINES:
        g_value_set_boolean(value, self->scanlines);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_glitch_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                       GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                       GstVideoInfo* /*out_info*/
) {
    GstCvGlitch* self = GST_CV_GLITCH(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_glitch_finalize(GObject* obj) {
    GstCvGlitch* self = GST_CV_GLITCH(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_glitch_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_glitch_transform_frame_ip(GstVideoFilter* filter,
                                                      GstVideoFrame* frame) {
    GstCvGlitch* self = GST_CV_GLITCH(filter);

    int req_shift = 8;
    double slice_intensity = 0.35;
    gboolean scanlines = TRUE;
    {
        gstcv::ObjectLock lock(self);
        req_shift = self->chroma_shift;
        slice_intensity = self->slice_intensity;
        scanlines = self->scanlines;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);
    bgr.copyTo(self->state->copy);

    const int shift = std::clamp(req_shift, 0, std::max(0, bgr.cols / 4 - 1));
    if (shift > 0) {
        for (int y = 0; y < bgr.rows; ++y) {
            const auto* srow = self->state->copy.ptr<cv::Vec3b>(y);
            auto* drow = bgr.ptr<cv::Vec3b>(y);
            for (int x = 0; x < bgr.cols; ++x) {
                const int xl = std::max(0, x - shift);
                const int xr = std::min(bgr.cols - 1, x + shift);
                drow[x][0] = srow[xl][0];
                drow[x][1] = srow[x][1];
                drow[x][2] = srow[xr][2];
            }
        }
    }

    auto h = static_cast<uint32_t>(++self->state->frame_idx * 2654435761U);
    if (slice_intensity > 0.01 && bgr.rows >= 16 && bgr.cols >= 16) {
        const int num_slices = 2 + static_cast<int>(slice_intensity * 3.0);
        const int max_dx = std::max(1, static_cast<int>(bgr.cols * 0.12 * slice_intensity));
        bgr.copyTo(self->state->copy);
        for (int s = 0; s < num_slices; ++s) {
            h = h * 1664525U + 1013904223U;
            const int y0 = static_cast<int>(h % static_cast<uint32_t>(bgr.rows));
            const int band_h = std::min(bgr.rows - y0, 4 + static_cast<int>((h >> 8) % 14U));
            const int dx =
                static_cast<int>((h >> 16) % static_cast<uint32_t>(2 * max_dx + 1)) - max_dx;
            for (int y = y0; y < y0 + band_h; ++y) {
                const auto* srow = self->state->copy.ptr<cv::Vec3b>(y);
                auto* drow = bgr.ptr<cv::Vec3b>(y);
                for (int x = 0; x < bgr.cols; ++x) {
                    const int sx = (x + dx + bgr.cols) % bgr.cols;
                    drow[x] = srow[sx];
                }
            }
        }
    }

    if (scanlines) {
        for (int y = 0; y < bgr.rows; y += 3) {
            bgr.row(y) *= 0.78;
        }
    }

    gstcv::from_bgr(bgr, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_glitch_class_init(GstCvGlitchClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_glitch_set_property;
    gobject_class->get_property = gst_cv_glitch_get_property;
    gobject_class->finalize = gst_cv_glitch_finalize;

    g_object_class_install_property(
        gobject_class, PROP_CHROMA_SHIFT,
        g_param_spec_int("chroma-shift", "Chroma Shift",
                         "Horizontal R/B chromatic aberration shift in pixels", 0, 30, 8,
                         gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SLICE_INTENSITY,
                                    g_param_spec_double("slice-intensity", "Slice Intensity",
                                                        "Horizontal glitch slice intensity", 0.0,
                                                        1.0, 0.35, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SCANLINES,
                                    g_param_spec_boolean("scanlines", "Scanlines",
                                                         "Darken every 3rd row", TRUE,
                                                         gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV Cyberpunk Glitch", "Filter/Effect/Video/FX",
        "Chromatic aberration shift, horizontal row slicing, and CRT scanlines");

    vfilter_class->set_info = gst_cv_glitch_set_info;
    vfilter_class->transform_frame_ip = gst_cv_glitch_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_glitch_debug, "cvglitch", 0, "OpenCV cyberpunk glitch filter");
}

static void gst_cv_glitch_init(GstCvGlitch* self) {
    self->chroma_shift = 8;
    self->slice_intensity = 0.35;
    self->scanlines = TRUE;
    gstcv::init_state(self->state);
}

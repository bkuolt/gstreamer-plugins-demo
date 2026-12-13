#include "plugins/studio/gstcvhalftone.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>

GST_DEBUG_CATEGORY_STATIC(gst_cv_halftone_debug);
#define GST_CAT_DEFAULT gst_cv_halftone_debug

enum {
    PROP_0,
    PROP_STYLE,
    PROP_BLOCK_SIZE,
};

struct HalftoneState {
    cv::Mat bgr_scratch;
    cv::Mat small;
    cv::Mat canvas;
};

struct _GstCvHalftone {
    GstVideoFilter parent;
    GstCvHalftoneStyle style;
    gint block_size;
    HalftoneState* state;
};

G_DEFINE_TYPE(GstCvHalftone, gst_cv_halftone, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_halftone_style_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_HALFTONE_PIXELATE, "Mosaic pixelate", "pixelate"},
            {GST_CV_HALFTONE_DOTS, "Dot-matrix halftone", "dots"},
            {GST_CV_HALFTONE_BLOCKS, "Pixel blocks with dark grid", "blocks"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvHalftoneStyle", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_halftone_set_property(GObject* obj, guint prop_id, const GValue* value,
                                         GParamSpec* pspec) {
    GstCvHalftone* self = GST_CV_HALFTONE(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_STYLE:
        self->style = static_cast<GstCvHalftoneStyle>(g_value_get_enum(value));
        break;
    case PROP_BLOCK_SIZE:
        self->block_size = g_value_get_int(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_halftone_get_property(GObject* obj, guint prop_id, GValue* value,
                                         GParamSpec* pspec) {
    GstCvHalftone* self = GST_CV_HALFTONE(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_STYLE:
        g_value_set_enum(value, self->style);
        break;
    case PROP_BLOCK_SIZE:
        g_value_set_int(value, self->block_size);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_halftone_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                         GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                         GstVideoInfo* /*out_info*/
) {
    GstCvHalftone* self = GST_CV_HALFTONE(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_halftone_finalize(GObject* obj) {
    GstCvHalftone* self = GST_CV_HALFTONE(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_halftone_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_halftone_transform_frame_ip(GstVideoFilter* filter,
                                                        GstVideoFrame* frame) {
    GstCvHalftone* self = GST_CV_HALFTONE(filter);

    GstCvHalftoneStyle style = GST_CV_HALFTONE_PIXELATE;
    int b = 12;
    {
        gstcv::ObjectLock lock(self);
        style = self->style;
        b = std::clamp(self->block_size, 4, 48);
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);

    if (style == GST_CV_HALFTONE_DOTS) {
        self->state->canvas.create(bgr.size(), CV_8UC3);
        self->state->canvas.setTo(cv::Scalar(14, 16, 20));
        const int max_r = std::max(1, b / 2);
        for (int y = b / 2; y < bgr.rows; y += b) {
            const auto* row = bgr.ptr<cv::Vec3b>(y);
            for (int x = b / 2; x < bgr.cols; x += b) {
                const cv::Vec3b px = row[x];
                const double luma = (0.114 * px[0] + 0.587 * px[1] + 0.299 * px[2]) / 255.0;
                const int r = std::max(1, static_cast<int>(max_r * luma));
                cv::circle(self->state->canvas, {x, y}, r, cv::Scalar(px[0], px[1], px[2]),
                           cv::FILLED);
            }
        }
        self->state->canvas.copyTo(bgr);
    } else {
        const cv::Size low(std::max(1, bgr.cols / b), std::max(1, bgr.rows / b));
        cv::resize(bgr, self->state->small, low, 0.0, 0.0, cv::INTER_AREA);
        cv::resize(self->state->small, bgr, bgr.size(), 0.0, 0.0, cv::INTER_NEAREST);
        if (style == GST_CV_HALFTONE_BLOCKS) {
            for (int y = 0; y < bgr.rows; y += b) {
                cv::line(bgr, {0, y}, {bgr.cols - 1, y}, cv::Scalar(16, 16, 16), 1);
            }
            for (int x = 0; x < bgr.cols; x += b) {
                cv::line(bgr, {x, 0}, {x, bgr.rows - 1}, cv::Scalar(16, 16, 16), 1);
            }
        }
    }

    gstcv::from_bgr(bgr, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_halftone_class_init(GstCvHalftoneClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_halftone_set_property;
    gobject_class->get_property = gst_cv_halftone_get_property;
    gobject_class->finalize = gst_cv_halftone_finalize;

    g_object_class_install_property(
        gobject_class, PROP_STYLE,
        g_param_spec_enum("style", "Style", "Halftone rendering style", GST_TYPE_CV_HALFTONE_STYLE,
                          GST_CV_HALFTONE_PIXELATE, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_BLOCK_SIZE,
                                    g_param_spec_int("block-size", "Block Size",
                                                     "Pixel/dot grid spacing in pixels", 4, 48, 12,
                                                     gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Halftone & Pixelate",
                               "Filter/Effect/Video/FX",
                               "Pixelate, dot-matrix halftone, and block-grid retro video filter");

    vfilter_class->set_info = gst_cv_halftone_set_info;
    vfilter_class->transform_frame_ip = gst_cv_halftone_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_halftone_debug, "cvhalftone", 0, "OpenCV halftone filter");
}

static void gst_cv_halftone_init(GstCvHalftone* self) {
    self->style = GST_CV_HALFTONE_PIXELATE;
    self->block_size = 12;
    gstcv::init_state(self->state);
}

#include "plugins/studio/gstcvsketch.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

GST_DEBUG_CATEGORY_STATIC(gst_cv_sketch_debug);
#define GST_CAT_DEFAULT gst_cv_sketch_debug

enum {
    PROP_0,
    PROP_BLUR_SIZE,
    PROP_CONTRAST,
    PROP_SEPIA,
};

struct SketchState {
    cv::Mat gray_scratch;
    cv::Mat inv;
    cv::Mat blurred;
    cv::Mat denom;
    cv::Mat sketch;
    cv::Mat bgr_out;
};

struct _GstCvSketch {
    GstVideoFilter parent;
    gint blur_size;
    gdouble contrast;
    gboolean sepia;
    SketchState* state;
};

G_DEFINE_TYPE(GstCvSketch, gst_cv_sketch, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

static void gst_cv_sketch_set_property(GObject* obj, guint prop_id, const GValue* value,
                                       GParamSpec* pspec) {
    GstCvSketch* self = GST_CV_SKETCH(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_BLUR_SIZE:
        self->blur_size = g_value_get_int(value);
        break;
    case PROP_CONTRAST:
        self->contrast = g_value_get_double(value);
        break;
    case PROP_SEPIA:
        self->sepia = g_value_get_boolean(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_sketch_get_property(GObject* obj, guint prop_id, GValue* value,
                                       GParamSpec* pspec) {
    GstCvSketch* self = GST_CV_SKETCH(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_BLUR_SIZE:
        g_value_set_int(value, self->blur_size);
        break;
    case PROP_CONTRAST:
        g_value_set_double(value, self->contrast);
        break;
    case PROP_SEPIA:
        g_value_set_boolean(value, self->sepia);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_sketch_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                       GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                       GstVideoInfo* /*out_info*/
) {
    GstCvSketch* self = GST_CV_SKETCH(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_sketch_finalize(GObject* obj) {
    GstCvSketch* self = GST_CV_SKETCH(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_sketch_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_sketch_transform_frame_ip(GstVideoFilter* filter,
                                                      GstVideoFrame* frame) {
    GstCvSketch* self = GST_CV_SKETCH(filter);

    int k = 21;
    double contrast = 1.1;
    gboolean sepia = FALSE;
    {
        gstcv::ObjectLock lock(self);
        k = gstcv::clamp_odd(self->blur_size, 5);
        contrast = self->contrast;
        sepia = self->sepia;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);

    cv::Mat gray = gstcv::extract_grayscale(frame, self->state->gray_scratch);
    if (gray.empty()) {
        GST_ERROR_OBJECT(self, "Failed to extract grayscale plane");
        return GST_FLOW_ERROR;
    }

    cv::bitwise_not(gray, self->state->inv);
    cv::GaussianBlur(self->state->inv, self->state->blurred, cv::Size(k, k), 0.0);
    cv::subtract(cv::Scalar(255), self->state->blurred, self->state->denom);
    cv::max(self->state->denom, 1, self->state->denom);
    cv::divide(gray, self->state->denom, self->state->sketch, 256.0);
    self->state->sketch.convertTo(self->state->sketch, CV_8U, contrast, (1.0 - contrast) * 128.0);

    cv::cvtColor(self->state->sketch, self->state->bgr_out, cv::COLOR_GRAY2BGR);
    if (sepia) {
        static const cv::Matx33f kSepia(0.72F, 0.0F, 0.0F, 0.0F, 0.88F, 0.0F, 0.0F, 0.0F, 1.0F);
        cv::transform(self->state->bgr_out, self->state->bgr_out, kSepia);
    }

    gstcv::from_bgr(self->state->bgr_out, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_sketch_class_init(GstCvSketchClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_sketch_set_property;
    gobject_class->get_property = gst_cv_sketch_get_property;
    gobject_class->finalize = gst_cv_sketch_finalize;

    g_object_class_install_property(gobject_class, PROP_BLUR_SIZE,
                                    g_param_spec_int("blur-size", "Blur Size",
                                                     "Dodge Gaussian blur kernel size", 5, 51, 21,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_CONTRAST,
                                    g_param_spec_double("contrast", "Contrast",
                                                        "Sketch contrast multiplier", 0.5, 2.0, 1.1,
                                                        gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SEPIA,
                                    g_param_spec_boolean("sepia", "Sepia Tone",
                                                         "Apply warm sepia paper tint", FALSE,
                                                         gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Pencil & Charcoal Sketch",
                               "Filter/Effect/Video/FX",
                               "Color-dodge pencil/charcoal sketch with optional sepia tone");

    vfilter_class->set_info = gst_cv_sketch_set_info;
    vfilter_class->transform_frame_ip = gst_cv_sketch_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_sketch_debug, "cvsketch", 0, "OpenCV pencil sketch filter");
}

static void gst_cv_sketch_init(GstCvSketch* self) {
    self->blur_size = 21;
    self->contrast = 1.1;
    self->sepia = FALSE;
    gstcv::init_state(self->state);
}

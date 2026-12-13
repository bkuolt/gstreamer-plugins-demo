#include "plugins/core/gstcvmotion.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/cv_meta.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <vector>

GST_DEBUG_CATEGORY_STATIC(gst_cv_motion_debug);
#define GST_CAT_DEFAULT gst_cv_motion_debug

enum {
    PROP_0,
    PROP_ENABLED,
    PROP_THRESHOLD,
    PROP_MIN_AREA,
    PROP_MAX_BOXES,
    PROP_BLUR_SIZE,
    PROP_DILATE_ITERATIONS,
};

struct MotionState {
    cv::Mat prev_gray;
    cv::Mat gray_scratch;
    cv::Mat curr_blur;
    cv::Mat diff;
    cv::Mat mask;
};

struct _GstCvMotion {
    GstVideoFilter parent;
    gboolean enabled;
    gint threshold;
    guint min_area;
    guint max_boxes;
    guint blur_size;
    guint dilate_iterations;
    MotionState* state;
};

G_DEFINE_TYPE(GstCvMotion, gst_cv_motion, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = GST_STATIC_PAD_TEMPLATE(
    "sink", GST_PAD_SINK, GST_PAD_ALWAYS,
    GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA, GRAY8, NV12, I420 }")));

static GstStaticPadTemplate src_template = GST_STATIC_PAD_TEMPLATE(
    "src", GST_PAD_SRC, GST_PAD_ALWAYS,
    GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA, GRAY8, NV12, I420 }")));

static void gst_cv_motion_set_property(GObject* object, guint prop_id, const GValue* value,
                                       GParamSpec* pspec) {
    GstCvMotion* self = GST_CV_MOTION(object);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_ENABLED:
        self->enabled = g_value_get_boolean(value);
        break;
    case PROP_THRESHOLD:
        self->threshold = g_value_get_int(value);
        break;
    case PROP_MIN_AREA:
        self->min_area = g_value_get_uint(value);
        break;
    case PROP_MAX_BOXES:
        self->max_boxes = g_value_get_uint(value);
        break;
    case PROP_BLUR_SIZE:
        self->blur_size = g_value_get_uint(value);
        break;
    case PROP_DILATE_ITERATIONS:
        self->dilate_iterations = g_value_get_uint(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void gst_cv_motion_get_property(GObject* object, guint prop_id, GValue* value,
                                       GParamSpec* pspec) {
    GstCvMotion* self = GST_CV_MOTION(object);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_ENABLED:
        g_value_set_boolean(value, self->enabled);
        break;
    case PROP_THRESHOLD:
        g_value_set_int(value, self->threshold);
        break;
    case PROP_MIN_AREA:
        g_value_set_uint(value, self->min_area);
        break;
    case PROP_MAX_BOXES:
        g_value_set_uint(value, self->max_boxes);
        break;
    case PROP_BLUR_SIZE:
        g_value_set_uint(value, self->blur_size);
        break;
    case PROP_DILATE_ITERATIONS:
        g_value_set_uint(value, self->dilate_iterations);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void gst_cv_motion_before_transform(GstBaseTransform* trans, GstBuffer* /*buffer*/) {
    GstCvMotion* self = GST_CV_MOTION(trans);
    gboolean enabled = TRUE;
    {
        gstcv::ObjectLock lock(self);
        enabled = self->enabled;
    }
    if (!enabled && self->state) {
        self->state->prev_gray.release();
    }
    gst_base_transform_set_passthrough(trans, !enabled);
}

static gboolean gst_cv_motion_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                       GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                       GstVideoInfo* /*out_info*/
) {
    GstCvMotion* self = GST_CV_MOTION(filter);
    if (self->state) {
        self->state->prev_gray.release();
    }
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static gboolean gst_cv_motion_stop(GstBaseTransform* trans) {
    GstCvMotion* self = GST_CV_MOTION(trans);
    if (self->state) {
        self->state->prev_gray.release();
        self->state->gray_scratch.release();
        self->state->curr_blur.release();
        self->state->diff.release();
        self->state->mask.release();
    }
    return TRUE;
}

static void gst_cv_motion_finalize(GObject* object) {
    GstCvMotion* self = GST_CV_MOTION(object);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_motion_parent_class)->finalize(object);
}

static GstFlowReturn gst_cv_motion_transform_frame_ip(GstVideoFilter* filter,
                                                      GstVideoFrame* frame) {
    GstCvMotion* self = GST_CV_MOTION(filter);

    gboolean enabled = TRUE;
    gint threshold = 25;
    guint min_area = 500;
    guint max_boxes = 10;
    guint blur_size = 11;
    guint dilate_iterations = 2;
    {
        gstcv::ObjectLock lock(self);
        enabled = self->enabled;
        threshold = self->threshold;
        min_area = self->min_area;
        max_boxes = std::min<guint>(self->max_boxes, GST_CV_MAX_BOXES);
        blur_size = self->blur_size;
        dilate_iterations = self->dilate_iterations;
    }

    if (!enabled) {
        self->state->prev_gray.release();
        return GST_FLOW_OK;
    }

    const int k = static_cast<int>(blur_size | 1U);
    cv::Mat gray = gstcv::extract_grayscale(frame, self->state->gray_scratch);
    if (gray.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }

    if (k > 1) {
        cv::GaussianBlur(gray, self->state->curr_blur, cv::Size(k, k), 0.0);
    } else {
        self->state->curr_blur = gray;
    }

    if (self->state->prev_gray.empty() ||
        self->state->prev_gray.size() != self->state->curr_blur.size()) {
        self->state->curr_blur.copyTo(self->state->prev_gray);
        if (auto* meta = gst_buffer_get_or_add_cv_analysis_meta(frame->buffer)) {
            meta->has_motion_boxes = TRUE;
            meta->num_boxes = 0;
        }
        return GST_FLOW_OK;
    }

    cv::absdiff(self->state->prev_gray, self->state->curr_blur, self->state->diff);
    cv::threshold(self->state->diff, self->state->mask, static_cast<double>(threshold), 255.0,
                  cv::THRESH_BINARY);
    if (dilate_iterations > 0) {
        cv::dilate(self->state->mask, self->state->mask, cv::Mat(), cv::Point(-1, -1),
                   static_cast<int>(dilate_iterations));
    }

    self->state->curr_blur.copyTo(self->state->prev_gray);

    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(self->state->mask, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

    struct BoxCand {
        cv::Rect rect;
        double area;
    };
    std::vector<BoxCand> cands;
    cands.reserve(contours.size());
    for (const auto& c : contours) {
        const double area = cv::contourArea(c);
        if (area >= static_cast<double>(min_area)) {
            cands.push_back({cv::boundingRect(c), area});
        }
    }

    std::sort(cands.begin(), cands.end(),
              [](const BoxCand& a, const BoxCand& b) { return a.area > b.area; });

    if (auto* meta = gst_buffer_get_or_add_cv_analysis_meta(frame->buffer)) {
        meta->has_motion_boxes = TRUE;
        const guint count = std::min<guint>(static_cast<guint>(cands.size()), max_boxes);
        meta->num_boxes = count;
        const double frame_area = static_cast<double>(std::max(1, gray.cols * gray.rows));
        for (guint i = 0; i < count; ++i) {
            GstCvBox& box = meta->boxes[i];
            box.x = cands[i].rect.x;
            box.y = cands[i].rect.y;
            box.width = cands[i].rect.width;
            box.height = cands[i].rect.height;
            box.area = static_cast<guint32>(cands[i].area);
            box.score = static_cast<gfloat>(cands[i].area / frame_area);
            g_snprintf(box.label, GST_CV_BOX_LABEL_LEN, "motion#%u", i + 1);
        }
    }

    return GST_FLOW_OK;
}

static void gst_cv_motion_class_init(GstCvMotionClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_motion_set_property;
    gobject_class->get_property = gst_cv_motion_get_property;
    gobject_class->finalize = gst_cv_motion_finalize;

    g_object_class_install_property(gobject_class, PROP_ENABLED,
                                    g_param_spec_boolean("enabled", "Enabled",
                                                         "Enable or disable motion detection", TRUE,
                                                         gstcv::kPropReadWrite));

    g_object_class_install_property(gobject_class, PROP_THRESHOLD,
                                    g_param_spec_int("threshold", "Threshold",
                                                     "Absolute frame difference threshold", 1, 255,
                                                     25, gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_MIN_AREA,
        g_param_spec_uint("min-area", "Minimum Area",
                          "Minimum contour area in pixels to report as motion", 10, 1000000, 500,
                          gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_MAX_BOXES,
        g_param_spec_uint("max-boxes", "Maximum Boxes",
                          "Maximum number of motion bounding boxes attached to metadata", 1,
                          GST_CV_MAX_BOXES, 10, gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_BLUR_SIZE,
        g_param_spec_uint("blur-size", "Blur Size", "Gaussian blur kernel size (rounded up to odd)",
                          1, 31, 11, gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_DILATE_ITERATIONS,
        g_param_spec_uint("dilate-iterations", "Dilate Iterations",
                          "Morphological dilation iterations on motion mask", 0, 10, 2,
                          gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV Motion Detector", "Filter/Analyzer/Video",
        "Detects motion bounding boxes via frame differencing and attaches GstCvAnalysisMeta");

    base_class->before_transform = gst_cv_motion_before_transform;
    base_class->stop = gst_cv_motion_stop;
    vfilter_class->set_info = gst_cv_motion_set_info;
    vfilter_class->transform_frame_ip = gst_cv_motion_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_motion_debug, "cvmotion", 0, "OpenCV motion detector");
}

static void gst_cv_motion_init(GstCvMotion* self) {
    self->enabled = TRUE;
    self->threshold = 25;
    self->min_area = 500;
    self->max_boxes = 10;
    self->blur_size = 11;
    self->dilate_iterations = 2;
    gstcv::init_state(self->state);
}

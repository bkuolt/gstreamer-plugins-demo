#include "plugins/studio/gstcvshake.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>

GST_DEBUG_CATEGORY_STATIC(gst_cv_shake_debug);
#define GST_CAT_DEFAULT gst_cv_shake_debug

enum {
    PROP_0,
    PROP_ENABLED,
    PROP_SMOOTHING,
    PROP_MAX_SHIFT,
    PROP_AUTO_CROP,
};

struct ShakeState {
    cv::Mat gray_scratch;
    cv::Mat small_gray;
    cv::Mat curr_f32;
    cv::Mat prev_f32;
    cv::Mat hann;
    cv::Mat warped;
    double accum_x = 0.0;
    double accum_y = 0.0;
    double smooth_x = 0.0;
    double smooth_y = 0.0;
};

struct _GstCvShake {
    GstVideoFilter parent;
    gboolean enabled;
    gdouble smoothing;
    gdouble max_shift;
    gboolean auto_crop;
    ShakeState* state;
};

G_DEFINE_TYPE(GstCvShake, gst_cv_shake, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

static void reset_shake_state(ShakeState* st) {
    if (!st) {
        return;
    }
    st->prev_f32.release();
    st->hann.release();
    st->accum_x = 0.0;
    st->accum_y = 0.0;
    st->smooth_x = 0.0;
    st->smooth_y = 0.0;
}

static void gst_cv_shake_set_property(GObject* obj, guint prop_id, const GValue* value,
                                      GParamSpec* pspec) {
    GstCvShake* self = GST_CV_SHAKE(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_ENABLED:
        self->enabled = g_value_get_boolean(value);
        break;
    case PROP_SMOOTHING:
        self->smoothing = g_value_get_double(value);
        break;
    case PROP_MAX_SHIFT:
        self->max_shift = g_value_get_double(value);
        break;
    case PROP_AUTO_CROP:
        self->auto_crop = g_value_get_boolean(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_shake_get_property(GObject* obj, guint prop_id, GValue* value,
                                      GParamSpec* pspec) {
    GstCvShake* self = GST_CV_SHAKE(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_ENABLED:
        g_value_set_boolean(value, self->enabled);
        break;
    case PROP_SMOOTHING:
        g_value_set_double(value, self->smoothing);
        break;
    case PROP_MAX_SHIFT:
        g_value_set_double(value, self->max_shift);
        break;
    case PROP_AUTO_CROP:
        g_value_set_boolean(value, self->auto_crop);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_shake_before_transform(GstBaseTransform* trans, GstBuffer* /*buffer*/) {
    GstCvShake* self = GST_CV_SHAKE(trans);
    gboolean enabled = TRUE;
    {
        gstcv::ObjectLock lock(self);
        enabled = self->enabled;
    }
    if (!enabled) {
        reset_shake_state(self->state);
    }
    gst_base_transform_set_passthrough(trans, !enabled);
}

static gboolean gst_cv_shake_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                      GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                      GstVideoInfo* /*out_info*/
) {
    GstCvShake* self = GST_CV_SHAKE(filter);
    reset_shake_state(self->state);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static gboolean gst_cv_shake_stop(GstBaseTransform* trans) {
    reset_shake_state(GST_CV_SHAKE(trans)->state);
    return TRUE;
}

static void gst_cv_shake_finalize(GObject* obj) {
    GstCvShake* self = GST_CV_SHAKE(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_shake_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_shake_transform_frame_ip(GstVideoFilter* filter, GstVideoFrame* frame) {
    GstCvShake* self = GST_CV_SHAKE(filter);

    gboolean enabled = TRUE;
    double smoothing = 0.15;
    double max_shift = 24.0;
    gboolean auto_crop = TRUE;
    {
        gstcv::ObjectLock lock(self);
        enabled = self->enabled;
        smoothing = self->smoothing;
        max_shift = self->max_shift;
        auto_crop = self->auto_crop;
    }

    if (!enabled) {
        reset_shake_state(self->state);
        return GST_FLOW_OK;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    if (img.cols < 32 || img.rows < 32) {
        return GST_FLOW_OK;
    }

    cv::Mat gray = gstcv::extract_grayscale(frame, self->state->gray_scratch);
    if (gray.empty()) {
        GST_ERROR_OBJECT(self, "Failed to extract grayscale plane");
        return GST_FLOW_ERROR;
    }

    const cv::Size low(std::max(16, gray.cols / 4), std::max(16, gray.rows / 4));
    cv::resize(gray, self->state->small_gray, low, 0.0, 0.0, cv::INTER_AREA);
    self->state->small_gray.convertTo(self->state->curr_f32, CV_32FC1);

    if (self->state->hann.size() != low) {
        cv::createHanningWindow(self->state->hann, low, CV_32FC1);
    }

    if (self->state->prev_f32.empty() || self->state->prev_f32.size() != low) {
        self->state->curr_f32.copyTo(self->state->prev_f32);
        return GST_FLOW_OK;
    }

    const cv::Point2d shift =
        cv::phaseCorrelate(self->state->prev_f32, self->state->curr_f32, self->state->hann);
    self->state->curr_f32.copyTo(self->state->prev_f32);

    const double scale_x = static_cast<double>(img.cols) / static_cast<double>(low.width);
    const double scale_y = static_cast<double>(img.rows) / static_cast<double>(low.height);
    self->state->accum_x += shift.x * scale_x;
    self->state->accum_y += shift.y * scale_y;

    self->state->smooth_x += (self->state->accum_x - self->state->smooth_x) * smoothing;
    self->state->smooth_y += (self->state->accum_y - self->state->smooth_y) * smoothing;

    const double dx =
        std::clamp(self->state->smooth_x - self->state->accum_x, -max_shift, max_shift);
    const double dy =
        std::clamp(self->state->smooth_y - self->state->accum_y, -max_shift, max_shift);

    const cv::Matx23d transform(1.0, 0.0, dx, 0.0, 1.0, dy);
    cv::warpAffine(img, self->state->warped, transform, img.size(), cv::INTER_LINEAR,
                   cv::BORDER_REPLICATE);

    if (auto_crop) {
        const int margin_x = std::clamp(static_cast<int>(max_shift), 0, img.cols / 6);
        const int margin_y = std::clamp(static_cast<int>(max_shift), 0, img.rows / 6);
        cv::Rect crop(margin_x, margin_y, img.cols - 2 * margin_x, img.rows - 2 * margin_y);
        crop &= cv::Rect(0, 0, img.cols, img.rows);
        if (crop.width >= 16 && crop.height >= 16) {
            cv::resize(self->state->warped(crop), img, img.size(), 0.0, 0.0, cv::INTER_LINEAR);
            return GST_FLOW_OK;
        }
    }

    self->state->warped.copyTo(img);
    return GST_FLOW_OK;
}

static void gst_cv_shake_class_init(GstCvShakeClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_shake_set_property;
    gobject_class->get_property = gst_cv_shake_get_property;
    gobject_class->finalize = gst_cv_shake_finalize;

    g_object_class_install_property(gobject_class, PROP_ENABLED,
                                    g_param_spec_boolean("enabled", "Enabled",
                                                         "Enable electronic image stabilization",
                                                         TRUE, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SMOOTHING,
                                    g_param_spec_double("smoothing", "Smoothing",
                                                        "Trajectory EMA smoothing factor", 0.05,
                                                        0.5, 0.15, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_MAX_SHIFT,
                                    g_param_spec_double("max-shift", "Max Shift",
                                                        "Maximum stabilization shift in pixels",
                                                        5.0, 60.0, 24.0, gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_AUTO_CROP,
        g_param_spec_boolean("auto-crop", "Auto Crop",
                             "Zoom slightly to hide stabilization borders", TRUE,
                             gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Electronic Image Stabilization",
                               "Filter/Effect/Video/Optics",
                               "Translational EIS stabilization using phase correlation");

    base_class->before_transform = gst_cv_shake_before_transform;
    base_class->stop = gst_cv_shake_stop;
    vfilter_class->set_info = gst_cv_shake_set_info;
    vfilter_class->transform_frame_ip = gst_cv_shake_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_shake_debug, "cvshake", 0,
                            "OpenCV electronic image stabilization");
}

static void gst_cv_shake_init(GstCvShake* self) {
    self->enabled = TRUE;
    self->smoothing = 0.15;
    self->max_shift = 24.0;
    self->auto_crop = TRUE;
    gstcv::init_state(self->state);
}

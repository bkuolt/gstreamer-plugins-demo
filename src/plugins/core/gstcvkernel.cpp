#include "plugins/core/gstcvkernel.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/cv_meta.hpp"
#include "common/gst_raii.hpp"
#include "common/kernel_parser.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <string>

GST_DEBUG_CATEGORY_STATIC(gst_cv_kernel_debug);
#define GST_CAT_DEFAULT gst_cv_kernel_debug

enum {
    PROP_0,
    PROP_KERNEL,
    PROP_MATRIX,
    PROP_STRENGTH,
    PROP_SPLIT,
};

struct KernelState {
    std::string matrix_str;
    cv::Mat custom_kernel;
    cv::Mat src3_scratch;
    cv::Mat dst3_scratch;
};

struct _GstCvKernel {
    GstVideoFilter parent;
    GstCvKernelMode mode;
    gdouble strength;
    gdouble split;
    KernelState* state;
};

G_DEFINE_TYPE(GstCvKernel, gst_cv_kernel, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = GST_STATIC_PAD_TEMPLATE(
    "sink", GST_PAD_SINK, GST_PAD_ALWAYS,
    GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA, GRAY8, NV12, I420 }")));

static GstStaticPadTemplate src_template = GST_STATIC_PAD_TEMPLATE(
    "src", GST_PAD_SRC, GST_PAD_ALWAYS,
    GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA, GRAY8, NV12, I420 }")));

GType gst_cv_kernel_mode_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_KERNEL_SHARPEN, "Sharpen 3x3 kernel", "sharpen"},
            {GST_CV_KERNEL_EDGE, "Edge detection 3x3 kernel", "edge"},
            {GST_CV_KERNEL_EMBOSS, "Emboss 3x3 kernel", "emboss"},
            {GST_CV_KERNEL_BLUR, "Box blur 3x3 kernel", "blur"},
            {GST_CV_KERNEL_IDENTITY, "Identity 3x3 kernel", "identity"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvKernelMode", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static cv::Mat kernel_for_mode(GstCvKernelMode mode) {
    static const cv::Matx33f kSharpen(0.0F, -1.0F, 0.0F, -1.0F, 5.0F, -1.0F, 0.0F, -1.0F, 0.0F);
    static const cv::Matx33f kEdge(-1.0F, -1.0F, -1.0F, -1.0F, 8.0F, -1.0F, -1.0F, -1.0F, -1.0F);
    static const cv::Matx33f kEmboss(-2.0F, -1.0F, 0.0F, -1.0F, 1.0F, 1.0F, 0.0F, 1.0F, 2.0F);
    static constexpr float kBlurVal = 1.0F / 9.0F;
    static const cv::Matx33f kBlur(kBlurVal, kBlurVal, kBlurVal, kBlurVal, kBlurVal, kBlurVal,
                                   kBlurVal, kBlurVal, kBlurVal);
    static const cv::Matx33f kIdentity(0.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 0.0F);

    switch (mode) {
    case GST_CV_KERNEL_SHARPEN:
        return cv::Mat(kSharpen, false);
    case GST_CV_KERNEL_EDGE:
        return cv::Mat(kEdge, false);
    case GST_CV_KERNEL_EMBOSS:
        return cv::Mat(kEmboss, false);
    case GST_CV_KERNEL_BLUR:
        return cv::Mat(kBlur, false);
    case GST_CV_KERNEL_IDENTITY:
    default:
        return cv::Mat(kIdentity, false);
    }
}

static void gst_cv_kernel_set_property(GObject* object, guint prop_id, const GValue* value,
                                       GParamSpec* pspec) {
    GstCvKernel* self = GST_CV_KERNEL(object);

    switch (prop_id) {
    case PROP_KERNEL: {
        gstcv::ObjectLock lock(self);
        self->mode = static_cast<GstCvKernelMode>(g_value_get_enum(value));
        break;
    }
    case PROP_MATRIX: {
        const gchar* raw = g_value_get_string(value);
        const std::string s = raw ? raw : "";
        if (s.empty()) {
            gstcv::ObjectLock lock(self);
            self->state->custom_kernel.release();
            self->state->matrix_str.clear();
        } else {
            auto parsed = gstcv::parse_kernel_matrix(s);
            if (parsed.has_value()) {
                gstcv::ObjectLock lock(self);
                self->state->custom_kernel = *parsed;
                self->state->matrix_str = s;
            } else {
                GST_WARNING_OBJECT(self, "Invalid custom matrix '%s'; keeping previous kernel",
                                   s.c_str());
            }
        }
        break;
    }
    case PROP_STRENGTH: {
        gstcv::ObjectLock lock(self);
        self->strength = g_value_get_double(value);
        break;
    }
    case PROP_SPLIT: {
        gstcv::ObjectLock lock(self);
        self->split = g_value_get_double(value);
        break;
    }
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void gst_cv_kernel_get_property(GObject* object, guint prop_id, GValue* value,
                                       GParamSpec* pspec) {
    GstCvKernel* self = GST_CV_KERNEL(object);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_KERNEL:
        g_value_set_enum(value, self->mode);
        break;
    case PROP_MATRIX:
        g_value_set_string(value, self->state->matrix_str.c_str());
        break;
    case PROP_STRENGTH:
        g_value_set_double(value, self->strength);
        break;
    case PROP_SPLIT:
        g_value_set_double(value, self->split);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_kernel_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                       GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                       GstVideoInfo* /*out_info*/
) {
    GstCvKernel* self = GST_CV_KERNEL(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_kernel_finalize(GObject* object) {
    GstCvKernel* self = GST_CV_KERNEL(object);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_kernel_parent_class)->finalize(object);
}

static gboolean gst_cv_kernel_transform_meta(GstBaseTransform* trans, GstBuffer* outbuf,
                                             GstMeta* meta, GstBuffer* inbuf) {
    if (meta->info->api == GST_CV_ANALYSIS_META_API_TYPE) {
        return TRUE;
    }
    return GST_BASE_TRANSFORM_CLASS(gst_cv_kernel_parent_class)
        ->transform_meta(trans, outbuf, meta, inbuf);
}

static GstFlowReturn gst_cv_kernel_transform_frame(GstVideoFilter* filter, GstVideoFrame* inframe,
                                                   GstVideoFrame* outframe) {
    GstCvKernel* self = GST_CV_KERNEL(filter);

    GstCvKernelMode mode = GST_CV_KERNEL_SHARPEN;
    gdouble strength = 1.0;
    gdouble split = 0.0;
    cv::Mat custom;
    {
        gstcv::ObjectLock lock(self);
        mode = self->mode;
        strength = self->strength;
        split = self->split;
        if (!self->state->custom_kernel.empty()) {
            custom = self->state->custom_kernel.clone();
        }
    }

    const cv::Mat active_kernel = custom.empty() ? kernel_for_mode(mode) : custom;
    cv::Mat src = gstcv::wrap_plane0(inframe);
    cv::Mat dst = gstcv::wrap_plane0(outframe);
    if (src.empty() || dst.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    if (!gstcv::copy_extra_planes(outframe, inframe)) {
        GST_ERROR_OBJECT(self, "Failed to copy extra planar YUV planes");
        return GST_FLOW_ERROR;
    }

    if (strength <= 0.0) {
        src.copyTo(dst);
    } else {
        const auto layout = gstcv::classify_format(GST_VIDEO_FRAME_FORMAT(inframe));
        if (layout == gstcv::FrameLayout::Color4) {
            cv::cvtColor(src, self->state->src3_scratch, cv::COLOR_BGRA2BGR);
            cv::filter2D(self->state->src3_scratch, self->state->dst3_scratch, -1, active_kernel);
            const cv::Mat inputs[] = {self->state->dst3_scratch, src};
            const int from_to[] = {0, 0, 1, 1, 2, 2, 6, 3};
            cv::mixChannels(inputs, 2, &dst, 1, from_to, 4);
        } else {
            cv::filter2D(src, dst, -1, active_kernel);
        }

        if (strength < 1.0) {
            cv::addWeighted(dst, strength, src, 1.0 - strength, 0.0, dst);
        }
    }

    if (split > 0.0) {
        const int split_x =
            std::clamp(static_cast<int>(std::lround(split * src.cols)), 0, src.cols);
        if (split_x > 0) {
            src(cv::Rect(0, 0, split_x, src.rows)).copyTo(dst(cv::Rect(0, 0, split_x, dst.rows)));
        }
        if (split_x > 0 && split_x < dst.cols) {
            const cv::Scalar line_color =
                gstcv::make_color_scalar(GST_VIDEO_FRAME_FORMAT(outframe), 255, 255, 255);
            cv::line(dst, {split_x, 0}, {split_x, dst.rows - 1}, line_color, 2);
        }
    }

    return GST_FLOW_OK;
}

static void gst_cv_kernel_class_init(GstCvKernelClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_kernel_set_property;
    gobject_class->get_property = gst_cv_kernel_get_property;
    gobject_class->finalize = gst_cv_kernel_finalize;

    g_object_class_install_property(
        gobject_class, PROP_KERNEL,
        g_param_spec_enum("kernel", "Kernel Preset", "Built-in 3x3 convolution kernel preset",
                          GST_TYPE_CV_KERNEL_MODE, GST_CV_KERNEL_SHARPEN, gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_MATRIX,
        g_param_spec_string(
            "matrix", "Custom Matrix",
            "Custom 3x3 (9 floats) or 5x5 (25 floats) CSV/semicolon/space-separated kernel", "",
            gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_STRENGTH,
        g_param_spec_double("strength", "Strength",
                            "Blend factor between original (0.0) and filtered (1.0) frame", 0.0,
                            1.0, 1.0, gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_SPLIT,
        g_param_spec_double(
            "split", "Split Screen",
            "Horizontal before/after split position (0.0 = full effect, 0.5 = half)", 0.0, 1.0, 0.0,
            gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV Custom Kernel Filter", "Filter/Effect/Video",
        "Applies a preset or custom 3x3/5x5 OpenCV convolution kernel with blend and split");

    base_class->transform_meta = gst_cv_kernel_transform_meta;
    vfilter_class->set_info = gst_cv_kernel_set_info;
    vfilter_class->transform_frame = gst_cv_kernel_transform_frame;

    GST_DEBUG_CATEGORY_INIT(gst_cv_kernel_debug, "cvkernel", 0,
                            "OpenCV custom convolution kernel filter");
}

static void gst_cv_kernel_init(GstCvKernel* self) {
    self->mode = GST_CV_KERNEL_SHARPEN;
    self->strength = 1.0;
    self->split = 0.0;
    gstcv::init_state(self->state);
}

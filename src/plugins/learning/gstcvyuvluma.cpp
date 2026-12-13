#include "plugins/learning/gstcvyuvluma.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>

GST_DEBUG_CATEGORY_STATIC(gst_cv_yuv_luma_debug);
#define GST_CAT_DEFAULT gst_cv_yuv_luma_debug

enum {
    PROP_0,
    PROP_VIEW,
    PROP_CLIP_LIMIT,
    PROP_CHROMA_GAIN,
};

struct YuvLumaState {
    cv::Ptr<cv::CLAHE> clahe;
    cv::Mat y_scratch;
    double cached_clip = -1.0;
};

struct _GstCvYuvLuma {
    GstVideoFilter parent;
    GstCvYuvLumaView view;
    gdouble clip_limit;
    gdouble chroma_gain;
    YuvLumaState* state;
};

G_DEFINE_TYPE(GstCvYuvLuma, gst_cv_yuv_luma, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = GST_STATIC_PAD_TEMPLATE(
    "sink", GST_PAD_SINK, GST_PAD_ALWAYS, GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ NV12, I420 }")));
static GstStaticPadTemplate src_template = GST_STATIC_PAD_TEMPLATE(
    "src", GST_PAD_SRC, GST_PAD_ALWAYS, GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ NV12, I420 }")));

GType gst_cv_yuv_luma_view_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_YUV_LUMA_NORMAL, "Normal luma with chroma gain", "normal"},
            {GST_CV_YUV_LUMA_ONLY, "Luma plane only (U=V=128)", "luma-only"},
            {GST_CV_YUV_LUMA_CHROMA_ONLY, "Chroma planes only (Y=128)", "chroma-only"},
            {GST_CV_YUV_LUMA_CLAHE, "Native Y-plane CLAHE enhancement", "clahe-luma"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvYuvLumaView", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void scale_chroma_plane_u8(cv::Mat& plane, double gain) {
    const int cols_bytes = plane.cols * plane.channels();
    for (int y = 0; y < plane.rows; ++y) {
        auto* row = plane.ptr<uchar>(y);
        for (int x = 0; x < cols_bytes; ++x) {
            const double centered = static_cast<double>(row[x]) - 128.0;
            row[x] = cv::saturate_cast<uchar>(128.0 + centered * gain);
        }
    }
}

static void gst_cv_yuv_luma_set_property(GObject* obj, guint prop_id, const GValue* value,
                                         GParamSpec* pspec) {
    GstCvYuvLuma* self = GST_CV_YUV_LUMA(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_VIEW:
        self->view = static_cast<GstCvYuvLumaView>(g_value_get_enum(value));
        break;
    case PROP_CLIP_LIMIT:
        self->clip_limit = g_value_get_double(value);
        break;
    case PROP_CHROMA_GAIN:
        self->chroma_gain = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_yuv_luma_get_property(GObject* obj, guint prop_id, GValue* value,
                                         GParamSpec* pspec) {
    GstCvYuvLuma* self = GST_CV_YUV_LUMA(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_VIEW:
        g_value_set_enum(value, self->view);
        break;
    case PROP_CLIP_LIMIT:
        g_value_set_double(value, self->clip_limit);
        break;
    case PROP_CHROMA_GAIN:
        g_value_set_double(value, self->chroma_gain);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_yuv_luma_before_transform(GstBaseTransform* trans, GstBuffer* /*buffer*/) {
    GstCvYuvLuma* self = GST_CV_YUV_LUMA(trans);
    bool noop = false;
    {
        gstcv::ObjectLock lock(self);
        noop = (self->view == GST_CV_YUV_LUMA_NORMAL && std::abs(self->chroma_gain - 1.0) < 1e-4);
    }
    gst_base_transform_set_passthrough(trans, noop ? TRUE : FALSE);
}

static gboolean gst_cv_yuv_luma_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                         GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                         GstVideoInfo* /*out_info*/) {
    GstCvYuvLuma* self = GST_CV_YUV_LUMA(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_yuv_luma_finalize(GObject* obj) {
    GstCvYuvLuma* self = GST_CV_YUV_LUMA(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_yuv_luma_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_yuv_luma_transform_frame_ip(GstVideoFilter* filter,
                                                        GstVideoFrame* frame) {
    GstCvYuvLuma* self = GST_CV_YUV_LUMA(filter);

    GstCvYuvLumaView view = GST_CV_YUV_LUMA_CLAHE;
    double clip = 2.5;
    double gain = 1.0;
    {
        gstcv::ObjectLock lock(self);
        view = self->view;
        clip = std::clamp(self->clip_limit, 1.0, 10.0);
        gain = std::clamp(self->chroma_gain, 0.0, 2.0);
    }

    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    if (fmt != GST_VIDEO_FORMAT_NV12 && fmt != GST_VIDEO_FORMAT_I420) {
        GST_ERROR_OBJECT(self, "Unsupported format for cvyuvluma");
        return GST_FLOW_ERROR;
    }

    const int y_w = GST_VIDEO_FRAME_COMP_WIDTH(frame, 0);
    const int y_h = GST_VIDEO_FRAME_COMP_HEIGHT(frame, 0);
    const int y_stride = GST_VIDEO_FRAME_PLANE_STRIDE(frame, 0);
    cv::Mat y_mat(y_h, y_w, CV_8UC1, GST_VIDEO_FRAME_PLANE_DATA(frame, 0),
                  static_cast<size_t>(y_stride));

    auto& st = *self->state;
    if (view == GST_CV_YUV_LUMA_CLAHE) {
        if (!st.clahe || std::abs(st.cached_clip - clip) > 1e-4) {
            st.clahe = cv::createCLAHE(clip, cv::Size(8, 8));
            st.cached_clip = clip;
        }
        st.clahe->apply(y_mat, st.y_scratch);
        st.y_scratch.copyTo(y_mat);
    } else if (view == GST_CV_YUV_LUMA_CHROMA_ONLY) {
        y_mat.setTo(128);
    }

    if (fmt == GST_VIDEO_FORMAT_NV12) {
        const int uv_w = GST_VIDEO_FRAME_COMP_WIDTH(frame, 1);
        const int uv_h = GST_VIDEO_FRAME_COMP_HEIGHT(frame, 1);
        const int uv_stride = GST_VIDEO_FRAME_PLANE_STRIDE(frame, 1);
        cv::Mat uv_mat(uv_h, uv_w, CV_8UC2, GST_VIDEO_FRAME_PLANE_DATA(frame, 1),
                       static_cast<size_t>(uv_stride));
        if (view == GST_CV_YUV_LUMA_ONLY) {
            uv_mat.setTo(cv::Scalar(128, 128));
        } else if (std::abs(gain - 1.0) > 1e-4) {
            scale_chroma_plane_u8(uv_mat, gain);
        }
    } else {
        for (guint comp = 1; comp <= 2; ++comp) {
            const int cw = GST_VIDEO_FRAME_COMP_WIDTH(frame, comp);
            const int ch = GST_VIDEO_FRAME_COMP_HEIGHT(frame, comp);
            const int cstride = GST_VIDEO_FRAME_PLANE_STRIDE(frame, comp);
            cv::Mat c_mat(ch, cw, CV_8UC1, GST_VIDEO_FRAME_PLANE_DATA(frame, comp),
                          static_cast<size_t>(cstride));
            if (view == GST_CV_YUV_LUMA_ONLY) {
                c_mat.setTo(128);
            } else if (std::abs(gain - 1.0) > 1e-4) {
                scale_chroma_plane_u8(c_mat, gain);
            }
        }
    }

    return GST_FLOW_OK;
}

static void gst_cv_yuv_luma_class_init(GstCvYuvLumaClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_yuv_luma_set_property;
    gobject_class->get_property = gst_cv_yuv_luma_get_property;
    gobject_class->finalize = gst_cv_yuv_luma_finalize;

    g_object_class_install_property(
        gobject_class, PROP_VIEW,
        g_param_spec_enum("view", "View", "Planar YUV processing/inspection mode",
                          GST_TYPE_CV_YUV_LUMA_VIEW, GST_CV_YUV_LUMA_CLAHE, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_CLIP_LIMIT,
                                    g_param_spec_double("clip-limit", "Clip Limit",
                                                        "CLAHE clip limit on Y plane", 1.0, 10.0,
                                                        2.5, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_CHROMA_GAIN,
                                    g_param_spec_double("chroma-gain", "Chroma Gain",
                                                        "Chroma scaling around neutral 128", 0.0,
                                                        2.0, 1.0, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Native Planar YUV Luma", "Filter/Video/YUV",
                               "Direct NV12/I420 Y-plane CLAHE and chroma manipulation");

    base_class->before_transform = gst_cv_yuv_luma_before_transform;
    vfilter_class->set_info = gst_cv_yuv_luma_set_info;
    vfilter_class->transform_frame_ip = gst_cv_yuv_luma_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_yuv_luma_debug, "cvyuvluma", 0,
                            "OpenCV native planar YUV luma filter");
}

static void gst_cv_yuv_luma_init(GstCvYuvLuma* self) {
    self->view = GST_CV_YUV_LUMA_CLAHE;
    self->clip_limit = 2.5;
    self->chroma_gain = 1.0;
    gstcv::init_state(self->state);
}

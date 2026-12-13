#include "plugins/learning/gstcvintegral.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>

GST_DEBUG_CATEGORY_STATIC(gst_cv_integral_debug);
#define GST_CAT_DEFAULT gst_cv_integral_debug

enum {
    PROP_0,
    PROP_MODE,
    PROP_RADIUS,
    PROP_SENSITIVITY,
    PROP_PARALLEL,
};

struct IntegralState {
    cv::Mat bgr_scratch;
    cv::Mat gray;
    cv::Mat integral_buf;
    cv::Mat out_gray;
    cv::Mat out_bgr;
};

struct _GstCvIntegral {
    GstVideoFilter parent;
    GstCvIntegralMode mode;
    gint radius;
    gdouble sensitivity;
    gboolean parallel;
    IntegralState* state;
};

G_DEFINE_TYPE(GstCvIntegral, gst_cv_integral, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_integral_mode_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_INTEGRAL_BOX_BLUR, "O(1) integral box blur", "box-blur"},
            {GST_CV_INTEGRAL_BRADLEY_THRESHOLD, "Bradley-Roth adaptive threshold",
             "bradley-threshold"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvIntegralMode", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_integral_set_property(GObject* obj, guint prop_id, const GValue* value,
                                         GParamSpec* pspec) {
    GstCvIntegral* self = GST_CV_INTEGRAL(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        self->mode = static_cast<GstCvIntegralMode>(g_value_get_enum(value));
        break;
    case PROP_RADIUS:
        self->radius = g_value_get_int(value);
        break;
    case PROP_SENSITIVITY:
        self->sensitivity = g_value_get_double(value);
        break;
    case PROP_PARALLEL:
        self->parallel = g_value_get_boolean(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_integral_get_property(GObject* obj, guint prop_id, GValue* value,
                                         GParamSpec* pspec) {
    GstCvIntegral* self = GST_CV_INTEGRAL(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        g_value_set_enum(value, self->mode);
        break;
    case PROP_RADIUS:
        g_value_set_int(value, self->radius);
        break;
    case PROP_SENSITIVITY:
        g_value_set_double(value, self->sensitivity);
        break;
    case PROP_PARALLEL:
        g_value_set_boolean(value, self->parallel);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_integral_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                         GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                         GstVideoInfo* /*out_info*/) {
    GstCvIntegral* self = GST_CV_INTEGRAL(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_integral_finalize(GObject* obj) {
    GstCvIntegral* self = GST_CV_INTEGRAL(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_integral_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_integral_transform_frame_ip(GstVideoFilter* filter,
                                                        GstVideoFrame* frame) {
    GstCvIntegral* self = GST_CV_INTEGRAL(filter);

    GstCvIntegralMode mode = GST_CV_INTEGRAL_BRADLEY_THRESHOLD;
    int radius = 15;
    double sensitivity = 0.15;
    bool parallel = true;
    {
        gstcv::ObjectLock lock(self);
        mode = self->mode;
        radius = std::clamp(self->radius, 1, 100);
        sensitivity = std::clamp(self->sensitivity, 0.01, 0.5);
        parallel = (self->parallel != FALSE);
    }

    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }

    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);
    if (bgr.empty()) {
        GST_ERROR_OBJECT(self, "Failed to convert frame to BGR");
        return GST_FLOW_ERROR;
    }

    const int h = bgr.rows;
    const int w = bgr.cols;
    auto& st = *self->state;

    if (mode == GST_CV_INTEGRAL_BOX_BLUR) {
        cv::integral(bgr, st.integral_buf, CV_64F);
        st.out_bgr.create(h, w, CV_8UC3);

        auto worker = [&](const cv::Range& range) {
            for (int y = range.start; y < range.end; ++y) {
                const int y1 = std::max(0, y - radius);
                const int y2 = std::min(h - 1, y + radius);
                const auto* row_top = st.integral_buf.ptr<cv::Vec3d>(y1);
                const auto* row_bot = st.integral_buf.ptr<cv::Vec3d>(y2 + 1);
                auto* dst_row = st.out_bgr.ptr<cv::Vec3b>(y);
                const int rows_cnt = y2 - y1 + 1;
                for (int x = 0; x < w; ++x) {
                    const int x1 = std::max(0, x - radius);
                    const int x2 = std::min(w - 1, x + radius);
                    const double inv_area = 1.0 / static_cast<double>((x2 - x1 + 1) * rows_cnt);
                    const cv::Vec3d sum =
                        row_bot[x2 + 1] - row_top[x2 + 1] - row_bot[x1] + row_top[x1];
                    dst_row[x] = cv::Vec3b(cv::saturate_cast<uchar>(sum[0] * inv_area),
                                           cv::saturate_cast<uchar>(sum[1] * inv_area),
                                           cv::saturate_cast<uchar>(sum[2] * inv_area));
                }
            }
        };

        if (parallel) {
            cv::parallel_for_(cv::Range(0, h), worker);
        } else {
            worker(cv::Range(0, h));
        }
        gstcv::from_bgr(st.out_bgr, img, fmt);
    } else {
        cv::cvtColor(bgr, st.gray, cv::COLOR_BGR2GRAY);
        cv::integral(st.gray, st.integral_buf, CV_64F);
        st.out_gray.create(h, w, CV_8UC1);
        const double factor = 1.0 - sensitivity;

        auto worker = [&](const cv::Range& range) {
            for (int y = range.start; y < range.end; ++y) {
                const int y1 = std::max(0, y - radius);
                const int y2 = std::min(h - 1, y + radius);
                const auto* row_top = st.integral_buf.ptr<double>(y1);
                const auto* row_bot = st.integral_buf.ptr<double>(y2 + 1);
                const auto* src_row = st.gray.ptr<uchar>(y);
                auto* dst_row = st.out_gray.ptr<uchar>(y);
                const int rows_cnt = y2 - y1 + 1;
                for (int x = 0; x < w; ++x) {
                    const int x1 = std::max(0, x - radius);
                    const int x2 = std::min(w - 1, x + radius);
                    const auto area = static_cast<double>((x2 - x1 + 1) * rows_cnt);
                    const double sum =
                        row_bot[x2 + 1] - row_top[x2 + 1] - row_bot[x1] + row_top[x1];
                    const double thresh = (sum / area) * factor;
                    dst_row[x] = (static_cast<double>(src_row[x]) < thresh) ? 0 : 255;
                }
            }
        };

        if (parallel) {
            cv::parallel_for_(cv::Range(0, h), worker);
        } else {
            worker(cv::Range(0, h));
        }
        cv::cvtColor(st.out_gray, st.out_bgr, cv::COLOR_GRAY2BGR);
        gstcv::from_bgr(st.out_bgr, img, fmt);
    }

    return GST_FLOW_OK;
}

static void gst_cv_integral_class_init(GstCvIntegralClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_integral_set_property;
    gobject_class->get_property = gst_cv_integral_get_property;
    gobject_class->finalize = gst_cv_integral_finalize;

    g_object_class_install_property(
        gobject_class, PROP_MODE,
        g_param_spec_enum("mode", "Mode", "Integral processing mode", GST_TYPE_CV_INTEGRAL_MODE,
                          GST_CV_INTEGRAL_BRADLEY_THRESHOLD, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_RADIUS,
                                    g_param_spec_int("radius", "Radius",
                                                     "Half-window radius in pixels", 1, 100, 15,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SENSITIVITY,
                                    g_param_spec_double("sensitivity", "Sensitivity",
                                                        "Bradley adaptive threshold sensitivity",
                                                        0.01, 0.5, 0.15, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_PARALLEL,
                                    g_param_spec_boolean("parallel", "Parallel",
                                                         "Run row processing via cv::parallel_for_",
                                                         TRUE, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Integral Image Filter",
                               "Filter/Effect/Video/FX",
                               "Summed-area table box blur and Bradley adaptive thresholding");

    vfilter_class->set_info = gst_cv_integral_set_info;
    vfilter_class->transform_frame_ip = gst_cv_integral_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_integral_debug, "cvintegral", 0, "OpenCV integral image filter");
}

static void gst_cv_integral_init(GstCvIntegral* self) {
    self->mode = GST_CV_INTEGRAL_BRADLEY_THRESHOLD;
    self->radius = 15;
    self->sensitivity = 0.15;
    self->parallel = TRUE;
    gstcv::init_state(self->state);
}

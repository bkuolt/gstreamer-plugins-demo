#include "plugins/learning/gstcvflow.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>

GST_DEBUG_CATEGORY_STATIC(gst_cv_flow_debug);
#define GST_CAT_DEFAULT gst_cv_flow_debug

enum {
    PROP_0,
    PROP_VIS_MODE,
    PROP_GRID_STEP,
    PROP_WINDOW_SIZE,
    PROP_SCALE,
    PROP_MIN_EIG,
};

struct FlowState {
    cv::Mat bgr_scratch;
    cv::Mat small_bgr;
    cv::Mat gray_u8;
    cv::Mat gray_small;
    cv::Mat prev_gray;
    cv::Mat ix;
    cv::Mat iy;
    cv::Mat it;
    cv::Mat sxx;
    cv::Mat syy;
    cv::Mat sxy;
    cv::Mat sxt;
    cv::Mat syt;
    cv::Mat hsv_small;
    cv::Mat bgr_flow_small;
    cv::Mat bgr_flow;
    bool has_prev = false;
};

struct _GstCvFlow {
    GstVideoFilter parent;
    GstCvFlowVisMode vis_mode;
    gint grid_step;
    gint window_size;
    gdouble scale;
    gdouble min_eig;
    FlowState* state;
};

G_DEFINE_TYPE(GstCvFlow, gst_cv_flow, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_flow_vis_mode_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_FLOW_ARROWS, "Motion vector arrows on grid", "arrows"},
            {GST_CV_FLOW_HSV_DENSE, "Dense HSV optical flow map", "hsv-dense"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvFlowVisMode", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_flow_set_property(GObject* obj, guint prop_id, const GValue* value,
                                     GParamSpec* pspec) {
    GstCvFlow* self = GST_CV_FLOW(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_VIS_MODE:
        self->vis_mode = static_cast<GstCvFlowVisMode>(g_value_get_enum(value));
        break;
    case PROP_GRID_STEP:
        self->grid_step = g_value_get_int(value);
        break;
    case PROP_WINDOW_SIZE:
        self->window_size = g_value_get_int(value);
        break;
    case PROP_SCALE:
        self->scale = g_value_get_double(value);
        break;
    case PROP_MIN_EIG:
        self->min_eig = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_flow_get_property(GObject* obj, guint prop_id, GValue* value,
                                     GParamSpec* pspec) {
    GstCvFlow* self = GST_CV_FLOW(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_VIS_MODE:
        g_value_set_enum(value, self->vis_mode);
        break;
    case PROP_GRID_STEP:
        g_value_set_int(value, self->grid_step);
        break;
    case PROP_WINDOW_SIZE:
        g_value_set_int(value, self->window_size);
        break;
    case PROP_SCALE:
        g_value_set_double(value, self->scale);
        break;
    case PROP_MIN_EIG:
        g_value_set_double(value, self->min_eig);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_flow_start(GstBaseTransform* trans) {
    GstCvFlow* self = GST_CV_FLOW(trans);
    self->state->has_prev = false;
    return TRUE;
}

static gboolean gst_cv_flow_sink_event(GstBaseTransform* trans, GstEvent* event) {
    if (GST_EVENT_TYPE(event) == GST_EVENT_FLUSH_STOP) {
        GstCvFlow* self = GST_CV_FLOW(trans);
        self->state->has_prev = false;
    }
    return GST_BASE_TRANSFORM_CLASS(gst_cv_flow_parent_class)->sink_event(trans, event);
}

static gboolean gst_cv_flow_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                     GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                     GstVideoInfo* /*out_info*/) {
    GstCvFlow* self = GST_CV_FLOW(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_flow_finalize(GObject* obj) {
    GstCvFlow* self = GST_CV_FLOW(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_flow_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_flow_transform_frame_ip(GstVideoFilter* filter, GstVideoFrame* frame) {
    GstCvFlow* self = GST_CV_FLOW(filter);

    GstCvFlowVisMode vis = GST_CV_FLOW_ARROWS;
    int grid_step = 20;
    int win = 15;
    double scale = 2.5;
    double min_eig = 1e-3;
    {
        gstcv::ObjectLock lock(self);
        vis = self->vis_mode;
        grid_step = std::clamp(self->grid_step, 8, 64);
        win = gstcv::clamp_odd(std::clamp(self->window_size, 5, 31), 5);
        scale = std::clamp(self->scale, 0.5, 10.0);
        min_eig = std::clamp(self->min_eig, 1e-5, 1e-1);
    }

    auto& st = *self->state;
    if (frame->buffer != nullptr &&
        GST_BUFFER_FLAG_IS_SET(frame->buffer, GST_BUFFER_FLAG_DISCONT)) {
        st.has_prev = false;
    }

    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        return GST_FLOW_ERROR;
    }

    cv::Mat bgr = gstcv::to_bgr(img, fmt, st.bgr_scratch);
    if (bgr.empty()) {
        return GST_FLOW_ERROR;
    }

    const int sw = std::max(16, bgr.cols / 4);
    const int sh = std::max(16, bgr.rows / 4);
    cv::resize(bgr, st.small_bgr, cv::Size(sw, sh), 0.0, 0.0, cv::INTER_AREA);
    cv::cvtColor(st.small_bgr, st.gray_u8, cv::COLOR_BGR2GRAY);
    st.gray_u8.convertTo(st.gray_small, CV_32F, 1.0 / 255.0);

    if (!st.has_prev || st.prev_gray.size() != st.gray_small.size()) {
        st.gray_small.copyTo(st.prev_gray);
        st.has_prev = true;
        return GST_FLOW_OK;
    }

    cv::Sobel(st.gray_small, st.ix, CV_32F, 1, 0, 3);
    cv::Sobel(st.gray_small, st.iy, CV_32F, 0, 1, 3);
    cv::subtract(st.gray_small, st.prev_gray, st.it);

    const cv::Size ksz(win, win);
    cv::boxFilter(st.ix.mul(st.ix), st.sxx, CV_32F, ksz);
    cv::boxFilter(st.iy.mul(st.iy), st.syy, CV_32F, ksz);
    cv::boxFilter(st.ix.mul(st.iy), st.sxy, CV_32F, ksz);
    cv::boxFilter(st.ix.mul(st.it), st.sxt, CV_32F, ksz);
    cv::boxFilter(st.iy.mul(st.it), st.syt, CV_32F, ksz);

    if (vis == GST_CV_FLOW_ARROWS) {
        const double sx = static_cast<double>(bgr.cols) / static_cast<double>(sw);
        const double sy = static_cast<double>(bgr.rows) / static_cast<double>(sh);
        const int step_s = std::max(2, static_cast<int>(std::lround(grid_step / sx)));
        for (int y = step_s / 2; y < sh; y += step_s) {
            const auto* r_xx = st.sxx.ptr<float>(y);
            const auto* r_yy = st.syy.ptr<float>(y);
            const auto* r_xy = st.sxy.ptr<float>(y);
            const auto* r_xt = st.sxt.ptr<float>(y);
            const auto* r_yt = st.syt.ptr<float>(y);
            for (int x = step_s / 2; x < sw; x += step_s) {
                const double a = r_xx[x];
                const double d = r_yy[x];
                const double b = r_xy[x];
                const double trace = a + d;
                const double disc = std::sqrt(std::max(0.0, (a - d) * (a - d) + 4.0 * b * b));
                const double lambda_min = 0.5 * (trace - disc);
                const double det = a * d - b * b;
                if (lambda_min <= min_eig || std::abs(det) <= 1e-9) {
                    continue;
                }
                const double u = (-d * r_xt[x] + b * r_yt[x]) / det;
                const double v = (b * r_xt[x] - a * r_yt[x]) / det;
                const double mag = std::hypot(u, v);
                if (mag < 0.05) {
                    continue;
                }
                const cv::Point p0(static_cast<int>(x * sx), static_cast<int>(y * sy));
                const cv::Point p1(
                    std::clamp(static_cast<int>(p0.x + u * scale * sx), 0, bgr.cols - 1),
                    std::clamp(static_cast<int>(p0.y + v * scale * sy), 0, bgr.rows - 1));
                cv::arrowedLine(bgr, p0, p1, cv::Scalar(0, 255, 255), 1, cv::LINE_AA, 0, 0.3);
            }
        }
        gstcv::from_bgr(bgr, img, fmt);
    } else {
        st.hsv_small.create(sh, sw, CV_8UC3);
        constexpr double kRadToHue = 90.0 / 3.14159265358979323846;
        for (int y = 0; y < sh; ++y) {
            const auto* r_xx = st.sxx.ptr<float>(y);
            const auto* r_yy = st.syy.ptr<float>(y);
            const auto* r_xy = st.sxy.ptr<float>(y);
            const auto* r_xt = st.sxt.ptr<float>(y);
            const auto* r_yt = st.syt.ptr<float>(y);
            auto* dst_row = st.hsv_small.ptr<cv::Vec3b>(y);
            for (int x = 0; x < sw; ++x) {
                const double a = r_xx[x];
                const double d = r_yy[x];
                const double b = r_xy[x];
                const double trace = a + d;
                const double disc = std::sqrt(std::max(0.0, (a - d) * (a - d) + 4.0 * b * b));
                const double lambda_min = 0.5 * (trace - disc);
                const double det = a * d - b * b;
                if (lambda_min <= min_eig || std::abs(det) <= 1e-9) {
                    dst_row[x] = cv::Vec3b(0, 0, 0);
                    continue;
                }
                const double u = (-d * r_xt[x] + b * r_yt[x]) / det;
                const double v = (b * r_xt[x] - a * r_yt[x]) / det;
                double ang = std::atan2(v, u);
                if (ang < 0.0) {
                    ang += 2.0 * 3.14159265358979323846;
                }
                const auto hue = static_cast<uchar>(std::clamp(ang * kRadToHue, 0.0, 179.0));
                const auto val =
                    static_cast<uchar>(std::clamp(std::hypot(u, v) * scale * 40.0, 0.0, 255.0));
                dst_row[x] = cv::Vec3b(hue, 255, val);
            }
        }
        cv::cvtColor(st.hsv_small, st.bgr_flow_small, cv::COLOR_HSV2BGR);
        cv::resize(st.bgr_flow_small, st.bgr_flow, bgr.size(), 0.0, 0.0, cv::INTER_LINEAR);
        gstcv::from_bgr(st.bgr_flow, img, fmt);
    }

    st.gray_small.copyTo(st.prev_gray);
    return GST_FLOW_OK;
}

static void gst_cv_flow_class_init(GstCvFlowClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_flow_set_property;
    gobject_class->get_property = gst_cv_flow_get_property;
    gobject_class->finalize = gst_cv_flow_finalize;

    g_object_class_install_property(
        gobject_class, PROP_VIS_MODE,
        g_param_spec_enum("vis-mode", "Visualization Mode", "Flow visualization style",
                          GST_TYPE_CV_FLOW_VIS_MODE, GST_CV_FLOW_ARROWS, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_GRID_STEP,
                                    g_param_spec_int("grid-step", "Grid Step",
                                                     "Pixel spacing for flow arrows", 8, 64, 20,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_WINDOW_SIZE,
                                    g_param_spec_int("window-size", "Window Size",
                                                     "Structure tensor integration window", 5, 31,
                                                     15, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SCALE,
                                    g_param_spec_double("scale", "Scale",
                                                        "Vector length / HSV magnitude scale", 0.5,
                                                        10.0, 2.5, gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_MIN_EIG,
        g_param_spec_double("min-eig", "Min Eigenvalue",
                            "Minimum structure-tensor eigenvalue threshold", 1e-5, 1e-1, 1e-3,
                            gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Structure-Tensor Optical Flow",
                               "Filter/Effect/Video/Telemetry",
                               "Lightweight Lucas-Kanade optical flow using imgproc gradients");

    base_class->start = gst_cv_flow_start;
    base_class->sink_event = gst_cv_flow_sink_event;
    vfilter_class->set_info = gst_cv_flow_set_info;
    vfilter_class->transform_frame_ip = gst_cv_flow_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_flow_debug, "cvflow", 0, "OpenCV optical flow filter");
}

static void gst_cv_flow_init(GstCvFlow* self) {
    self->vis_mode = GST_CV_FLOW_ARROWS;
    self->grid_step = 20;
    self->window_size = 15;
    self->scale = 2.5;
    self->min_eig = 1e-3;
    gstcv::init_state(self->state);
}

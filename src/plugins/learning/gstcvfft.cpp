#include "plugins/learning/gstcvfft.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <cmath>

GST_DEBUG_CATEGORY_STATIC(gst_cv_fft_debug);
#define GST_CAT_DEFAULT gst_cv_fft_debug

enum {
    PROP_0,
    PROP_MODE,
    PROP_CUTOFF_LOW,
    PROP_CUTOFF_HIGH,
    PROP_SMOOTH_EDGE,
    PROP_MIX,
};

struct FftState {
    cv::Mat bgr_scratch;
    cv::Mat ycrcb;
    std::array<cv::Mat, 3> planes;
    cv::Mat y_float;
    cv::Mat padded;
    cv::Mat complex_img;
    cv::Mat mask;
    cv::Mat mag;
    cv::Mat mag_u8;
    cv::Mat out_bgr;
    cv::Mat blended;
    int cached_opt_w = 0;
    int cached_opt_h = 0;
    GstCvFftMode cached_mode = GST_CV_FFT_SPECTRUM;
    double cached_lo = -1.0;
    double cached_hi = -1.0;
    bool cached_smooth = true;
};

struct _GstCvFft {
    GstVideoFilter parent;
    GstCvFftMode mode;
    gdouble cutoff_low;
    gdouble cutoff_high;
    gboolean smooth_edge;
    gdouble mix;
    FftState* state;
};

G_DEFINE_TYPE(GstCvFft, gst_cv_fft, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_fft_mode_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_FFT_SPECTRUM, "Log-magnitude 2D spectrum", "spectrum"},
            {GST_CV_FFT_LOWPASS, "Frequency low-pass filter", "lowpass"},
            {GST_CV_FFT_HIGHPASS, "Frequency high-pass filter", "highpass"},
            {GST_CV_FFT_BANDPASS, "Frequency band-pass filter", "bandpass"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvFftMode", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void swap_quadrants(cv::Mat& mat) {
    const int cx = mat.cols / 2;
    const int cy = mat.rows / 2;
    cv::Mat q0(mat, cv::Rect(0, 0, cx, cy));
    cv::Mat q1(mat, cv::Rect(cx, 0, cx, cy));
    cv::Mat q2(mat, cv::Rect(0, cy, cx, cy));
    cv::Mat q3(mat, cv::Rect(cx, cy, cx, cy));
    cv::Mat tmp;
    q0.copyTo(tmp);
    q3.copyTo(q0);
    tmp.copyTo(q3);
    q1.copyTo(tmp);
    q2.copyTo(q1);
    tmp.copyTo(q2);
}

static void rebuild_mask(cv::Mat& mask, int rows, int cols, GstCvFftMode mode, double lo, double hi,
                         bool smooth) {
    mask.create(rows, cols, CV_32FC2);
    const double cx = cols * 0.5;
    const double cy = rows * 0.5;
    const double max_r = std::max(1.0, std::hypot(cx, cy));
    const double lo_r = std::max(1e-4, lo);
    const double hi_r = std::max(lo_r + 1e-4, hi);

    for (int y = 0; y < rows; ++y) {
        auto* row = mask.ptr<cv::Vec2f>(y);
        const double dy = static_cast<double>(y) - cy;
        for (int x = 0; x < cols; ++x) {
            const double dx = static_cast<double>(x) - cx;
            const double r = std::hypot(dx, dy) / max_r;
            double gain = 1.0;

            if (mode == GST_CV_FFT_LOWPASS) {
                if (smooth) {
                    const double ratio = r / lo_r;
                    gain = 1.0 / (1.0 + ratio * ratio * ratio * ratio);
                } else {
                    gain = (r <= lo_r) ? 1.0 : 0.0;
                }
            } else if (mode == GST_CV_FFT_HIGHPASS) {
                if (smooth) {
                    const double ratio = lo_r / std::max(1e-5, r);
                    gain = 1.0 / (1.0 + ratio * ratio * ratio * ratio);
                } else {
                    gain = (r >= lo_r) ? 1.0 : 0.0;
                }
            } else if (mode == GST_CV_FFT_BANDPASS) {
                if (smooth) {
                    const double r_hi = r / hi_r;
                    const double r_lo = lo_r / std::max(1e-5, r);
                    const double lp = 1.0 / (1.0 + r_hi * r_hi * r_hi * r_hi);
                    const double hp = 1.0 / (1.0 + r_lo * r_lo * r_lo * r_lo);
                    gain = lp * hp;
                } else {
                    gain = (r >= lo_r && r <= hi_r) ? 1.0 : 0.0;
                }
            }

            const auto gf = static_cast<float>(gain);
            row[x] = cv::Vec2f(gf, gf);
        }
    }
}

static void gst_cv_fft_set_property(GObject* obj, guint prop_id, const GValue* value,
                                    GParamSpec* pspec) {
    GstCvFft* self = GST_CV_FFT(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        self->mode = static_cast<GstCvFftMode>(g_value_get_enum(value));
        break;
    case PROP_CUTOFF_LOW:
        self->cutoff_low = g_value_get_double(value);
        break;
    case PROP_CUTOFF_HIGH:
        self->cutoff_high = g_value_get_double(value);
        break;
    case PROP_SMOOTH_EDGE:
        self->smooth_edge = g_value_get_boolean(value);
        break;
    case PROP_MIX:
        self->mix = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_fft_get_property(GObject* obj, guint prop_id, GValue* value, GParamSpec* pspec) {
    GstCvFft* self = GST_CV_FFT(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        g_value_set_enum(value, self->mode);
        break;
    case PROP_CUTOFF_LOW:
        g_value_set_double(value, self->cutoff_low);
        break;
    case PROP_CUTOFF_HIGH:
        g_value_set_double(value, self->cutoff_high);
        break;
    case PROP_SMOOTH_EDGE:
        g_value_set_boolean(value, self->smooth_edge);
        break;
    case PROP_MIX:
        g_value_set_double(value, self->mix);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_fft_before_transform(GstBaseTransform* trans, GstBuffer* /*buffer*/) {
    GstCvFft* self = GST_CV_FFT(trans);
    bool noop = false;
    {
        gstcv::ObjectLock lock(self);
        noop = (self->mix <= 1e-5);
    }
    gst_base_transform_set_passthrough(trans, noop ? TRUE : FALSE);
}

static gboolean gst_cv_fft_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                    GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                    GstVideoInfo* /*out_info*/) {
    GstCvFft* self = GST_CV_FFT(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_fft_finalize(GObject* obj) {
    GstCvFft* self = GST_CV_FFT(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_fft_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_fft_transform_frame_ip(GstVideoFilter* filter, GstVideoFrame* frame) {
    GstCvFft* self = GST_CV_FFT(filter);

    GstCvFftMode mode = GST_CV_FFT_SPECTRUM;
    double raw_lo = 0.15;
    double raw_hi = 0.50;
    bool smooth = true;
    double mix = 1.0;
    {
        gstcv::ObjectLock lock(self);
        mode = self->mode;
        raw_lo = std::clamp(self->cutoff_low, 0.02, 0.95);
        raw_hi = std::clamp(self->cutoff_high, 0.02, 0.95);
        smooth = (self->smooth_edge != FALSE);
        mix = std::clamp(self->mix, 0.0, 1.0);
    }

    const double lo = std::min(raw_lo, raw_hi);
    const double hi = std::max(raw_lo, raw_hi);

    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }

    cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);
    if (bgr.empty()) {
        return GST_FLOW_ERROR;
    }

    auto& st = *self->state;
    cv::cvtColor(bgr, st.ycrcb, cv::COLOR_BGR2YCrCb);
    cv::split(st.ycrcb, st.planes.data());
    st.planes[0].convertTo(st.y_float, CV_32F, 1.0 / 255.0);

    int opt_h = cv::getOptimalDFTSize(bgr.rows);
    int opt_w = cv::getOptimalDFTSize(bgr.cols);
    if (opt_h % 2 != 0) {
        ++opt_h;
    }
    if (opt_w % 2 != 0) {
        ++opt_w;
    }

    cv::copyMakeBorder(st.y_float, st.padded, 0, opt_h - bgr.rows, 0, opt_w - bgr.cols,
                       cv::BORDER_CONSTANT, cv::Scalar::all(0.0));

    cv::Mat dft_planes[2] = {st.padded, cv::Mat::zeros(st.padded.size(), CV_32F)};
    cv::merge(dft_planes, 2, st.complex_img);
    cv::dft(st.complex_img, st.complex_img);
    swap_quadrants(st.complex_img);

    if (mode == GST_CV_FFT_SPECTRUM) {
        cv::split(st.complex_img, dft_planes);
        cv::magnitude(dft_planes[0], dft_planes[1], st.mag);
        st.mag += cv::Scalar::all(1.0);
        cv::log(st.mag, st.mag);
        cv::normalize(st.mag, st.mag, 0.0, 255.0, cv::NORM_MINMAX);
        st.mag.convertTo(st.mag_u8, CV_8UC1);
        cv::Mat cropped = st.mag_u8(cv::Rect(0, 0, bgr.cols, bgr.rows));
        cv::applyColorMap(cropped, st.out_bgr, cv::COLORMAP_INFERNO);
    } else {
        if (st.cached_opt_w != opt_w || st.cached_opt_h != opt_h || st.cached_mode != mode ||
            std::abs(st.cached_lo - lo) > 1e-5 || std::abs(st.cached_hi - hi) > 1e-5 ||
            st.cached_smooth != smooth) {
            rebuild_mask(st.mask, opt_h, opt_w, mode, lo, hi, smooth);
            st.cached_opt_w = opt_w;
            st.cached_opt_h = opt_h;
            st.cached_mode = mode;
            st.cached_lo = lo;
            st.cached_hi = hi;
            st.cached_smooth = smooth;
        }
        cv::multiply(st.complex_img, st.mask, st.complex_img);
        swap_quadrants(st.complex_img);
        cv::Mat inv;
        cv::idft(st.complex_img, inv, cv::DFT_SCALE | cv::DFT_REAL_OUTPUT);
        inv(cv::Rect(0, 0, bgr.cols, bgr.rows)).convertTo(st.planes[0], CV_8UC1, 255.0);
        cv::merge(st.planes.data(), 3, st.ycrcb);
        cv::cvtColor(st.ycrcb, st.out_bgr, cv::COLOR_YCrCb2BGR);
    }

    if (mix < 0.999) {
        cv::addWeighted(st.out_bgr, mix, bgr, 1.0 - mix, 0.0, st.blended);
        gstcv::from_bgr(st.blended, img, fmt);
    } else {
        gstcv::from_bgr(st.out_bgr, img, fmt);
    }

    return GST_FLOW_OK;
}

static void gst_cv_fft_class_init(GstCvFftClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_fft_set_property;
    gobject_class->get_property = gst_cv_fft_get_property;
    gobject_class->finalize = gst_cv_fft_finalize;

    g_object_class_install_property(
        gobject_class, PROP_MODE,
        g_param_spec_enum("mode", "Mode", "Frequency spectrum or filter mode", GST_TYPE_CV_FFT_MODE,
                          GST_CV_FFT_SPECTRUM, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_CUTOFF_LOW,
                                    g_param_spec_double("cutoff-low", "Cutoff Low",
                                                        "Normalized low cutoff radius", 0.02, 0.95,
                                                        0.15, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_CUTOFF_HIGH,
                                    g_param_spec_double("cutoff-high", "Cutoff High",
                                                        "Normalized high cutoff radius", 0.02, 0.95,
                                                        0.50, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SMOOTH_EDGE,
                                    g_param_spec_boolean("smooth-edge", "Smooth Edge",
                                                         "Use smooth Butterworth frequency rolloff",
                                                         TRUE, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_MIX,
                                    g_param_spec_double("mix", "Mix",
                                                        "Blend strength with original frame", 0.0,
                                                        1.0, 1.0, gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV 2D DFT Frequency Filter",
                               "Filter/Effect/Video/Optics",
                               "2D frequency-domain spectrum visualization and low/high/bandpass");

    base_class->before_transform = gst_cv_fft_before_transform;
    vfilter_class->set_info = gst_cv_fft_set_info;
    vfilter_class->transform_frame_ip = gst_cv_fft_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_fft_debug, "cvfft", 0, "OpenCV 2D DFT frequency filter");
}

static void gst_cv_fft_init(GstCvFft* self) {
    self->mode = GST_CV_FFT_SPECTRUM;
    self->cutoff_low = 0.15;
    self->cutoff_high = 0.50;
    self->smooth_edge = TRUE;
    self->mix = 1.0;
    gstcv::init_state(self->state);
}

#include "plugins/lab/gstcvpip.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <gst/video/video.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>

GST_DEBUG_CATEGORY_STATIC(gst_cv_pip_debug);
#define GST_CAT_DEFAULT gst_cv_pip_debug

enum {
    PROP_0,
    PROP_MODE,
    PROP_WIPE_POS,
    PROP_PIP_SCALE,
    PROP_PIP_CORNER,
    PROP_PIP_ALPHA,
};

struct PipState {
    cv::Mat scratch0;
    cv::Mat scratch1;
    cv::Mat bg_bgr;
    cv::Mat fg_resized;
    cv::Mat diff_bgr;
    cv::Mat diff_gray;
};

struct _GstCvPip {
    GstVideoAggregator parent;
    GstCvPipMode mode;
    gdouble wipe_pos;
    gdouble pip_scale;
    GstCvPipCorner pip_corner;
    gdouble pip_alpha;
    PipState* state;
};

G_DEFINE_TYPE(GstCvPip, gst_cv_pip, GST_TYPE_VIDEO_AGGREGATOR)

static GstStaticPadTemplate sink_template =
    GST_STATIC_PAD_TEMPLATE("sink_%u", GST_PAD_SINK, GST_PAD_REQUEST,
                            GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA }")));
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_pip_mode_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_PIP_MODE_PIP, "Picture-in-picture inset", "pip"},
            {GST_CV_PIP_MODE_WIPE, "Horizontal split wipe", "wipe"},
            {GST_CV_PIP_MODE_CHECKERBOARD, "Checkerboard comparison", "checkerboard"},
            {GST_CV_PIP_MODE_ABSDIFF, "Absolute difference heatmap", "absdiff"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvPipMode", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

GType gst_cv_pip_corner_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_PIP_CORNER_TL, "Top-left", "tl"},
            {GST_CV_PIP_CORNER_TR, "Top-right", "tr"},
            {GST_CV_PIP_CORNER_BL, "Bottom-left", "bl"},
            {GST_CV_PIP_CORNER_BR, "Bottom-right", "br"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvPipCorner", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_pip_set_property(GObject* obj, guint prop_id, const GValue* value,
                                    GParamSpec* pspec) {
    GstCvPip* self = GST_CV_PIP(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        self->mode = static_cast<GstCvPipMode>(g_value_get_enum(value));
        break;
    case PROP_WIPE_POS:
        self->wipe_pos = g_value_get_double(value);
        break;
    case PROP_PIP_SCALE:
        self->pip_scale = g_value_get_double(value);
        break;
    case PROP_PIP_CORNER:
        self->pip_corner = static_cast<GstCvPipCorner>(g_value_get_enum(value));
        break;
    case PROP_PIP_ALPHA:
        self->pip_alpha = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_pip_get_property(GObject* obj, guint prop_id, GValue* value, GParamSpec* pspec) {
    GstCvPip* self = GST_CV_PIP(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MODE:
        g_value_set_enum(value, self->mode);
        break;
    case PROP_WIPE_POS:
        g_value_set_double(value, self->wipe_pos);
        break;
    case PROP_PIP_SCALE:
        g_value_set_double(value, self->pip_scale);
        break;
    case PROP_PIP_CORNER:
        g_value_set_enum(value, self->pip_corner);
        break;
    case PROP_PIP_ALPHA:
        g_value_set_double(value, self->pip_alpha);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_pip_finalize(GObject* obj) {
    GstCvPip* self = GST_CV_PIP(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_pip_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_pip_aggregate_frames(GstVideoAggregator* vagg, GstBuffer* outbuf) {
    GstCvPip* self = GST_CV_PIP(vagg);

    GstCvPipMode mode = GST_CV_PIP_MODE_PIP;
    double wipe_pos = 0.5;
    double pip_scale = 0.3;
    GstCvPipCorner corner = GST_CV_PIP_CORNER_BR;
    double pip_alpha = 1.0;
    {
        gstcv::ObjectLock lock(self);
        mode = self->mode;
        wipe_pos = std::clamp(self->wipe_pos, 0.0, 1.0);
        pip_scale = std::clamp(self->pip_scale, 0.1, 0.8);
        corner = self->pip_corner;
        pip_alpha = std::clamp(self->pip_alpha, 0.0, 1.0);
    }

    GstVideoFrame out_vf{};
    if (!gst_video_frame_map(&out_vf, &vagg->info, outbuf, GST_MAP_WRITE)) {
        return GST_FLOW_ERROR;
    }

    cv::Mat dst = gstcv::wrap_plane0(&out_vf);
    if (dst.empty()) {
        gst_video_frame_unmap(&out_vf);
        return GST_FLOW_ERROR;
    }
    if (dst.channels() == 4) {
        dst.setTo(cv::Scalar(0, 0, 0, 255));
    }

    GstVideoFrame* frame0 = nullptr;
    GstVideoFrame* frame1 = nullptr;
    {
        gstcv::ObjectLock lock(vagg);
        int idx = 0;
        for (GList* it = GST_ELEMENT(vagg)->sinkpads; it != nullptr && idx < 2; it = it->next) {
            auto* pad = GST_VIDEO_AGGREGATOR_PAD(it->data);
            GstVideoFrame* pf = gst_video_aggregator_pad_get_prepared_frame(pad);
            if (idx == 0) {
                frame0 = pf;
            } else if (idx == 1) {
                frame1 = pf;
            }
            ++idx;
        }
    }

    auto& st = *self->state;
    const int ow = dst.cols;
    const int oh = dst.rows;
    st.bg_bgr.create(oh, ow, CV_8UC3);
    st.bg_bgr.setTo(cv::Scalar(0, 0, 0));

    if (frame0 != nullptr) {
        cv::Mat raw0 = gstcv::wrap_plane0(frame0);
        cv::Mat bgr0 = gstcv::to_bgr(raw0, GST_VIDEO_FRAME_FORMAT(frame0), st.scratch0);
        if (!bgr0.empty()) {
            if (bgr0.size() == st.bg_bgr.size()) {
                bgr0.copyTo(st.bg_bgr);
            } else {
                cv::resize(bgr0, st.bg_bgr, st.bg_bgr.size(), 0.0, 0.0, cv::INTER_LINEAR);
            }
        }
    }

    if (frame1 != nullptr) {
        cv::Mat raw1 = gstcv::wrap_plane0(frame1);
        cv::Mat bgr1 = gstcv::to_bgr(raw1, GST_VIDEO_FRAME_FORMAT(frame1), st.scratch1);
        if (!bgr1.empty()) {
            if (mode == GST_CV_PIP_MODE_PIP) {
                const int pw = std::clamp(static_cast<int>(std::lround(ow * pip_scale)), 16, ow);
                const int ph = std::clamp(static_cast<int>(std::lround(oh * pip_scale)), 16, oh);
                cv::resize(bgr1, st.fg_resized, cv::Size(pw, ph), 0.0, 0.0, cv::INTER_AREA);
                const int margin = std::min(12, std::min(ow - pw, oh - ph) / 2);
                int px = margin;
                int py = margin;
                if (corner == GST_CV_PIP_CORNER_TR || corner == GST_CV_PIP_CORNER_BR) {
                    px = std::max(0, ow - pw - margin);
                }
                if (corner == GST_CV_PIP_CORNER_BL || corner == GST_CV_PIP_CORNER_BR) {
                    py = std::max(0, oh - ph - margin);
                }
                const cv::Rect roi(px, py, pw, ph);
                cv::Mat target = st.bg_bgr(roi);
                if (pip_alpha < 0.999) {
                    cv::addWeighted(st.fg_resized, pip_alpha, target, 1.0 - pip_alpha, 0.0, target);
                } else {
                    st.fg_resized.copyTo(target);
                }
                cv::rectangle(st.bg_bgr, roi, cv::Scalar(255, 255, 255), 1);
            } else {
                cv::resize(bgr1, st.fg_resized, st.bg_bgr.size(), 0.0, 0.0, cv::INTER_LINEAR);
                if (mode == GST_CV_PIP_MODE_WIPE) {
                    const int split_x =
                        std::clamp(static_cast<int>(std::lround(ow * wipe_pos)), 0, ow);
                    if (split_x < ow) {
                        const cv::Rect right_roi(split_x, 0, ow - split_x, oh);
                        st.fg_resized(right_roi).copyTo(st.bg_bgr(right_roi));
                    }
                } else if (mode == GST_CV_PIP_MODE_CHECKERBOARD) {
                    constexpr int kTile = 40;
                    for (int y = 0; y < oh; y += kTile) {
                        const int th = std::min(kTile, oh - y);
                        for (int x = 0; x < ow; x += kTile) {
                            if (((x / kTile) + (y / kTile)) % 2 == 1) {
                                const cv::Rect tile(x, y, std::min(kTile, ow - x), th);
                                st.fg_resized(tile).copyTo(st.bg_bgr(tile));
                            }
                        }
                    }
                } else if (mode == GST_CV_PIP_MODE_ABSDIFF) {
                    cv::absdiff(st.bg_bgr, st.fg_resized, st.diff_bgr);
                    cv::cvtColor(st.diff_bgr, st.diff_gray, cv::COLOR_BGR2GRAY);
                    cv::applyColorMap(st.diff_gray, st.bg_bgr, cv::COLORMAP_TURBO);
                }
            }
        }
    }

    gstcv::from_bgr(st.bg_bgr, dst, GST_VIDEO_INFO_FORMAT(&vagg->info));
    gst_video_frame_unmap(&out_vf);
    return GST_FLOW_OK;
}

static void gst_cv_pip_class_init(GstCvPipClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoAggregatorClass* vagg_class = GST_VIDEO_AGGREGATOR_CLASS(klass);

    gobject_class->set_property = gst_cv_pip_set_property;
    gobject_class->get_property = gst_cv_pip_get_property;
    gobject_class->finalize = gst_cv_pip_finalize;

    g_object_class_install_property(
        gobject_class, PROP_MODE,
        g_param_spec_enum("mode", "Mode", "Dual-stream compositing mode", GST_TYPE_CV_PIP_MODE,
                          GST_CV_PIP_MODE_PIP, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_WIPE_POS,
                                    g_param_spec_double("wipe-pos", "Wipe Position",
                                                        "Split ratio for wipe mode", 0.0, 1.0, 0.5,
                                                        gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_PIP_SCALE,
                                    g_param_spec_double("pip-scale", "PiP Scale",
                                                        "Relative inset size for pip mode", 0.1,
                                                        0.8, 0.3, gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_PIP_CORNER,
        g_param_spec_enum("pip-corner", "PiP Corner", "Inset corner placement",
                          GST_TYPE_CV_PIP_CORNER, GST_CV_PIP_CORNER_BR, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_PIP_ALPHA,
                                    g_param_spec_double("pip-alpha", "PiP Alpha",
                                                        "Inset blend opacity", 0.0, 1.0, 1.0,
                                                        gstcv::kPropReadWrite));

    gst_element_class_add_static_pad_template_with_gtype(element_class, &sink_template,
                                                         GST_TYPE_VIDEO_AGGREGATOR_CONVERT_PAD);
    gst_element_class_add_static_pad_template(element_class, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV Dual-Stream PiP & Wipe Compositor", "Filter/Editor/Video/Compositor",
        "Multi-pad GstVideoAggregator for PiP, wipe, checkerboard, and diff");

    vagg_class->aggregate_frames = gst_cv_pip_aggregate_frames;

    GST_DEBUG_CATEGORY_INIT(gst_cv_pip_debug, "cvpip", 0, "OpenCV GstVideoAggregator PiP mixer");
}

static void gst_cv_pip_init(GstCvPip* self) {
    self->mode = GST_CV_PIP_MODE_PIP;
    self->wipe_pos = 0.5;
    self->pip_scale = 0.3;
    self->pip_corner = GST_CV_PIP_CORNER_BR;
    self->pip_alpha = 1.0;
    gstcv::init_state(self->state);
}

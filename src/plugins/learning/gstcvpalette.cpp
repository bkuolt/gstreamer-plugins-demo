#include "plugins/learning/gstcvpalette.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

GST_DEBUG_CATEGORY_STATIC(gst_cv_palette_debug);
#define GST_CAT_DEFAULT gst_cv_palette_debug

enum {
    PROP_0,
    PROP_K,
    PROP_COLOR_SPACE,
    PROP_QUANTIZE,
    PROP_SHOW_SWATCHES,
    PROP_ANALYZE_INTERVAL,
};

struct PaletteState {
    cv::Mat bgr_scratch;
    cv::Mat small;
    cv::Mat converted;
    cv::Mat samples;
    cv::Mat labels;
    cv::Mat centers;
    std::vector<cv::Vec3b> palette;
    int frame_counter = 0;
    int cached_k = -1;
    int cached_cs = -1;
};

struct _GstCvPalette {
    GstVideoFilter parent;
    gint k;
    GstCvPaletteColorSpace color_space;
    gboolean quantize;
    gboolean show_swatches;
    gint analyze_interval;
    PaletteState* state;
};

G_DEFINE_TYPE(GstCvPalette, gst_cv_palette, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_palette_color_space_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_PALETTE_BGR, "BGR color space", "bgr"},
            {GST_CV_PALETTE_LAB, "Perceptual CIE Lab color space", "lab"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvPaletteColorSpace", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void gst_cv_palette_set_property(GObject* obj, guint prop_id, const GValue* value,
                                        GParamSpec* pspec) {
    GstCvPalette* self = GST_CV_PALETTE(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_K:
        self->k = g_value_get_int(value);
        break;
    case PROP_COLOR_SPACE:
        self->color_space = static_cast<GstCvPaletteColorSpace>(g_value_get_enum(value));
        break;
    case PROP_QUANTIZE:
        self->quantize = g_value_get_boolean(value);
        break;
    case PROP_SHOW_SWATCHES:
        self->show_swatches = g_value_get_boolean(value);
        break;
    case PROP_ANALYZE_INTERVAL:
        self->analyze_interval = g_value_get_int(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_palette_get_property(GObject* obj, guint prop_id, GValue* value,
                                        GParamSpec* pspec) {
    GstCvPalette* self = GST_CV_PALETTE(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_K:
        g_value_set_int(value, self->k);
        break;
    case PROP_COLOR_SPACE:
        g_value_set_enum(value, self->color_space);
        break;
    case PROP_QUANTIZE:
        g_value_set_boolean(value, self->quantize);
        break;
    case PROP_SHOW_SWATCHES:
        g_value_set_boolean(value, self->show_swatches);
        break;
    case PROP_ANALYZE_INTERVAL:
        g_value_set_int(value, self->analyze_interval);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_palette_before_transform(GstBaseTransform* trans, GstBuffer* /*buffer*/) {
    GstCvPalette* self = GST_CV_PALETTE(trans);
    bool noop = false;
    {
        gstcv::ObjectLock lock(self);
        noop = (self->quantize == FALSE && self->show_swatches == FALSE);
    }
    gst_base_transform_set_passthrough(trans, noop ? TRUE : FALSE);
}

static gboolean gst_cv_palette_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                        GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                        GstVideoInfo* /*out_info*/) {
    GstCvPalette* self = GST_CV_PALETTE(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_palette_finalize(GObject* obj) {
    GstCvPalette* self = GST_CV_PALETTE(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_palette_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_palette_transform_frame_ip(GstVideoFilter* filter,
                                                       GstVideoFrame* frame) {
    GstCvPalette* self = GST_CV_PALETTE(filter);

    int k = 5;
    GstCvPaletteColorSpace cs = GST_CV_PALETTE_LAB;
    bool quantize = false;
    bool show_swatches = true;
    int interval = 5;
    {
        gstcv::ObjectLock lock(self);
        k = std::clamp(self->k, 2, 12);
        cs = self->color_space;
        quantize = (self->quantize != FALSE);
        show_swatches = (self->show_swatches != FALSE);
        interval = std::clamp(self->analyze_interval, 1, 60);
    }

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
    const bool need_cluster = (st.palette.empty() || (st.frame_counter % interval == 0) ||
                               st.cached_k != k || st.cached_cs != static_cast<int>(cs));
    ++st.frame_counter;

    if (need_cluster) {
        cv::resize(bgr, st.small, cv::Size(48, 48), 0.0, 0.0, cv::INTER_AREA);
        const cv::Mat* src_cluster = &st.small;
        if (cs == GST_CV_PALETTE_LAB) {
            cv::cvtColor(st.small, st.converted, cv::COLOR_BGR2Lab);
            src_cluster = &st.converted;
        }
        src_cluster->reshape(1, src_cluster->rows * src_cluster->cols)
            .convertTo(st.samples, CV_32F);

        const int k_eff = std::min(k, st.samples.rows);
        if (k_eff >= 1) {
            const cv::TermCriteria crit(cv::TermCriteria::EPS + cv::TermCriteria::MAX_ITER, 10,
                                        1.0);
            cv::kmeans(st.samples, k_eff, st.labels, crit, 1, cv::KMEANS_PP_CENTERS, st.centers);

            std::vector<int> counts(static_cast<size_t>(k_eff), 0);
            for (int i = 0; i < st.labels.rows; ++i) {
                const int lbl = st.labels.at<int>(i, 0);
                if (lbl >= 0 && lbl < k_eff) {
                    ++counts[static_cast<size_t>(lbl)];
                }
            }

            cv::Mat c8;
            st.centers.convertTo(c8, CV_8U);
            c8 = c8.reshape(3, 1);
            if (cs == GST_CV_PALETTE_LAB) {
                cv::cvtColor(c8, c8, cv::COLOR_Lab2BGR);
            }

            std::vector<std::pair<int, cv::Vec3b>> ranked;
            ranked.reserve(static_cast<size_t>(k_eff));
            for (int i = 0; i < k_eff; ++i) {
                ranked.emplace_back(counts[static_cast<size_t>(i)], c8.at<cv::Vec3b>(0, i));
            }
            std::sort(ranked.begin(), ranked.end(),
                      [](const auto& a, const auto& b) { return a.first > b.first; });

            st.palette.clear();
            st.palette.reserve(ranked.size());
            for (const auto& entry : ranked) {
                st.palette.push_back(entry.second);
            }
            st.cached_k = k;
            st.cached_cs = static_cast<int>(cs);
        }
    }

    if (st.palette.empty()) {
        return GST_FLOW_OK;
    }

    if (quantize) {
        for (int y = 0; y < bgr.rows; ++y) {
            auto* row = bgr.ptr<cv::Vec3b>(y);
            for (int x = 0; x < bgr.cols; ++x) {
                const cv::Vec3b px = row[x];
                int best_dist = std::numeric_limits<int>::max();
                cv::Vec3b best_col = st.palette[0];
                for (const auto& col : st.palette) {
                    const int db = static_cast<int>(px[0]) - static_cast<int>(col[0]);
                    const int dg = static_cast<int>(px[1]) - static_cast<int>(col[1]);
                    const int dr = static_cast<int>(px[2]) - static_cast<int>(col[2]);
                    const int dist = db * db + dg * dg + dr * dr;
                    if (dist < best_dist) {
                        best_dist = dist;
                        best_col = col;
                    }
                }
                row[x] = best_col;
            }
        }
    }

    if (show_swatches && bgr.rows >= 28 && bgr.cols >= 16) {
        const int bar_h = std::min(28, bgr.rows / 4);
        const int y0 = bgr.rows - bar_h;
        const int n = static_cast<int>(st.palette.size());
        for (int i = 0; i < n; ++i) {
            const int x0 = (i * bgr.cols) / n;
            const int x1 = ((i + 1) * bgr.cols) / n;
            const cv::Vec3b c = st.palette[static_cast<size_t>(i)];
            cv::rectangle(bgr, cv::Point(x0, y0), cv::Point(x1, bgr.rows),
                          cv::Scalar(c[0], c[1], c[2]), cv::FILLED);
        }
    }

    gstcv::from_bgr(bgr, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_palette_class_init(GstCvPaletteClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_palette_set_property;
    gobject_class->get_property = gst_cv_palette_get_property;
    gobject_class->finalize = gst_cv_palette_finalize;

    g_object_class_install_property(gobject_class, PROP_K,
                                    g_param_spec_int("k", "Clusters",
                                                     "Number of dominant palette colors", 2, 12, 5,
                                                     gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_COLOR_SPACE,
                                    g_param_spec_enum("color-space", "Color Space",
                                                      "Clustering color space",
                                                      GST_TYPE_CV_PALETTE_COLOR_SPACE,
                                                      GST_CV_PALETTE_LAB, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_QUANTIZE,
                                    g_param_spec_boolean("quantize", "Quantize",
                                                         "Quantize frame pixels to palette colors",
                                                         FALSE, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SHOW_SWATCHES,
                                    g_param_spec_boolean("show-swatches", "Show Swatches",
                                                         "Draw dominant color bar overlay", TRUE,
                                                         gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_ANALYZE_INTERVAL,
                                    g_param_spec_int("analyze-interval", "Analyze Interval",
                                                     "Re-cluster every N frames", 1, 60, 5,
                                                     gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV K-Means Color Palette",
                               "Filter/Effect/Video/Studio",
                               "Dominant color extraction and palette quantization via cv::kmeans");

    base_class->before_transform = gst_cv_palette_before_transform;
    vfilter_class->set_info = gst_cv_palette_set_info;
    vfilter_class->transform_frame_ip = gst_cv_palette_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_palette_debug, "cvpalette", 0, "OpenCV K-means palette filter");
}

static void gst_cv_palette_init(GstCvPalette* self) {
    self->k = 5;
    self->color_space = GST_CV_PALETTE_LAB;
    self->quantize = FALSE;
    self->show_swatches = TRUE;
    self->analyze_interval = 5;
    gstcv::init_state(self->state);
}

#include "plugins/studio/gstcvfeatures.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

GST_DEBUG_CATEGORY_STATIC(gst_cv_features_debug);
#define GST_CAT_DEFAULT gst_cv_features_debug

enum {
    PROP_0,
    PROP_MAX_CORNERS,
    PROP_QUALITY,
    PROP_DRAW_LINES,
    PROP_DRAW_CIRCLES,
};

struct FeaturesState {
    cv::Mat gray_scratch;
    cv::Mat small_gray;
    cv::Mat edges;
};

struct _GstCvFeatures {
    GstVideoFilter parent;
    gint max_corners;
    gdouble quality;
    gboolean draw_lines;
    gboolean draw_circles;
    FeaturesState* state;
};

G_DEFINE_TYPE(GstCvFeatures, gst_cv_features, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

static void gst_cv_features_set_property(GObject* obj, guint prop_id, const GValue* value,
                                         GParamSpec* pspec) {
    GstCvFeatures* self = GST_CV_FEATURES(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MAX_CORNERS:
        self->max_corners = g_value_get_int(value);
        break;
    case PROP_QUALITY:
        self->quality = g_value_get_double(value);
        break;
    case PROP_DRAW_LINES:
        self->draw_lines = g_value_get_boolean(value);
        break;
    case PROP_DRAW_CIRCLES:
        self->draw_circles = g_value_get_boolean(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_features_get_property(GObject* obj, guint prop_id, GValue* value,
                                         GParamSpec* pspec) {
    GstCvFeatures* self = GST_CV_FEATURES(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_MAX_CORNERS:
        g_value_set_int(value, self->max_corners);
        break;
    case PROP_QUALITY:
        g_value_set_double(value, self->quality);
        break;
    case PROP_DRAW_LINES:
        g_value_set_boolean(value, self->draw_lines);
        break;
    case PROP_DRAW_CIRCLES:
        g_value_set_boolean(value, self->draw_circles);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_features_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                         GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                         GstVideoInfo* /*out_info*/
) {
    GstCvFeatures* self = GST_CV_FEATURES(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_features_finalize(GObject* obj) {
    GstCvFeatures* self = GST_CV_FEATURES(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_features_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_features_transform_frame_ip(GstVideoFilter* filter,
                                                        GstVideoFrame* frame) {
    GstCvFeatures* self = GST_CV_FEATURES(filter);

    int max_corners = 60;
    double quality = 0.02;
    gboolean draw_lines = FALSE;
    gboolean draw_circles = FALSE;
    {
        gstcv::ObjectLock lock(self);
        max_corners = std::clamp(self->max_corners, 10, 200);
        quality = std::clamp(self->quality, 0.005, 0.2);
        draw_lines = self->draw_lines;
        draw_circles = self->draw_circles;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    if (img.cols < 32 || img.rows < 32) {
        return GST_FLOW_OK;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);

    cv::Mat gray = gstcv::extract_grayscale(frame, self->state->gray_scratch);
    if (gray.empty()) {
        GST_ERROR_OBJECT(self, "Failed to extract grayscale plane");
        return GST_FLOW_ERROR;
    }

    const cv::Size half(std::max(16, gray.cols / 2), std::max(16, gray.rows / 2));
    cv::resize(gray, self->state->small_gray, half, 0.0, 0.0, cv::INTER_AREA);
    const double sx = static_cast<double>(img.cols) / static_cast<double>(half.width);
    const double sy = static_cast<double>(img.rows) / static_cast<double>(half.height);

    std::vector<cv::Point2f> corners;
    cv::goodFeaturesToTrack(self->state->small_gray, corners, max_corners, quality, 8.0);

    const cv::Scalar cyan = gstcv::make_color_scalar(fmt, 0, 235, 255);
    const cv::Scalar amber = gstcv::make_color_scalar(fmt, 255, 190, 40);
    const cv::Scalar lime = gstcv::make_color_scalar(fmt, 80, 255, 140);

    for (const auto& pt : corners) {
        const int x = std::clamp(static_cast<int>(std::lround(pt.x * sx)), 0, img.cols - 1);
        const int y = std::clamp(static_cast<int>(std::lround(pt.y * sy)), 0, img.rows - 1);
        cv::circle(img, {x, y}, 4, cyan, 1, cv::LINE_AA);
        cv::line(img, {std::max(0, x - 6), y}, {std::min(img.cols - 1, x + 6), y}, cyan, 1);
        cv::line(img, {x, std::max(0, y - 6)}, {x, std::min(img.rows - 1, y + 6)}, cyan, 1);
    }

    std::size_t line_count = 0;
    if (draw_lines) {
        cv::Canny(self->state->small_gray, self->state->edges, 60.0, 150.0);
        std::vector<cv::Vec4i> lines;
        cv::HoughLinesP(self->state->edges, lines, 1.0, CV_PI / 180.0, 40, 20.0, 10.0);
        line_count = lines.size();
        for (const auto& l : lines) {
            const cv::Point p1(static_cast<int>(l[0] * sx), static_cast<int>(l[1] * sy));
            const cv::Point p2(static_cast<int>(l[2] * sx), static_cast<int>(l[3] * sy));
            cv::line(img, p1, p2, amber, 1, cv::LINE_AA);
        }
    }

    std::size_t circle_count = 0;
    if (draw_circles) {
        cv::GaussianBlur(self->state->small_gray, self->state->small_gray, cv::Size(5, 5), 1.5);
        std::vector<cv::Vec3f> circles;
        const int max_r = std::max(10, std::min(half.width, half.height) / 3);
        cv::HoughCircles(self->state->small_gray, circles, cv::HOUGH_GRADIENT, 1.5, 30.0, 100.0,
                         45.0, 8, max_r);
        circle_count = circles.size();
        for (const auto& c : circles) {
            const cv::Point center(static_cast<int>(c[0] * sx), static_cast<int>(c[1] * sy));
            const int r = static_cast<int>(c[2] * ((sx + sy) * 0.5));
            cv::circle(img, center, r, lime, 1, cv::LINE_AA);
            cv::circle(img, center, 2, lime, cv::FILLED);
        }
    }

    if (img.cols >= 120 && img.rows >= 40) {
        const std::string badge = "FEAT C:" + std::to_string(corners.size()) +
                                  " L:" + std::to_string(line_count) +
                                  " O:" + std::to_string(circle_count);
        cv::putText(img, badge, {10, img.rows - 12}, cv::FONT_HERSHEY_SIMPLEX, 0.45, cyan, 1,
                    cv::LINE_AA);
    }

    return GST_FLOW_OK;
}

static void gst_cv_features_class_init(GstCvFeaturesClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_features_set_property;
    gobject_class->get_property = gst_cv_features_get_property;
    gobject_class->finalize = gst_cv_features_finalize;

    g_object_class_install_property(gobject_class, PROP_MAX_CORNERS,
                                    g_param_spec_int("max-corners", "Max Corners",
                                                     "Maximum tracked Shi-Tomasi corners", 10, 200,
                                                     60, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_QUALITY,
                                    g_param_spec_double("quality", "Quality Level",
                                                        "Minimum accepted corner quality", 0.005,
                                                        0.2, 0.02, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_DRAW_LINES,
                                    g_param_spec_boolean("draw-lines", "Draw Lines",
                                                         "Overlay probabilistic Hough lines", FALSE,
                                                         gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_DRAW_CIRCLES,
                                    g_param_spec_boolean("draw-circles", "Draw Circles",
                                                         "Overlay Hough circles", FALSE,
                                                         gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV Optical Feature HUD", "Filter/Effect/Video/Telemetry",
        "Sci-fi HUD highlighting corners, optional Hough lines, and circles");

    vfilter_class->set_info = gst_cv_features_set_info;
    vfilter_class->transform_frame_ip = gst_cv_features_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_features_debug, "cvfeatures", 0, "OpenCV optical feature HUD");
}

static void gst_cv_features_init(GstCvFeatures* self) {
    self->max_corners = 60;
    self->quality = 0.02;
    self->draw_lines = FALSE;
    self->draw_circles = FALSE;
    gstcv::init_state(self->state);
}

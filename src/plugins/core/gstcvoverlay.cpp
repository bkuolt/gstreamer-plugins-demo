#include "plugins/core/gstcvoverlay.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/cv_meta.hpp"
#include "common/gst_raii.hpp"
#include "common/v4l2_controls.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

GST_DEBUG_CATEGORY_STATIC(gst_cv_overlay_debug);
#define GST_CAT_DEFAULT gst_cv_overlay_debug

enum {
    PROP_0,
    PROP_HUD,
    PROP_CROSSHAIR,
    PROP_GRID,
    PROP_DRAW_META,
    PROP_HISTOGRAM,
    PROP_V4L2_DEVICE,
    PROP_V4L2_POLL_INTERVAL,
    PROP_TITLE,
    PROP_HUD_OPACITY,
};

struct OverlayState {
    std::string v4l2_device;
    std::string title;
    guint64 frame_count = 0;
    guint64 window_frames = 0;
    gint64 last_fps_time_us = 0;
    gdouble current_fps = 0.0;
    std::string last_v4l2_device;
    gstcv::V4l2ControlSnapshot v4l2_cache;
};

struct _GstCvOverlay {
    GstVideoFilter parent;
    gboolean hud;
    gboolean crosshair;
    gboolean grid;
    gboolean draw_meta;
    gboolean histogram;
    guint v4l2_poll_interval;
    gdouble hud_opacity;
    OverlayState* state;
};

G_DEFINE_TYPE(GstCvOverlay, gst_cv_overlay, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

namespace {

void draw_alpha_box(cv::Mat& frame, cv::Rect rect, const cv::Scalar& bg, double opacity) {
    rect &= cv::Rect(0, 0, frame.cols, frame.rows);
    if (rect.width <= 0 || rect.height <= 0) {
        return;
    }
    cv::Mat roi = frame(rect);
    const cv::Mat overlay(rect.size(), frame.type(), bg);
    cv::addWeighted(overlay, opacity, roi, 1.0 - opacity, 0.0, roi);
}

void draw_grid(cv::Mat& frame, GstVideoFormat fmt) {
    const cv::Scalar line_color = gstcv::make_color_scalar(fmt, 200, 210, 220);
    const cv::Scalar safe_color = gstcv::make_color_scalar(fmt, 120, 140, 160);

    const int x1 = frame.cols / 3;
    const int x2 = (2 * frame.cols) / 3;
    const int y1 = frame.rows / 3;
    const int y2 = (2 * frame.rows) / 3;

    cv::line(frame, {x1, 0}, {x1, frame.rows - 1}, line_color, 1);
    cv::line(frame, {x2, 0}, {x2, frame.rows - 1}, line_color, 1);
    cv::line(frame, {0, y1}, {frame.cols - 1, y1}, line_color, 1);
    cv::line(frame, {0, y2}, {frame.cols - 1, y2}, line_color, 1);

    const int mx = frame.cols / 20;
    const int my = frame.rows / 20;
    if (frame.cols - 2 * mx > 4 && frame.rows - 2 * my > 4) {
        cv::rectangle(frame, cv::Rect(mx, my, frame.cols - 2 * mx, frame.rows - 2 * my), safe_color,
                      1);
    }
}

void draw_crosshair(cv::Mat& frame, GstVideoFormat fmt) {
    const cv::Scalar color = gstcv::make_color_scalar(fmt, 0, 240, 255);
    const int cx = frame.cols / 2;
    const int cy = frame.rows / 2;
    const int arm = std::clamp(std::min(frame.cols, frame.rows) / 14, 10, 32);
    const int gap = 5;

    cv::line(frame, {cx - arm, cy}, {cx - gap, cy}, color, 1);
    cv::line(frame, {cx + gap, cy}, {cx + arm, cy}, color, 1);
    cv::line(frame, {cx, cy - arm}, {cx, cy - gap}, color, 1);
    cv::line(frame, {cx, cy + gap}, {cx, cy + arm}, color, 1);
    cv::circle(frame, {cx, cy}, 3, color, 1);
}

void draw_meta_boxes(cv::Mat& frame, GstVideoFormat fmt, const GstCvAnalysisMeta* meta) {
    if (!meta || !meta->has_motion_boxes || meta->num_boxes == 0) {
        return;
    }

    const cv::Scalar box_color = gstcv::make_color_scalar(fmt, 255, 190, 0);
    const cv::Scalar text_color = gstcv::make_color_scalar(fmt, 255, 255, 255);
    const cv::Rect bounds(0, 0, frame.cols, frame.rows);
    const guint count = std::min<guint>(meta->num_boxes, GST_CV_MAX_BOXES);

    for (guint i = 0; i < count; ++i) {
        const GstCvBox& b = meta->boxes[i];
        cv::Rect rect(b.x, b.y, b.width, b.height);
        rect &= bounds;
        if (rect.width <= 0 || rect.height <= 0) {
            continue;
        }
        cv::rectangle(frame, rect, box_color, 2);
        const int label_y = std::max(16, rect.y - 4);
        const char* label = b.label[0] != '\0' ? b.label : "motion";
        cv::putText(frame, label, {rect.x, label_y}, cv::FONT_HERSHEY_SIMPLEX, 0.45, text_color, 1,
                    cv::LINE_AA);
    }
}

std::string opt_int_str(const std::optional<int32_t>& val) {
    return val.has_value() ? std::to_string(*val) : "N/A";
}

void draw_hud(cv::Mat& frame, GstVideoFormat fmt, const OverlayState& st,
              const GstCvAnalysisMeta* meta, const std::string& title, const std::string& v4l2_dev,
              double opacity) {
    if (frame.cols < 40 || frame.rows < 40) {
        return;
    }

    std::vector<std::string> lines;
    if (!title.empty()) {
        lines.push_back(title);
    }

    {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(1) << "FPS: " << st.current_fps << " | #"
            << st.frame_count;
        lines.push_back(oss.str());
    }

    {
        std::ostringstream oss;
        oss << "RES: " << frame.cols << "x" << frame.rows << " (" << gstcv::format_name(fmt) << ")";
        lines.push_back(oss.str());
    }

    const bool has_focus = (meta != nullptr && meta->has_focus_metrics == TRUE);
    if (has_focus) {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(1) << "SHARP: " << meta->sharpness_score
            << "  LUMA: " << meta->mean_luma;
        lines.push_back(oss.str());
    }

    if (!v4l2_dev.empty()) {
        if (st.v4l2_cache.device_accessible) {
            lines.push_back("CAM: " + st.v4l2_cache.card_name);
            lines.push_back("EXP:" + opt_int_str(st.v4l2_cache.exposure_absolute) +
                            " GAIN:" + opt_int_str(st.v4l2_cache.gain) +
                            " FOC:" + opt_int_str(st.v4l2_cache.focus_absolute));
        } else {
            lines.push_back("CAM: " + v4l2_dev + " (unavailable)");
        }
    }

    const int w = std::min(310, frame.cols - 16);
    const int h = 12 + static_cast<int>(lines.size()) * 18 + (has_focus ? 16 : 0);
    if (w <= 0 || h <= 0) {
        return;
    }

    const cv::Rect panel(8, 8, w, std::min(h, frame.rows - 16));
    draw_alpha_box(frame, panel, gstcv::make_color_scalar(fmt, 12, 16, 22), opacity);
    cv::rectangle(frame, panel, gstcv::make_color_scalar(fmt, 60, 75, 95), 1);

    const cv::Scalar text_color = gstcv::make_color_scalar(fmt, 230, 237, 243);
    int y = panel.y + 18;
    for (const auto& line : lines) {
        if (y > panel.y + panel.height - 4) {
            break;
        }
        cv::putText(frame, line, {panel.x + 8, y}, cv::FONT_HERSHEY_SIMPLEX, 0.45, text_color, 1,
                    cv::LINE_AA);
        y += 18;
    }

    if (has_focus && panel.width > 24 && y + 6 < panel.y + panel.height) {
        const int bar_w = panel.width - 16;
        const int bar_h = 6;
        const int bar_x = panel.x + 8;
        const int bar_y = y - 4;
        const double norm = std::clamp(meta->sharpness_score / 500.0, 0.0, 1.0);
        const int fill_w = static_cast<int>(std::lround(bar_w * norm));

        cv::rectangle(frame, cv::Rect(bar_x, bar_y, bar_w, bar_h),
                      gstcv::make_color_scalar(fmt, 45, 55, 70), cv::FILLED);
        if (fill_w > 0) {
            cv::rectangle(frame, cv::Rect(bar_x, bar_y, fill_w, bar_h),
                          gstcv::make_color_scalar(fmt, 16, 185, 129), cv::FILLED);
        }
    }
}

void draw_histogram(cv::Mat& frame, GstVideoFormat fmt, double opacity) {
    if (frame.cols < 180 || frame.rows < 120) {
        return;
    }

    const cv::Rect box(frame.cols - 172, frame.rows - 84, 164, 76);
    draw_alpha_box(frame, box, gstcv::make_color_scalar(fmt, 12, 16, 22), opacity);
    cv::rectangle(frame, box, gstcv::make_color_scalar(fmt, 60, 75, 95), 1);

    const bool is_rgb = (fmt == GST_VIDEO_FORMAT_RGB || fmt == GST_VIDEO_FORMAT_RGBA);
    const int hist_size = 32;
    const float range[] = {0.0F, 256.0F};
    const float* ranges[] = {range};
    const int base_x = box.x + 6;
    const int base_y = box.y + box.height - 8;
    const double step_x = static_cast<double>(box.width - 12) / static_cast<double>(hist_size - 1);

    for (int ch = 0; ch < 3; ++ch) {
        cv::Mat hist;
        cv::calcHist(&frame, 1, &ch, cv::Mat(), hist, 1, &hist_size, ranges);
        cv::normalize(hist, hist, 0.0, 58.0, cv::NORM_MINMAX);

        cv::Scalar color;
        if (ch == 0) {
            color = is_rgb ? gstcv::make_color_scalar(fmt, 255, 70, 70)
                           : gstcv::make_color_scalar(fmt, 70, 140, 255);
        } else if (ch == 1) {
            color = gstcv::make_color_scalar(fmt, 70, 240, 100);
        } else {
            color = is_rgb ? gstcv::make_color_scalar(fmt, 70, 140, 255)
                           : gstcv::make_color_scalar(fmt, 255, 70, 70);
        }

        for (int i = 1; i < hist_size; ++i) {
            const int x0 = base_x + static_cast<int>(std::lround((i - 1) * step_x));
            const int y0 = base_y - static_cast<int>(std::lround(hist.at<float>(i - 1)));
            const int x1 = base_x + static_cast<int>(std::lround(i * step_x));
            const int y1 = base_y - static_cast<int>(std::lround(hist.at<float>(i)));
            cv::line(frame, {x0, y0}, {x1, y1}, color, 1, cv::LINE_AA);
        }
    }
}

} // namespace

static void gst_cv_overlay_set_property(GObject* object, guint prop_id, const GValue* value,
                                        GParamSpec* pspec) {
    GstCvOverlay* self = GST_CV_OVERLAY(object);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_HUD:
        self->hud = g_value_get_boolean(value);
        break;
    case PROP_CROSSHAIR:
        self->crosshair = g_value_get_boolean(value);
        break;
    case PROP_GRID:
        self->grid = g_value_get_boolean(value);
        break;
    case PROP_DRAW_META:
        self->draw_meta = g_value_get_boolean(value);
        break;
    case PROP_HISTOGRAM:
        self->histogram = g_value_get_boolean(value);
        break;
    case PROP_V4L2_DEVICE: {
        const gchar* raw = g_value_get_string(value);
        self->state->v4l2_device = raw ? raw : "";
        break;
    }
    case PROP_V4L2_POLL_INTERVAL:
        self->v4l2_poll_interval = g_value_get_uint(value);
        break;
    case PROP_TITLE: {
        const gchar* raw = g_value_get_string(value);
        self->state->title = raw ? raw : "";
        break;
    }
    case PROP_HUD_OPACITY:
        self->hud_opacity = g_value_get_double(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void gst_cv_overlay_get_property(GObject* object, guint prop_id, GValue* value,
                                        GParamSpec* pspec) {
    GstCvOverlay* self = GST_CV_OVERLAY(object);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_HUD:
        g_value_set_boolean(value, self->hud);
        break;
    case PROP_CROSSHAIR:
        g_value_set_boolean(value, self->crosshair);
        break;
    case PROP_GRID:
        g_value_set_boolean(value, self->grid);
        break;
    case PROP_DRAW_META:
        g_value_set_boolean(value, self->draw_meta);
        break;
    case PROP_HISTOGRAM:
        g_value_set_boolean(value, self->histogram);
        break;
    case PROP_V4L2_DEVICE:
        g_value_set_string(value, self->state->v4l2_device.c_str());
        break;
    case PROP_V4L2_POLL_INTERVAL:
        g_value_set_uint(value, self->v4l2_poll_interval);
        break;
    case PROP_TITLE:
        g_value_set_string(value, self->state->title.c_str());
        break;
    case PROP_HUD_OPACITY:
        g_value_set_double(value, self->hud_opacity);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, prop_id, pspec);
        break;
    }
}

static void gst_cv_overlay_before_transform(GstBaseTransform* trans, GstBuffer* /*buffer*/) {
    GstCvOverlay* self = GST_CV_OVERLAY(trans);
    bool noop = false;
    {
        gstcv::ObjectLock lock(self);
        noop =
            !self->hud && !self->crosshair && !self->grid && !self->draw_meta && !self->histogram;
    }
    gst_base_transform_set_passthrough(trans, noop ? TRUE : FALSE);
}

static gboolean gst_cv_overlay_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                        GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                        GstVideoInfo* /*out_info*/
) {
    GstCvOverlay* self = GST_CV_OVERLAY(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static gboolean gst_cv_overlay_stop(GstBaseTransform* trans) {
    GstCvOverlay* self = GST_CV_OVERLAY(trans);
    if (self->state) {
        self->state->frame_count = 0;
        self->state->window_frames = 0;
        self->state->last_fps_time_us = 0;
        self->state->current_fps = 0.0;
        self->state->last_v4l2_device.clear();
        self->state->v4l2_cache = gstcv::V4l2ControlSnapshot{};
    }
    return TRUE;
}

static void gst_cv_overlay_finalize(GObject* object) {
    GstCvOverlay* self = GST_CV_OVERLAY(object);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_overlay_parent_class)->finalize(object);
}

static GstFlowReturn gst_cv_overlay_transform_frame_ip(GstVideoFilter* filter,
                                                       GstVideoFrame* frame) {
    GstCvOverlay* self = GST_CV_OVERLAY(filter);

    gboolean hud = TRUE;
    gboolean crosshair = FALSE;
    gboolean grid = FALSE;
    gboolean draw_meta = TRUE;
    gboolean histogram = FALSE;
    std::string v4l2_dev;
    guint poll_interval = 30;
    std::string title;
    gdouble opacity = 0.65;
    {
        gstcv::ObjectLock lock(self);
        hud = self->hud;
        crosshair = self->crosshair;
        grid = self->grid;
        draw_meta = self->draw_meta;
        histogram = self->histogram;
        v4l2_dev = self->state->v4l2_device;
        poll_interval = self->v4l2_poll_interval > 0 ? self->v4l2_poll_interval : 30;
        title = self->state->title;
        opacity = self->hud_opacity;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }

    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);

    const gint64 now_us = g_get_monotonic_time();
    if (self->state->last_fps_time_us == 0) {
        self->state->last_fps_time_us = now_us;
    }
    ++self->state->frame_count;
    ++self->state->window_frames;
    const gint64 elapsed_us = now_us - self->state->last_fps_time_us;
    if (elapsed_us >= 500000) {
        self->state->current_fps =
            static_cast<double>(self->state->window_frames) * 1e6 / static_cast<double>(elapsed_us);
        self->state->window_frames = 0;
        self->state->last_fps_time_us = now_us;
    }

    if (hud && !v4l2_dev.empty()) {
        if (((self->state->frame_count - 1) % poll_interval) == 0 ||
            self->state->last_v4l2_device != v4l2_dev) {
            self->state->v4l2_cache = gstcv::read_v4l2_controls(v4l2_dev);
            self->state->last_v4l2_device = v4l2_dev;
        }
    }

    const GstCvAnalysisMeta* meta = gst_buffer_get_cv_analysis_meta(frame->buffer);

    if (grid) {
        draw_grid(img, fmt);
    }
    if (crosshair) {
        draw_crosshair(img, fmt);
    }
    if (draw_meta) {
        draw_meta_boxes(img, fmt, meta);
    }
    if (hud) {
        draw_hud(img, fmt, *self->state, meta, title, v4l2_dev, opacity);
    }
    if (histogram) {
        draw_histogram(img, fmt, opacity);
    }

    return GST_FLOW_OK;
}

static void gst_cv_overlay_class_init(GstCvOverlayClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_overlay_set_property;
    gobject_class->get_property = gst_cv_overlay_get_property;
    gobject_class->finalize = gst_cv_overlay_finalize;

    g_object_class_install_property(
        gobject_class, PROP_HUD,
        g_param_spec_boolean("hud", "Telemetry HUD",
                             "Render semi-transparent telemetry HUD overlay", TRUE,
                             gstcv::kPropReadWrite));

    g_object_class_install_property(gobject_class, PROP_CROSSHAIR,
                                    g_param_spec_boolean("crosshair", "Center Crosshair",
                                                         "Render center alignment crosshair", FALSE,
                                                         gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_GRID,
        g_param_spec_boolean("grid", "Rule-of-Thirds Grid",
                             "Render rule-of-thirds and safe-area composition grid", FALSE,
                             gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_DRAW_META,
        g_param_spec_boolean("draw-meta", "Draw Analysis Metadata",
                             "Render motion bounding boxes from GstCvAnalysisMeta", TRUE,
                             gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_HISTOGRAM,
        g_param_spec_boolean("histogram", "RGB Histogram",
                             "Render 32-bin live RGB histogram in the bottom-right corner", FALSE,
                             gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_V4L2_DEVICE,
        g_param_spec_string("v4l2-device", "V4L2 Device",
                            "Optional V4L2 device path to poll camera controls for HUD display", "",
                            gstcv::kPropReadWrite));

    g_object_class_install_property(gobject_class, PROP_V4L2_POLL_INTERVAL,
                                    g_param_spec_uint("v4l2-poll-interval", "V4L2 Poll Interval",
                                                      "Poll V4L2 camera controls every N frames", 1,
                                                      300, 30, gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_TITLE,
        g_param_spec_string("title", "HUD Title",
                            "Optional custom title shown at the top of the HUD", "",
                            gstcv::kPropReadWrite));

    g_object_class_install_property(
        gobject_class, PROP_HUD_OPACITY,
        g_param_spec_double("hud-opacity", "HUD Opacity",
                            "Background opacity for HUD and histogram panels", 0.0, 1.0, 0.65,
                            gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV Telemetry & Graphics Overlay", "Filter/Effect/Video",
        "Renders HUD telemetry, rule-of-thirds grid, crosshair, metadata boxes, and RGB histogram");

    base_class->before_transform = gst_cv_overlay_before_transform;
    base_class->stop = gst_cv_overlay_stop;
    vfilter_class->set_info = gst_cv_overlay_set_info;
    vfilter_class->transform_frame_ip = gst_cv_overlay_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_overlay_debug, "cvoverlay", 0,
                            "OpenCV telemetry and graphics overlay");
}

static void gst_cv_overlay_init(GstCvOverlay* self) {
    self->hud = TRUE;
    self->crosshair = FALSE;
    self->grid = FALSE;
    self->draw_meta = TRUE;
    self->histogram = FALSE;
    self->v4l2_poll_interval = 30;
    self->hud_opacity = 0.65;
    gstcv::init_state(self->state);
}

#include "plugins/studio/gstcvthermal.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cstdint>

GST_DEBUG_CATEGORY_STATIC(gst_cv_thermal_debug);
#define GST_CAT_DEFAULT gst_cv_thermal_debug

enum {
    PROP_0,
    PROP_PALETTE,
    PROP_AUTO_RANGE,
    PROP_SHOW_SCALE,
};

struct ThermalState {
    cv::Mat gray_scratch;
    cv::Mat norm_gray;
    cv::Mat colored;
    cv::Mat scale_bar;
    int cached_bar_h = 0;
    int cached_cmap = -1;
};

struct _GstCvThermal {
    GstVideoFilter parent;
    GstCvThermalPalette palette;
    gboolean auto_range;
    gboolean show_scale;
    ThermalState* state;
};

G_DEFINE_TYPE(GstCvThermal, gst_cv_thermal, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_thermal_palette_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_THERMAL_TURBO, "Turbo colormap", "turbo"},
            {GST_CV_THERMAL_INFERNO, "Inferno colormap", "inferno"},
            {GST_CV_THERMAL_JET, "Jet colormap", "jet"},
            {GST_CV_THERMAL_HOT, "Hot colormap", "hot"},
            {GST_CV_THERMAL_MAGMA, "Magma colormap", "magma"},
            {GST_CV_THERMAL_VIRIDIS, "Viridis colormap", "viridis"},
            {GST_CV_THERMAL_OCEAN, "Ocean colormap", "ocean"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvThermalPalette", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static int to_cv_colormap(GstCvThermalPalette p) noexcept {
    switch (p) {
    case GST_CV_THERMAL_INFERNO:
        return cv::COLORMAP_INFERNO;
    case GST_CV_THERMAL_JET:
        return cv::COLORMAP_JET;
    case GST_CV_THERMAL_HOT:
        return cv::COLORMAP_HOT;
    case GST_CV_THERMAL_MAGMA:
        return cv::COLORMAP_MAGMA;
    case GST_CV_THERMAL_VIRIDIS:
        return cv::COLORMAP_VIRIDIS;
    case GST_CV_THERMAL_OCEAN:
        return cv::COLORMAP_OCEAN;
    case GST_CV_THERMAL_TURBO:
    default:
        return cv::COLORMAP_TURBO;
    }
}

static void gst_cv_thermal_set_property(GObject* obj, guint prop_id, const GValue* value,
                                        GParamSpec* pspec) {
    GstCvThermal* self = GST_CV_THERMAL(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_PALETTE:
        self->palette = static_cast<GstCvThermalPalette>(g_value_get_enum(value));
        break;
    case PROP_AUTO_RANGE:
        self->auto_range = g_value_get_boolean(value);
        break;
    case PROP_SHOW_SCALE:
        self->show_scale = g_value_get_boolean(value);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_thermal_get_property(GObject* obj, guint prop_id, GValue* value,
                                        GParamSpec* pspec) {
    GstCvThermal* self = GST_CV_THERMAL(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_PALETTE:
        g_value_set_enum(value, self->palette);
        break;
    case PROP_AUTO_RANGE:
        g_value_set_boolean(value, self->auto_range);
        break;
    case PROP_SHOW_SCALE:
        g_value_set_boolean(value, self->show_scale);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static gboolean gst_cv_thermal_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                        GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                        GstVideoInfo* /*out_info*/
) {
    GstCvThermal* self = GST_CV_THERMAL(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_thermal_finalize(GObject* obj) {
    GstCvThermal* self = GST_CV_THERMAL(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_thermal_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_thermal_transform_frame_ip(GstVideoFilter* filter,
                                                       GstVideoFrame* frame) {
    GstCvThermal* self = GST_CV_THERMAL(filter);

    int cmap = cv::COLORMAP_TURBO;
    gboolean auto_range = TRUE;
    gboolean show_scale = TRUE;
    {
        gstcv::ObjectLock lock(self);
        cmap = to_cv_colormap(self->palette);
        auto_range = self->auto_range;
        show_scale = self->show_scale;
    }

    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }
    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);

    cv::Mat gray = gstcv::extract_grayscale(frame, self->state->gray_scratch);
    if (gray.empty()) {
        GST_ERROR_OBJECT(self, "Failed to extract grayscale plane");
        return GST_FLOW_ERROR;
    }

    cv::Mat src_gray = gray;
    if (auto_range) {
        cv::normalize(gray, self->state->norm_gray, 0, 255, cv::NORM_MINMAX);
        src_gray = self->state->norm_gray;
    }

    cv::applyColorMap(src_gray, self->state->colored, cmap);

    if (show_scale && self->state->colored.cols >= 40 && self->state->colored.rows >= 40) {
        constexpr int kBarW = 12;
        const int bar_h = self->state->colored.rows - 24;
        if (self->state->cached_bar_h != bar_h || self->state->cached_cmap != cmap) {
            cv::Mat grad(bar_h, kBarW, CV_8UC1);
            for (int y = 0; y < bar_h; ++y) {
                const auto val = static_cast<uint8_t>(255 - (y * 255) / std::max(1, bar_h - 1));
                grad.row(y).setTo(val);
            }
            cv::applyColorMap(grad, self->state->scale_bar, cmap);
            self->state->cached_bar_h = bar_h;
            self->state->cached_cmap = cmap;
        }
        const cv::Rect bar_rect(self->state->colored.cols - kBarW - 8, 12, kBarW, bar_h);
        self->state->scale_bar.copyTo(self->state->colored(bar_rect));
        cv::rectangle(self->state->colored, bar_rect, cv::Scalar(240, 240, 240), 1);
    }

    gstcv::from_bgr(self->state->colored, img, fmt);
    return GST_FLOW_OK;
}

static void gst_cv_thermal_class_init(GstCvThermalClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_thermal_set_property;
    gobject_class->get_property = gst_cv_thermal_get_property;
    gobject_class->finalize = gst_cv_thermal_finalize;

    g_object_class_install_property(gobject_class, PROP_PALETTE,
                                    g_param_spec_enum("palette", "Palette",
                                                      "False-color thermal palette",
                                                      GST_TYPE_CV_THERMAL_PALETTE,
                                                      GST_CV_THERMAL_TURBO, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_AUTO_RANGE,
                                    g_param_spec_boolean("auto-range", "Auto Range",
                                                         "Normalize luminance range per frame",
                                                         TRUE, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SHOW_SCALE,
                                    g_param_spec_boolean("show-scale", "Show Scale",
                                                         "Draw thermal gradient legend bar", TRUE,
                                                         gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(
        element_class, "OpenCV False-Color Thermal Camera", "Filter/Effect/Video/FX",
        "Applies FLIR-style false-color thermal colormaps with optional scale bar");

    vfilter_class->set_info = gst_cv_thermal_set_info;
    vfilter_class->transform_frame_ip = gst_cv_thermal_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_thermal_debug, "cvthermal", 0, "OpenCV thermal camera filter");
}

static void gst_cv_thermal_init(GstCvThermal* self) {
    self->palette = GST_CV_THERMAL_TURBO;
    self->auto_range = TRUE;
    self->show_scale = TRUE;
    gstcv::init_state(self->state);
}

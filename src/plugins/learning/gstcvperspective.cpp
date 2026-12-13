#include "plugins/learning/gstcvperspective.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/cv_frame.hpp"
#include "common/gst_raii.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

GST_DEBUG_CATEGORY_STATIC(gst_cv_perspective_debug);
#define GST_CAT_DEFAULT gst_cv_perspective_debug

enum {
    PROP_0,
    PROP_TL_X,
    PROP_TL_Y,
    PROP_TR_X,
    PROP_TR_Y,
    PROP_BR_X,
    PROP_BR_Y,
    PROP_BL_X,
    PROP_BL_Y,
    PROP_SHOW_QUAD,
    PROP_INTERPOLATION,
};

struct PerspectiveState {
    cv::Mat bgr_scratch;
    cv::Mat copy;
    cv::Mat matrix;
    std::array<double, 8> cached_pts{};
    int cached_w = 0;
    int cached_h = 0;
    bool valid_matrix = false;
};

struct _GstCvPerspective {
    GstVideoFilter parent;
    gdouble tl_x;
    gdouble tl_y;
    gdouble tr_x;
    gdouble tr_y;
    gdouble br_x;
    gdouble br_y;
    gdouble bl_x;
    gdouble bl_y;
    gboolean show_quad;
    GstCvPerspectiveInterp interpolation;
    PerspectiveState* state;
};

G_DEFINE_TYPE(GstCvPerspective, gst_cv_perspective, GST_TYPE_VIDEO_FILTER)

static GstStaticPadTemplate sink_template = gstcv::make_color_sink_template();
static GstStaticPadTemplate src_template = gstcv::make_color_src_template();

GType gst_cv_perspective_interp_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_PERSPECTIVE_NEAREST, "Nearest neighbor", "nearest"},
            {GST_CV_PERSPECTIVE_LINEAR, "Bilinear interpolation", "linear"},
            {GST_CV_PERSPECTIVE_CUBIC, "Bicubic interpolation", "cubic"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvPerspectiveInterp", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static bool quad_is_valid_convex(const std::array<cv::Point2f, 4>& pts) noexcept {
    double first_sign = 0.0;
    for (int i = 0; i < 4; ++i) {
        const cv::Point2f& a = pts[static_cast<size_t>(i)];
        const cv::Point2f& b = pts[static_cast<size_t>((i + 1) % 4)];
        const cv::Point2f& c = pts[static_cast<size_t>((i + 2) % 4)];
        const double cross = static_cast<double>(b.x - a.x) * static_cast<double>(c.y - b.y) -
                             static_cast<double>(b.y - a.y) * static_cast<double>(c.x - b.x);
        const double tri_area = 0.5 * std::abs(cross);
        if (tri_area <= 10.0) {
            return false;
        }
        const double sign = (cross > 0.0) ? 1.0 : -1.0;
        if (i == 0) {
            first_sign = sign;
        } else if (sign != first_sign) {
            return false;
        }
    }
    return true;
}

static void gst_cv_perspective_set_property(GObject* obj, guint prop_id, const GValue* value,
                                            GParamSpec* pspec) {
    GstCvPerspective* self = GST_CV_PERSPECTIVE(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_TL_X:
        self->tl_x = g_value_get_double(value);
        break;
    case PROP_TL_Y:
        self->tl_y = g_value_get_double(value);
        break;
    case PROP_TR_X:
        self->tr_x = g_value_get_double(value);
        break;
    case PROP_TR_Y:
        self->tr_y = g_value_get_double(value);
        break;
    case PROP_BR_X:
        self->br_x = g_value_get_double(value);
        break;
    case PROP_BR_Y:
        self->br_y = g_value_get_double(value);
        break;
    case PROP_BL_X:
        self->bl_x = g_value_get_double(value);
        break;
    case PROP_BL_Y:
        self->bl_y = g_value_get_double(value);
        break;
    case PROP_SHOW_QUAD:
        self->show_quad = g_value_get_boolean(value);
        break;
    case PROP_INTERPOLATION:
        self->interpolation = static_cast<GstCvPerspectiveInterp>(g_value_get_enum(value));
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_perspective_get_property(GObject* obj, guint prop_id, GValue* value,
                                            GParamSpec* pspec) {
    GstCvPerspective* self = GST_CV_PERSPECTIVE(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_TL_X:
        g_value_set_double(value, self->tl_x);
        break;
    case PROP_TL_Y:
        g_value_set_double(value, self->tl_y);
        break;
    case PROP_TR_X:
        g_value_set_double(value, self->tr_x);
        break;
    case PROP_TR_Y:
        g_value_set_double(value, self->tr_y);
        break;
    case PROP_BR_X:
        g_value_set_double(value, self->br_x);
        break;
    case PROP_BR_Y:
        g_value_set_double(value, self->br_y);
        break;
    case PROP_BL_X:
        g_value_set_double(value, self->bl_x);
        break;
    case PROP_BL_Y:
        g_value_set_double(value, self->bl_y);
        break;
    case PROP_SHOW_QUAD:
        g_value_set_boolean(value, self->show_quad);
        break;
    case PROP_INTERPOLATION:
        g_value_set_enum(value, self->interpolation);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_perspective_before_transform(GstBaseTransform* trans, GstBuffer* /*buffer*/) {
    GstCvPerspective* self = GST_CV_PERSPECTIVE(trans);
    bool noop = false;
    {
        gstcv::ObjectLock lock(self);
        noop = (self->show_quad == FALSE && std::abs(self->tl_x - 0.0) < 1e-5 &&
                std::abs(self->tl_y - 0.0) < 1e-5 && std::abs(self->tr_x - 1.0) < 1e-5 &&
                std::abs(self->tr_y - 0.0) < 1e-5 && std::abs(self->br_x - 1.0) < 1e-5 &&
                std::abs(self->br_y - 1.0) < 1e-5 && std::abs(self->bl_x - 0.0) < 1e-5 &&
                std::abs(self->bl_y - 1.0) < 1e-5);
    }
    gst_base_transform_set_passthrough(trans, noop ? TRUE : FALSE);
}

static gboolean gst_cv_perspective_set_info(GstVideoFilter* filter, GstCaps* /*incaps*/,
                                            GstVideoInfo* in_info, GstCaps* /*outcaps*/,
                                            GstVideoInfo* /*out_info*/) {
    GstCvPerspective* self = GST_CV_PERSPECTIVE(filter);
    GST_INFO_OBJECT(self, "Negotiated %dx%d (%s)", GST_VIDEO_INFO_WIDTH(in_info),
                    GST_VIDEO_INFO_HEIGHT(in_info),
                    gst_video_format_to_string(GST_VIDEO_INFO_FORMAT(in_info)));
    return TRUE;
}

static void gst_cv_perspective_finalize(GObject* obj) {
    GstCvPerspective* self = GST_CV_PERSPECTIVE(obj);
    gstcv::destroy_state(self->state);
    G_OBJECT_CLASS(gst_cv_perspective_parent_class)->finalize(obj);
}

static GstFlowReturn gst_cv_perspective_transform_frame_ip(GstVideoFilter* filter,
                                                           GstVideoFrame* frame) {
    GstCvPerspective* self = GST_CV_PERSPECTIVE(filter);

    std::array<double, 8> pts{};
    bool show_quad = false;
    GstCvPerspectiveInterp interp = GST_CV_PERSPECTIVE_LINEAR;
    {
        gstcv::ObjectLock lock(self);
        pts = {self->tl_x, self->tl_y, self->tr_x, self->tr_y,
               self->br_x, self->br_y, self->bl_x, self->bl_y};
        show_quad = (self->show_quad != FALSE);
        interp = self->interpolation;
    }

    const GstVideoFormat fmt = GST_VIDEO_FRAME_FORMAT(frame);
    cv::Mat img = gstcv::wrap_plane0(frame);
    if (img.empty()) {
        GST_ERROR_OBJECT(self, "Unsupported or invalid video frame format");
        return GST_FLOW_ERROR;
    }

    const float wf = static_cast<float>(std::max(1, img.cols - 1));
    const float hf = static_cast<float>(std::max(1, img.rows - 1));
    const std::array<cv::Point2f, 4> src_pts = {{
        {static_cast<float>(pts[0]) * wf, static_cast<float>(pts[1]) * hf},
        {static_cast<float>(pts[2]) * wf, static_cast<float>(pts[3]) * hf},
        {static_cast<float>(pts[4]) * wf, static_cast<float>(pts[5]) * hf},
        {static_cast<float>(pts[6]) * wf, static_cast<float>(pts[7]) * hf},
    }};

    if (show_quad) {
        cv::Mat bgr = gstcv::to_bgr(img, fmt, self->state->bgr_scratch);
        if (bgr.empty()) {
            return GST_FLOW_ERROR;
        }
        std::vector<cv::Point> poly;
        poly.reserve(4);
        for (const auto& pt : src_pts) {
            poly.emplace_back(static_cast<int>(std::lround(pt.x)),
                              static_cast<int>(std::lround(pt.y)));
        }
        cv::polylines(bgr, poly, true, cv::Scalar(0, 255, 255), 2, cv::LINE_AA);
        for (const auto& pt : poly) {
            cv::circle(bgr, pt, 5, cv::Scalar(0, 128, 255), -1, cv::LINE_AA);
        }
        gstcv::from_bgr(bgr, img, fmt);
        return GST_FLOW_OK;
    }

    auto& st = *self->state;
    bool dirty = (st.cached_w != img.cols || st.cached_h != img.rows);
    for (size_t i = 0; i < pts.size() && !dirty; ++i) {
        if (std::abs(st.cached_pts[i] - pts[i]) > 1e-6) {
            dirty = true;
        }
    }

    if (dirty) {
        st.cached_w = img.cols;
        st.cached_h = img.rows;
        st.cached_pts = pts;
        if (!quad_is_valid_convex(src_pts)) {
            st.valid_matrix = false;
            GST_WARNING_OBJECT(self, "Degenerate or non-convex perspective quad; skipping warp");
        } else {
            const std::array<cv::Point2f, 4> dst_pts = {{
                {0.0F, 0.0F},
                {wf, 0.0F},
                {wf, hf},
                {0.0F, hf},
            }};
            st.matrix = cv::getPerspectiveTransform(src_pts.data(), dst_pts.data());
            st.valid_matrix = !st.matrix.empty();
        }
    }

    if (!st.valid_matrix) {
        return GST_FLOW_OK;
    }

    int cv_interp = cv::INTER_LINEAR;
    if (interp == GST_CV_PERSPECTIVE_NEAREST) {
        cv_interp = cv::INTER_NEAREST;
    } else if (interp == GST_CV_PERSPECTIVE_CUBIC) {
        cv_interp = cv::INTER_CUBIC;
    }

    img.copyTo(st.copy);
    cv::warpPerspective(st.copy, img, st.matrix, img.size(), cv_interp, cv::BORDER_CONSTANT,
                        cv::Scalar(0, 0, 0, 255));
    return GST_FLOW_OK;
}

static void gst_cv_perspective_class_init(GstCvPerspectiveClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);
    GstBaseTransformClass* base_class = GST_BASE_TRANSFORM_CLASS(klass);
    GstVideoFilterClass* vfilter_class = GST_VIDEO_FILTER_CLASS(klass);

    gobject_class->set_property = gst_cv_perspective_set_property;
    gobject_class->get_property = gst_cv_perspective_get_property;
    gobject_class->finalize = gst_cv_perspective_finalize;

    g_object_class_install_property(gobject_class, PROP_TL_X,
                                    g_param_spec_double("tl-x", "Top-Left X",
                                                        "Normalized top-left X coordinate", 0.0,
                                                        1.0, 0.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_TL_Y,
                                    g_param_spec_double("tl-y", "Top-Left Y",
                                                        "Normalized top-left Y coordinate", 0.0,
                                                        1.0, 0.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_TR_X,
                                    g_param_spec_double("tr-x", "Top-Right X",
                                                        "Normalized top-right X coordinate", 0.0,
                                                        1.0, 1.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_TR_Y,
                                    g_param_spec_double("tr-y", "Top-Right Y",
                                                        "Normalized top-right Y coordinate", 0.0,
                                                        1.0, 0.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_BR_X,
                                    g_param_spec_double("br-x", "Bottom-Right X",
                                                        "Normalized bottom-right X coordinate", 0.0,
                                                        1.0, 1.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_BR_Y,
                                    g_param_spec_double("br-y", "Bottom-Right Y",
                                                        "Normalized bottom-right Y coordinate", 0.0,
                                                        1.0, 1.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_BL_X,
                                    g_param_spec_double("bl-x", "Bottom-Left X",
                                                        "Normalized bottom-left X coordinate", 0.0,
                                                        1.0, 0.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_BL_Y,
                                    g_param_spec_double("bl-y", "Bottom-Left Y",
                                                        "Normalized bottom-left Y coordinate", 0.0,
                                                        1.0, 1.0, gstcv::kPropReadWrite));
    g_object_class_install_property(gobject_class, PROP_SHOW_QUAD,
                                    g_param_spec_boolean("show-quad", "Show Quad",
                                                         "Draw source quad instead of warping",
                                                         FALSE, gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_INTERPOLATION,
        g_param_spec_enum("interpolation", "Interpolation", "Resampling interpolation mode",
                          GST_TYPE_CV_PERSPECTIVE_INTERP, GST_CV_PERSPECTIVE_LINEAR,
                          gstcv::kPropReadWrite));

    gstcv::register_color_pad_templates(element_class, &sink_template, &src_template);
    gstcv::set_element_details(element_class, "OpenCV Perspective Homography",
                               "Filter/Effect/Video/Optics",
                               "4-point perspective rectification and top-down homography warp");

    base_class->before_transform = gst_cv_perspective_before_transform;
    vfilter_class->set_info = gst_cv_perspective_set_info;
    vfilter_class->transform_frame_ip = gst_cv_perspective_transform_frame_ip;

    GST_DEBUG_CATEGORY_INIT(gst_cv_perspective_debug, "cvperspective", 0,
                            "OpenCV perspective homography filter");
}

static void gst_cv_perspective_init(GstCvPerspective* self) {
    self->tl_x = 0.0;
    self->tl_y = 0.0;
    self->tr_x = 1.0;
    self->tr_y = 0.0;
    self->br_x = 1.0;
    self->br_y = 1.0;
    self->bl_x = 0.0;
    self->bl_y = 1.0;
    self->show_quad = FALSE;
    self->interpolation = GST_CV_PERSPECTIVE_LINEAR;
    gstcv::init_state(self->state);
}

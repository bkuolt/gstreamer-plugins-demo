#include "plugins/lab/gstcvautostudio.hpp"

#include "common/cv_filter_utils.hpp"
#include "common/gst_raii.hpp"

#include <algorithm>

GST_DEBUG_CATEGORY_STATIC(gst_cv_auto_studio_debug);
#define GST_CAT_DEFAULT gst_cv_auto_studio_debug

enum {
    PROP_0,
    PROP_PRESET,
    PROP_INTENSITY,
};

struct _GstCvAutoStudio {
    GstBin parent;
    GstCvAutoStudioPreset preset;
    gdouble intensity;
    GstElement* focus;
    GstElement* motion;
    GstElement* relight;
    GstElement* overlay;
};

// GstBin already implements GstChildProxy; plain G_DEFINE_TYPE suffices.
G_DEFINE_TYPE(GstCvAutoStudio, gst_cv_auto_studio, GST_TYPE_BIN)

GType gst_cv_auto_studio_preset_get_type(void) {
    static GType type = 0;
    if (g_once_init_enter(&type)) {
        static const GEnumValue values[] = {
            {GST_CV_AUTO_STUDIO_MEETING, "Balanced meeting relight", "meeting"},
            {GST_CV_AUTO_STUDIO_CINEMA, "Warm cinema relight with vignette", "cinema"},
            {GST_CV_AUTO_STUDIO_DEBUG_TELEMETRY, "Focus peaking, motion boxes, and telemetry HUD",
             "debug-telemetry"},
            {0, nullptr, nullptr},
        };
        GType registered = g_enum_register_static("GstCvAutoStudioPreset", values);
        g_once_init_leave(&type, registered);
    }
    return type;
}

static void apply_children_config(GstCvAutoStudio* self) {
    if (self->focus == nullptr || self->motion == nullptr || self->relight == nullptr ||
        self->overlay == nullptr) {
        return;
    }

    GstCvAutoStudioPreset preset = GST_CV_AUTO_STUDIO_MEETING;
    double intensity = 0.7;
    {
        gstcv::ObjectLock lock(self);
        preset = self->preset;
        intensity = std::clamp(self->intensity, 0.0, 1.0);
    }

    // cvrelight::vignette range is 0.0..0.8.
    const double vignette = intensity * 0.8;
    const double hud_opacity = std::clamp(intensity, 0.2, 1.0);

    if (preset == GST_CV_AUTO_STUDIO_MEETING) {
        g_object_set(self->focus, "peaking", FALSE, nullptr);
        g_object_set(self->motion, "enabled", FALSE, nullptr);
        g_object_set(self->relight, "warmth", 0.05, "vignette", vignette * 0.4, nullptr);
        g_object_set(self->overlay, "hud", FALSE, "draw-meta", FALSE, "hud-opacity", hud_opacity,
                     nullptr);
    } else if (preset == GST_CV_AUTO_STUDIO_CINEMA) {
        g_object_set(self->focus, "peaking", FALSE, nullptr);
        g_object_set(self->motion, "enabled", FALSE, nullptr);
        g_object_set(self->relight, "warmth", 0.25, "vignette", vignette, nullptr);
        g_object_set(self->overlay, "hud", FALSE, "draw-meta", FALSE, "hud-opacity", hud_opacity,
                     nullptr);
    } else {
        g_object_set(self->focus, "peaking", TRUE, nullptr);
        g_object_set(self->motion, "enabled", TRUE, nullptr);
        g_object_set(self->relight, "warmth", 0.0, "vignette", vignette * 0.25, nullptr);
        g_object_set(self->overlay, "hud", TRUE, "draw-meta", TRUE, "hud-opacity", hud_opacity,
                     nullptr);
    }
}

static GstPadProbeReturn on_sink_buffer_probe(GstPad* /*pad*/, GstPadProbeInfo* info,
                                              gpointer user_data) {
    auto* self = GST_CV_AUTO_STUDIO(user_data);
    GstBuffer* buf = GST_PAD_PROBE_INFO_BUFFER(info);
    if (buf != nullptr && GST_CLOCK_TIME_IS_VALID(GST_BUFFER_PTS(buf))) {
        gst_object_sync_values(GST_OBJECT(self), GST_BUFFER_PTS(buf));
    }
    return GST_PAD_PROBE_OK;
}

static void gst_cv_auto_studio_set_property(GObject* obj, guint prop_id, const GValue* value,
                                            GParamSpec* pspec) {
    GstCvAutoStudio* self = GST_CV_AUTO_STUDIO(obj);
    bool updated = false;
    {
        gstcv::ObjectLock lock(self);
        switch (prop_id) {
        case PROP_PRESET:
            self->preset = static_cast<GstCvAutoStudioPreset>(g_value_get_enum(value));
            updated = true;
            break;
        case PROP_INTENSITY:
            self->intensity = g_value_get_double(value);
            updated = true;
            break;
        default:
            G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
            break;
        }
    }
    if (updated) {
        apply_children_config(self);
    }
}

static void gst_cv_auto_studio_get_property(GObject* obj, guint prop_id, GValue* value,
                                            GParamSpec* pspec) {
    GstCvAutoStudio* self = GST_CV_AUTO_STUDIO(obj);
    gstcv::ObjectLock lock(self);

    switch (prop_id) {
    case PROP_PRESET:
        g_value_set_enum(value, self->preset);
        break;
    case PROP_INTENSITY:
        g_value_set_double(value, self->intensity);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(obj, prop_id, pspec);
        break;
    }
}

static void gst_cv_auto_studio_class_init(GstCvAutoStudioClass* klass) {
    GObjectClass* gobject_class = G_OBJECT_CLASS(klass);
    GstElementClass* element_class = GST_ELEMENT_CLASS(klass);

    gobject_class->set_property = gst_cv_auto_studio_set_property;
    gobject_class->get_property = gst_cv_auto_studio_get_property;

    g_object_class_install_property(
        gobject_class, PROP_PRESET,
        g_param_spec_enum("preset", "Preset", "High-level studio pipeline preset",
                          GST_TYPE_CV_AUTO_STUDIO_PRESET, GST_CV_AUTO_STUDIO_MEETING,
                          gstcv::kPropReadWrite));
    g_object_class_install_property(
        gobject_class, PROP_INTENSITY,
        g_param_spec_double("intensity", "Intensity",
                            "Controllable effect intensity for relight vignette and HUD opacity",
                            0.0, 1.0, 0.7,
                            static_cast<GParamFlags>(G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS |
                                                     GST_PARAM_CONTROLLABLE)));

    gstcv::set_element_details(element_class, "OpenCV Composite Auto-Studio Bin",
                               "Generic/Bin/Video",
                               "Composite GstBin wrapping cvfocus, cvmotion, cvrelight, cvoverlay");

    GST_DEBUG_CATEGORY_INIT(gst_cv_auto_studio_debug, "cvautostudio", 0,
                            "OpenCV composite auto-studio GstBin");
}

static void gst_cv_auto_studio_init(GstCvAutoStudio* self) {
    self->preset = GST_CV_AUTO_STUDIO_MEETING;
    self->intensity = 0.7;
    self->focus = nullptr;
    self->motion = nullptr;
    self->relight = nullptr;
    self->overlay = nullptr;

    GstElement* focus = gst_element_factory_make("cvfocus", "focus");
    GstElement* motion = gst_element_factory_make("cvmotion", "motion");
    GstElement* relight = gst_element_factory_make("cvrelight", "relight");
    GstElement* overlay = gst_element_factory_make("cvoverlay", "overlay");

    if (focus == nullptr || motion == nullptr || relight == nullptr || overlay == nullptr) {
        GST_ERROR_OBJECT(self, "Failed to instantiate internal cv* elements for cvautostudio");
        if (focus != nullptr) {
            gst_object_unref(focus);
        }
        if (motion != nullptr) {
            gst_object_unref(motion);
        }
        if (relight != nullptr) {
            gst_object_unref(relight);
        }
        if (overlay != nullptr) {
            gst_object_unref(overlay);
        }
        return;
    }

    self->focus = focus;
    self->motion = motion;
    self->relight = relight;
    self->overlay = overlay;

    gst_bin_add_many(GST_BIN(self), focus, motion, relight, overlay, nullptr);
    if (!gst_element_link_many(focus, motion, relight, overlay, nullptr)) {
        GST_ERROR_OBJECT(self, "Failed to link internal elements in cvautostudio");
        return;
    }

    GstPad* in_pad = gst_element_get_static_pad(focus, "sink");
    GstPad* out_pad = gst_element_get_static_pad(overlay, "src");
    if (in_pad != nullptr) {
        GstPad* ghost_sink = gst_ghost_pad_new("sink", in_pad);
        gst_pad_add_probe(ghost_sink, GST_PAD_PROBE_TYPE_BUFFER, on_sink_buffer_probe, self,
                          nullptr);
        gst_element_add_pad(GST_ELEMENT(self), ghost_sink);
        gst_object_unref(in_pad);
    }
    if (out_pad != nullptr) {
        GstPad* ghost_src = gst_ghost_pad_new("src", out_pad);
        gst_element_add_pad(GST_ELEMENT(self), ghost_src);
        gst_object_unref(out_pad);
    }

    apply_children_config(self);
}

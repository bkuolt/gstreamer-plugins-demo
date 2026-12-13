#include <gst/controller/gstdirectcontrolbinding.h>
#include <gst/controller/gstinterpolationcontrolsource.h>
#include <gst/gst.h>

#include "common/gst_raii.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            std::abort();                                                                          \
        }                                                                                          \
    } while (false)

namespace {

void run_to_eos(const std::string& desc) {
    GError* raw_err = nullptr;
    gstcv::GstPtr<GstElement> pipeline(gst_parse_launch(desc.c_str(), &raw_err));
    gstcv::ErrorPtr err(raw_err);
    if (err || !pipeline) {
        std::fprintf(stderr, "Pipeline parse failed (%s): %s\n", desc.c_str(),
                     err ? err->message : "unknown");
        std::abort();
    }

    CHECK(gst_element_set_state(pipeline.get(), GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE);
    gstcv::GstPtr<GstBus> bus(gst_element_get_bus(pipeline.get()));
    gstcv::MessagePtr msg(gst_bus_timed_pop_filtered(
        bus.get(), 10 * GST_SECOND,
        static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR)));
    CHECK(msg != nullptr);
    if (GST_MESSAGE_TYPE(msg.get()) == GST_MESSAGE_ERROR) {
        GError* berr = nullptr;
        gchar* dbg = nullptr;
        gst_message_parse_error(msg.get(), &berr, &dbg);
        std::fprintf(stderr, "Pipeline error (%s): %s (%s)\n", desc.c_str(),
                     berr ? berr->message : "?", dbg ? dbg : "");
        g_clear_error(&berr);
        g_free(dbg);
        std::abort();
    }
    CHECK(GST_MESSAGE_TYPE(msg.get()) == GST_MESSAGE_EOS);
    gst_element_set_state(pipeline.get(), GST_STATE_NULL);
}

void fuzz_element_properties(const char* factory_name) {
    GstElement* raw = gst_element_factory_make(factory_name, nullptr);
    CHECK(raw != nullptr);
    gst_object_ref_sink(raw);
    gstcv::GstPtr<GstElement> el(raw);

    guint n_props = 0;
    GParamSpec** specs = g_object_class_list_properties(G_OBJECT_GET_CLASS(el.get()), &n_props);
    for (guint i = 0; i < n_props; ++i) {
        GParamSpec* pspec = specs[i];
        if ((pspec->flags & G_PARAM_READWRITE) != G_PARAM_READWRITE ||
            (pspec->flags & G_PARAM_CONSTRUCT_ONLY) != 0) {
            continue;
        }
        if (std::strcmp(pspec->name, "name") == 0 || std::strcmp(pspec->name, "parent") == 0 ||
            std::strcmp(pspec->name, "qos") == 0 || std::strcmp(pspec->name, "sync") == 0 ||
            std::strcmp(pspec->name, "async") == 0 || std::strcmp(pspec->name, "blocksize") == 0 ||
            std::strcmp(pspec->name, "num-buffers") == 0 ||
            std::strcmp(pspec->name, "typefind") == 0 ||
            std::strcmp(pspec->name, "do-timestamp") == 0 ||
            std::strcmp(pspec->name, "automatic-eos") == 0 ||
            std::strcmp(pspec->name, "async-handling") == 0 ||
            std::strcmp(pspec->name, "message-forward") == 0) {
            continue;
        }

        const GType vtype = G_PARAM_SPEC_VALUE_TYPE(pspec);
        if (vtype == G_TYPE_BOOLEAN) {
            for (const gboolean v : std::array<gboolean, 2>{FALSE, TRUE}) {
                g_object_set(G_OBJECT(el.get()), pspec->name, v, nullptr);
                gboolean got = !v;
                g_object_get(G_OBJECT(el.get()), pspec->name, &got, nullptr);
                CHECK(got == v);
            }
        } else if (vtype == G_TYPE_INT) {
            auto* sp = G_PARAM_SPEC_INT(pspec);
            for (const gint v : {sp->minimum, sp->default_value, sp->maximum}) {
                g_object_set(G_OBJECT(el.get()), pspec->name, v, nullptr);
                gint got = 0;
                g_object_get(G_OBJECT(el.get()), pspec->name, &got, nullptr);
                CHECK(got == v);
            }
        } else if (vtype == G_TYPE_DOUBLE) {
            auto* sp = G_PARAM_SPEC_DOUBLE(pspec);
            for (const gdouble v : {sp->minimum, sp->default_value, sp->maximum}) {
                g_object_set(G_OBJECT(el.get()), pspec->name, v, nullptr);
                gdouble got = 0.0;
                g_object_get(G_OBJECT(el.get()), pspec->name, &got, nullptr);
                CHECK(std::fabs(got - v) < 1e-6);
            }
        } else if (G_IS_PARAM_SPEC_ENUM(pspec)) {
            auto* sp = G_PARAM_SPEC_ENUM(pspec);
            GEnumClass* eclass = sp->enum_class;
            for (guint e = 0; e < eclass->n_values; ++e) {
                const GEnumValue& ev = eclass->values[e];
                gst_util_set_object_arg(G_OBJECT(el.get()), pspec->name, ev.value_nick);
                gint got = -1;
                g_object_get(G_OBJECT(el.get()), pspec->name, &got, nullptr);
                CHECK(got == ev.value);
            }
        }
    }
    g_free(specs);
}

} // namespace

int main(int argc, char* argv[]) {
    gst_init(&argc, &argv);

    // 1. Property fuzz across all 5 Track D lab elements
    for (const char* el : {"cvsynthsrc", "cvstatsink", "cvpip", "cvsplit", "cvautostudio"}) {
        fuzz_element_properties(el);
    }

    // 2. cvsynthsrc -> cvfocus -> cvstatsink (deterministic frame hash + count)
    {
        auto run_hash = []() -> guint64 {
            GError* err = nullptr;
            gstcv::GstPtr<GstElement> pipe(
                gst_parse_launch("cvsynthsrc pattern=siemens-star num-buffers=5 ! "
                                 "video/x-raw,format=BGR,width=160,height=120,framerate=30/1 ! "
                                 "cvfocus ! cvstatsink name=sink mode=frame-hash sync=false",
                                 &err));
            CHECK(err == nullptr && pipe != nullptr);
            gstcv::GstPtr<GstElement> sink(gst_bin_get_by_name(GST_BIN(pipe.get()), "sink"));
            CHECK(sink != nullptr);
            CHECK(gst_element_set_state(pipe.get(), GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE);
            gstcv::GstPtr<GstBus> bus(gst_element_get_bus(pipe.get()));
            gstcv::MessagePtr msg(gst_bus_timed_pop_filtered(
                bus.get(), 10 * GST_SECOND,
                static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR)));
            CHECK(msg != nullptr && GST_MESSAGE_TYPE(msg.get()) == GST_MESSAGE_EOS);
            guint64 frames = 0;
            guint64 hash = 0;
            g_object_get(G_OBJECT(sink.get()), "frames-rendered", &frames, "last-hash", &hash,
                         nullptr);
            // GstVideoSink invokes show_frame on preroll + each rendered buffer.
            CHECK(frames >= 5);
            CHECK(hash != 0);
            gst_element_set_state(pipe.get(), GST_STATE_NULL);
            return hash;
        };
        const guint64 h1 = run_hash();
        const guint64 h2 = run_hash();
        CHECK(h1 == h2);
    }

    // 3. cvpip dual-stream aggregator with mixed sizes and formats (BGR + RGBA)
    run_to_eos("cvpip name=mix mode=wipe wipe-pos=0.5 ! fakesink "
               "videotestsrc pattern=smpte num-buffers=5 ! "
               "video/x-raw,format=BGR,width=320,height=240,framerate=30/1 ! queue ! mix.sink_0 "
               "videotestsrc pattern=ball num-buffers=5 ! "
               "video/x-raw,format=RGBA,width=160,height=120,framerate=30/1 ! queue ! mix.sink_1");

    // 4. cvsplit 1-to-3 request src pads (full, mask GRAY8, roi)
    run_to_eos("videotestsrc pattern=ball num-buffers=8 ! "
               "video/x-raw,format=BGR,width=160,height=120,framerate=30/1 ! "
               "cvsplit name=sp roi-size=128 "
               "sp.full ! queue ! fakesink "
               "sp.mask ! queue ! video/x-raw,format=GRAY8 ! fakesink "
               "sp.roi ! queue ! video/x-raw,format=BGR,width=128,height=128 ! fakesink");

    // 5. cvautostudio composite GstBin + GstChildProxy + GstInterpolationControlSource
    {
        GError* err = nullptr;
        gstcv::GstPtr<GstElement> pipe(gst_parse_launch(
            "cvsynthsrc pattern=motion-target num-buffers=10 ! "
            "video/x-raw,format=BGR,width=160,height=120,framerate=30/1 ! "
            "cvautostudio name=studio preset=debug-telemetry relight::warmth=0.2 ! fakesink",
            &err));
        CHECK(err == nullptr && pipe != nullptr);
        gstcv::GstPtr<GstElement> studio(gst_bin_get_by_name(GST_BIN(pipe.get()), "studio"));
        CHECK(studio != nullptr);

        GstControlSource* cs = gst_interpolation_control_source_new();
        g_object_set(cs, "mode", GST_INTERPOLATION_MODE_LINEAR, nullptr);
        GstTimedValueControlSource* tvcs = GST_TIMED_VALUE_CONTROL_SOURCE(cs);
        gst_timed_value_control_source_set(tvcs, 0, 0.2);
        gst_timed_value_control_source_set(tvcs, 300 * GST_MSECOND, 1.0);
        gst_object_add_control_binding(
            GST_OBJECT(studio.get()),
            gst_direct_control_binding_new_absolute(GST_OBJECT(studio.get()), "intensity", cs));
        gst_object_unref(cs);

        CHECK(gst_element_set_state(pipe.get(), GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE);
        gstcv::GstPtr<GstBus> bus(gst_element_get_bus(pipe.get()));
        gstcv::MessagePtr msg(gst_bus_timed_pop_filtered(
            bus.get(), 10 * GST_SECOND,
            static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR)));
        CHECK(msg != nullptr && GST_MESSAGE_TYPE(msg.get()) == GST_MESSAGE_EOS);

        gdouble final_intensity = 0.0;
        g_object_get(G_OBJECT(studio.get()), "intensity", &final_intensity, nullptr);
        CHECK(final_intensity > 0.5);
        gst_element_set_state(pipe.get(), GST_STATE_NULL);
    }

    gst_deinit();
    return 0;
}

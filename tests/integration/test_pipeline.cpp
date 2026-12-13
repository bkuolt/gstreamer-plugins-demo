#include "common/cv_meta.hpp"
#include "common/gst_raii.hpp"

#include <gst/gst.h>
#include <gst/video/navigation.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            std::abort();                                                                          \
        }                                                                                          \
    } while (0)

namespace {

void run_to_eos(const std::string& desc) {
    GError* raw_err = nullptr;
    gstcv::GstPtr<GstElement> pipeline(gst_parse_launch(desc.c_str(), &raw_err));
    gstcv::ErrorPtr err(raw_err);
    if (err) {
        std::fprintf(stderr, "gst_parse_launch error: %s\nPipeline: %s\n", err->message,
                     desc.c_str());
    }
    CHECK(pipeline != nullptr);

    const GstStateChangeReturn ret = gst_element_set_state(pipeline.get(), GST_STATE_PLAYING);
    CHECK(ret != GST_STATE_CHANGE_FAILURE);

    gstcv::GstPtr<GstBus> bus(gst_element_get_bus(pipeline.get()));
    CHECK(bus != nullptr);
    gstcv::MessagePtr msg(gst_bus_timed_pop_filtered(
        bus.get(), 5 * GST_SECOND,
        static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR)));
    CHECK(msg != nullptr);
    if (GST_MESSAGE_TYPE(msg.get()) == GST_MESSAGE_ERROR) {
        GError* raw_gerr = nullptr;
        gchar* raw_dbg = nullptr;
        gst_message_parse_error(msg.get(), &raw_gerr, &raw_dbg);
        gstcv::ErrorPtr gerr(raw_gerr);
        gstcv::GlibStrPtr dbg(raw_dbg);
        std::fprintf(stderr, "Pipeline error: %s (%s)\nPipeline: %s\n",
                     gerr ? gerr->message : "unknown", dbg ? dbg.get() : "", desc.c_str());
    }
    CHECK(GST_MESSAGE_TYPE(msg.get()) == GST_MESSAGE_EOS);

    gst_element_set_state(pipeline.get(), GST_STATE_NULL);
}

struct BgraCheckState {
    int buffers_checked = 0;
};

void on_bgra_handoff(GstElement* /*sink*/, GstBuffer* buffer, GstPad* /*pad*/, gpointer user_data) {
    auto* st = static_cast<BgraCheckState*>(user_data);
    GstMapInfo info{};
    CHECK(gst_buffer_map(buffer, &info, GST_MAP_READ));
    CHECK(info.size >= 4);
    CHECK(info.data[3] == 255);
    gst_buffer_unmap(buffer, &info);
    ++st->buffers_checked;
}

struct MetaCheckState {
    bool saw_focus = false;
    double max_sharpness = 0.0;
    guint max_boxes = 0;
};

void on_meta_handoff(GstElement* /*sink*/, GstBuffer* buffer, GstPad* /*pad*/, gpointer user_data) {
    auto* st = static_cast<MetaCheckState*>(user_data);
    const GstCvAnalysisMeta* meta = gst_buffer_get_cv_analysis_meta(buffer);
    if (!meta) {
        return;
    }
    if (meta->has_focus_metrics) {
        st->saw_focus = true;
        st->max_sharpness = std::max(st->max_sharpness, static_cast<double>(meta->sharpness_score));
    }
    if (meta->has_motion_boxes) {
        st->max_boxes = std::max(st->max_boxes, meta->num_boxes);
    }
}

void run_with_handoff(const std::string& desc, GCallback callback, gpointer user_data) {
    GError* raw_err = nullptr;
    gstcv::GstPtr<GstElement> pipeline(gst_parse_launch(desc.c_str(), &raw_err));
    gstcv::ErrorPtr err(raw_err);
    if (err) {
        std::fprintf(stderr, "gst_parse_launch error: %s\n", err->message);
    }
    CHECK(pipeline != nullptr);

    {
        gstcv::GstPtr<GstElement> sink(gst_bin_get_by_name(GST_BIN(pipeline.get()), "sink"));
        CHECK(sink != nullptr);
        g_signal_connect(sink.get(), "handoff", callback, user_data);
    }

    const GstStateChangeReturn ret = gst_element_set_state(pipeline.get(), GST_STATE_PLAYING);
    CHECK(ret != GST_STATE_CHANGE_FAILURE);

    gstcv::GstPtr<GstBus> bus(gst_element_get_bus(pipeline.get()));
    CHECK(bus != nullptr);
    gstcv::MessagePtr msg(gst_bus_timed_pop_filtered(
        bus.get(), 5 * GST_SECOND,
        static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR)));
    CHECK(msg != nullptr);
    CHECK(GST_MESSAGE_TYPE(msg.get()) == GST_MESSAGE_EOS);

    gst_element_set_state(pipeline.get(), GST_STATE_NULL);
}

void fuzz_element_properties(const char* factory_name) {
    gstcv::GstPtr<GstElementFactory> factory(gst_element_factory_find(factory_name));
    CHECK(factory != nullptr);
    gstcv::GstPtr<GstElement> el(gst_element_factory_create(factory.get(), nullptr));
    CHECK(el != nullptr);

    guint n_props = 0;
    GParamSpec** specs = g_object_class_list_properties(G_OBJECT_GET_CLASS(el.get()), &n_props);
    for (guint i = 0; i < n_props; ++i) {
        GParamSpec* pspec = specs[i];
        if ((pspec->flags & G_PARAM_READWRITE) != G_PARAM_READWRITE) {
            continue;
        }
        if (std::strcmp(pspec->name, "name") == 0 || std::strcmp(pspec->name, "parent") == 0 ||
            std::strcmp(pspec->name, "qos") == 0) {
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
            for (gint v : {sp->minimum, sp->default_value, sp->maximum}) {
                g_object_set(G_OBJECT(el.get()), pspec->name, v, nullptr);
                gint got = 0;
                g_object_get(G_OBJECT(el.get()), pspec->name, &got, nullptr);
                CHECK(got == v);
            }
        } else if (vtype == G_TYPE_UINT) {
            auto* sp = G_PARAM_SPEC_UINT(pspec);
            for (guint v : {sp->minimum, sp->default_value, sp->maximum}) {
                g_object_set(G_OBJECT(el.get()), pspec->name, v, nullptr);
                guint got = 0;
                g_object_get(G_OBJECT(el.get()), pspec->name, &got, nullptr);
                CHECK(got == v);
            }
        } else if (vtype == G_TYPE_DOUBLE) {
            auto* sp = G_PARAM_SPEC_DOUBLE(pspec);
            for (gdouble v : {sp->minimum, sp->default_value, sp->maximum}) {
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
        } else if (vtype == G_TYPE_STRING) {
            const char* test_val =
                (std::strcmp(pspec->name, "matrix") == 0) ? "0,-1,0,-1,5,-1,0,-1,0" : "test_str";
            g_object_set(G_OBJECT(el.get()), pspec->name, test_val, nullptr);
            gchar* raw_got = nullptr;
            g_object_get(G_OBJECT(el.get()), pspec->name, &raw_got, nullptr);
            gstcv::GlibStrPtr got(raw_got);
            CHECK(got != nullptr && std::strcmp(got.get(), test_val) == 0);

            g_object_set(G_OBJECT(el.get()), pspec->name, "", nullptr);
            gchar* raw_empty = nullptr;
            g_object_get(G_OBJECT(el.get()), pspec->name, &raw_empty, nullptr);
            gstcv::GlibStrPtr empty(raw_empty);
            CHECK(empty != nullptr && std::strcmp(empty.get(), "") == 0);
        }
    }
    g_free(specs);
}

} // namespace

int main(int argc, char* argv[]) {
    gst_init(&argc, &argv);

    constexpr std::array kAllElements = {
        "cvkernel",    "cvfocus",       "cvmotion",  "cvoverlay", "cvprivacy", "cvrelight",
        "cvbeauty",    "cvptz",         "cvchroma",  "cvcartoon", "cvthermal", "cvnight",
        "cvglitch",    "cvhalftone",    "cvneon",    "cvsketch",  "cvkaleido", "cvlens",
        "cvtiltshift", "cvlut",         "cvshake",   "cvtrails",  "cvscope",   "cvfeatures",
        "cvintegral",  "cvperspective", "cvpalette", "cvmatch",   "cvfft",     "cvscenecut",
        "cvflow",      "cvnavroi",      "cvasync",
    };

    // 1. Property roundtrip fuzz test across all 24 registered elements
    for (const char* el : kAllElements) {
        fuzz_element_properties(el);
    }

    // 2. cvkernel presets, custom matrix, NV12, I420
    run_to_eos("videotestsrc num-buffers=5 ! video/x-raw,format=BGR,width=320,height=240 ! "
               "cvkernel matrix=\"0,-1,0,-1,5,-1,0,-1,0\" strength=0.6 split=0.5 ! fakesink");
    run_to_eos("videotestsrc num-buffers=5 ! video/x-raw,format=NV12,width=320,height=240 ! "
               "cvkernel kernel=edge ! fakesink");
    run_to_eos("videotestsrc num-buffers=5 ! video/x-raw,format=I420,width=320,height=240 ! "
               "cvkernel kernel=blur ! fakesink");

    // 3. cvfocus + cvmotion metadata values
    {
        MetaCheckState st;
        run_with_handoff(
            "videotestsrc pattern=ball num-buffers=10 ! "
            "video/x-raw,format=BGR,width=320,height=240 ! "
            "cvfocus peaking=true ! cvmotion min-area=50 ! fakesink name=sink signal-handoffs=true",
            G_CALLBACK(on_meta_handoff), &st);
        CHECK(st.saw_focus);
        CHECK(st.max_sharpness > 0.0);
        CHECK(st.max_boxes >= 1);
    }

    // 4. Meta propagation across out-of-place cvkernel + tee clean/overlay split
    run_to_eos(
        "videotestsrc pattern=ball num-buffers=10 ! video/x-raw,format=BGR,width=320,height=240 ! "
        "cvfocus ! cvmotion ! cvkernel kernel=sharpen ! tee name=t "
        "t. ! queue ! cvoverlay hud=true histogram=true ! fakesink "
        "t. ! queue ! fakesink");

    // 5. Passthrough tests downstream of tee (cvmotion enabled=false, cvoverlay all flags false,
    //    cvptz/cvrelight no-op)
    run_to_eos(
        "videotestsrc pattern=ball num-buffers=8 ! video/x-raw,format=BGR,width=320,height=240 ! "
        "tee name=t "
        "t. ! queue ! cvmotion enabled=false ! "
        "cvoverlay hud=false crosshair=false grid=false draw-meta=false histogram=false ! "
        "cvptz auto-follow=false zoom=1.0 pan-x=0.0 pan-y=0.0 ! "
        "cvrelight clip-limit=0.5 warmth=0.0 vignette=0.0 ! fakesink "
        "t. ! queue ! fakesink");

    // 6. Small-frame clamping (128x96)
    run_to_eos("videotestsrc num-buffers=5 ! video/x-raw,format=BGR,width=128,height=96 ! "
               "cvfocus ! cvmotion ! cvoverlay hud=true grid=true crosshair=true histogram=true ! "
               "fakesink");

    // 7. Format & BGRA alpha integrity matrix across all 24 color plugins
    constexpr std::array<const char*, 4> kColorFormats = {{"BGR", "RGB", "BGRA", "RGBA"}};
    for (const char* el : kAllElements) {
        for (const char* fmt : kColorFormats) {
            if (std::strcmp(fmt, "BGRA") == 0) {
                BgraCheckState st;
                run_with_handoff(std::string("videotestsrc pattern=ball num-buffers=3 ! ") +
                                     "video/x-raw,format=BGRA,width=128,height=96 ! " + el +
                                     " ! fakesink name=sink signal-handoffs=true",
                                 G_CALLBACK(on_bgra_handoff), &st);
                CHECK(st.buffers_checked == 3);
            } else {
                run_to_eos(std::string("videotestsrc pattern=ball num-buffers=3 ! ") +
                           "video/x-raw,format=" + fmt + ",width=128,height=96 ! " + el +
                           " ! fakesink");
            }
        }
    }

    // 8. cvintegral parallel=true vs parallel=false bit-identical output
    {
        struct CaptureBytes {
            std::vector<guint8> data;
        };
        auto capture_cb =
            +[](GstElement* /*sink*/, GstBuffer* buf, GstPad* /*pad*/, gpointer user_data) {
                auto* st = static_cast<CaptureBytes*>(user_data);
                GstMapInfo info{};
                if (gst_buffer_map(buf, &info, GST_MAP_READ)) {
                    st->data.assign(info.data, info.data + info.size);
                    gst_buffer_unmap(buf, &info);
                }
            };
        CaptureBytes par_out;
        CaptureBytes seq_out;
        run_with_handoff("videotestsrc pattern=smpte num-buffers=1 ! "
                         "video/x-raw,format=BGR,width=128,height=96 ! "
                         "cvintegral mode=box-blur radius=9 parallel=true ! "
                         "fakesink name=sink signal-handoffs=true",
                         G_CALLBACK(capture_cb), &par_out);
        run_with_handoff("videotestsrc pattern=smpte num-buffers=1 ! "
                         "video/x-raw,format=BGR,width=128,height=96 ! "
                         "cvintegral mode=box-blur radius=9 parallel=false ! "
                         "fakesink name=sink signal-handoffs=true",
                         G_CALLBACK(capture_cb), &seq_out);
        CHECK(!par_out.data.empty());
        CHECK(par_out.data == seq_out.data);
    }

    // 9. Track B specialized integration tests (cvyuvluma, cvcrop, cvcropmeta, cvoverlaycomp,
    // cvpool)
    for (const char* el : {"cvyuvluma", "cvcrop", "cvcropmeta", "cvoverlaycomp", "cvpool"}) {
        fuzz_element_properties(el);
    }
    run_to_eos("videotestsrc num-buffers=5 ! video/x-raw,format=NV12,width=322,height=242 ! "
               "cvyuvluma view=clahe-luma chroma-gain=1.3 ! fakesink");
    run_to_eos("videotestsrc num-buffers=5 ! video/x-raw,format=I420,width=320,height=240 ! "
               "cvyuvluma view=luma-only ! fakesink");
    {
        BgraCheckState st;
        run_with_handoff(
            "videotestsrc num-buffers=3 ! video/x-raw,format=BGRA,width=320,height=180 ! "
            "cvcrop target-aspect=1:1 mode=center-crop ! "
            "video/x-raw,format=BGRA,width=180,height=180 ! "
            "fakesink name=sink signal-handoffs=true",
            G_CALLBACK(on_bgra_handoff), &st);
        CHECK(st.buffers_checked == 3);
    }
    run_to_eos("videotestsrc num-buffers=3 ! video/x-raw,format=BGR,width=320,height=180 ! "
               "cvcrop target-aspect=4:3 mode=letterbox ! fakesink");
    {
        struct CropCheck {
            int checked = 0;
        } cc;
        auto crop_cb =
            +[](GstElement* /*sink*/, GstBuffer* buf, GstPad* /*pad*/, gpointer user_data) {
                auto* st = static_cast<CropCheck*>(user_data);
                GstVideoCropMeta* cm = gst_buffer_get_video_crop_meta(buf);
                CHECK(cm != nullptr);
                CHECK(cm->x == 20 && cm->y == 10 && cm->width == 280 && cm->height == 220);
                ++st->checked;
            };
        run_with_handoff(
            "videotestsrc num-buffers=3 ! video/x-raw,format=BGR,width=320,height=240 ! "
            "cvcropmeta left=20 top=10 right=20 bottom=10 ! "
            "fakesink name=sink signal-handoffs=true",
            G_CALLBACK(crop_cb), &cc);
        CHECK(cc.checked == 3);
    }
    run_to_eos("videotestsrc num-buffers=3 ! video/x-raw,format=NV12,width=320,height=240 ! "
               "cvoverlaycomp text=\"TEST\" force-blend=true ! fakesink");
    run_to_eos("videotestsrc num-buffers=3 ! video/x-raw,format=BGRA,width=320,height=240 ! "
               "cvoverlaycomp text=\"TEST\" force-blend=true ! fakesink");
    {
        GError* err = nullptr;
        gstcv::GstPtr<GstElement> pipe(gst_parse_launch(
            "videotestsrc num-buffers=12 ! video/x-raw,format=BGR,width=160,height=120 ! "
            "cvpool name=p alignment=64 min-buffers=2 max-buffers=4 ! fakesink",
            &err));
        CHECK(err == nullptr && pipe != nullptr);
        gstcv::GstPtr<GstElement> pool_el(gst_bin_get_by_name(GST_BIN(pipe.get()), "p"));
        CHECK(pool_el != nullptr);
        CHECK(gst_element_set_state(pipe.get(), GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE);
        gstcv::GstPtr<GstBus> bus(gst_element_get_bus(pipe.get()));
        gstcv::MessagePtr msg(gst_bus_timed_pop_filtered(
            bus.get(), 10 * GST_SECOND,
            static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR)));
        CHECK(msg != nullptr && GST_MESSAGE_TYPE(msg.get()) == GST_MESSAGE_EOS);
        guint64 allocs = 0;
        guint64 acquires = 0;
        g_object_get(G_OBJECT(pool_el.get()), "alloc-count", &allocs, "acquire-count", &acquires,
                     nullptr);
        CHECK(allocs > 0 && allocs <= 4);
        CHECK(acquires >= 12);
        gst_element_set_state(pipe.get(), GST_STATE_NULL);
    }

    // 10. Track C specialized integration tests (cvreplay, cvscenecut bus, cvnavroi nav, cvasync
    // latency)
    fuzz_element_properties("cvreplay");
    run_to_eos(
        "videotestsrc pattern=ball num-buffers=10 ! video/x-raw,format=BGR,width=160,height=120 ! "
        "cvreplay buffer-frames=10 mode=live ! fakesink");
    {
        GError* err = nullptr;
        gstcv::GstPtr<GstElement> pipe(gst_parse_launch(
            "videotestsrc pattern=snow num-buffers=15 ! "
            "video/x-raw,format=BGR,width=160,height=120 ! "
            "cvscenecut threshold=0.05 cooldown-frames=1 emit-bus-msg=true ! fakesink",
            &err));
        CHECK(err == nullptr && pipe != nullptr);
        CHECK(gst_element_set_state(pipe.get(), GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE);
        gstcv::GstPtr<GstBus> bus(gst_element_get_bus(pipe.get()));
        bool saw_eos = false;
        while (!saw_eos) {
            gstcv::MessagePtr msg(gst_bus_timed_pop_filtered(
                bus.get(), 5 * GST_SECOND,
                static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR |
                                            GST_MESSAGE_ELEMENT)));
            CHECK(msg != nullptr);
            CHECK(GST_MESSAGE_TYPE(msg.get()) != GST_MESSAGE_ERROR);
            if (GST_MESSAGE_TYPE(msg.get()) == GST_MESSAGE_EOS) {
                saw_eos = true;
            }
        }
        gst_element_set_state(pipe.get(), GST_STATE_NULL);
    }
    {
        GError* err = nullptr;
        gstcv::GstPtr<GstElement> pipe(
            gst_parse_launch("videotestsrc pattern=ball num-buffers=8 ! "
                             "video/x-raw,format=BGR,width=160,height=120 ! "
                             "cvnavroi name=nav ! fakesink",
                             &err));
        CHECK(err == nullptr && pipe != nullptr);
        gstcv::GstPtr<GstElement> nav(gst_bin_get_by_name(GST_BIN(pipe.get()), "nav"));
        CHECK(nav != nullptr);
        CHECK(gst_element_set_state(pipe.get(), GST_STATE_PAUSED) != GST_STATE_CHANGE_FAILURE);
        CHECK(gst_element_get_state(pipe.get(), nullptr, nullptr, 5 * GST_SECOND) !=
              GST_STATE_CHANGE_FAILURE);
        gstcv::GstPtr<GstPad> srcpad(gst_element_get_static_pad(nav.get(), "src"));
        CHECK(srcpad != nullptr);
        CHECK(gst_pad_send_event(srcpad.get(), gst_navigation_event_new_mouse_button_press(
                                                   1, 20.0, 20.0, GST_NAVIGATION_MODIFIER_NONE)));
        CHECK(gst_pad_send_event(srcpad.get(), gst_navigation_event_new_mouse_move(
                                                   100.0, 80.0, GST_NAVIGATION_MODIFIER_NONE)));
        CHECK(gst_pad_send_event(srcpad.get(), gst_navigation_event_new_mouse_button_release(
                                                   1, 100.0, 80.0, GST_NAVIGATION_MODIFIER_NONE)));
        gdouble rw = 0.0;
        gdouble rh = 0.0;
        g_object_get(G_OBJECT(nav.get()), "roi-w", &rw, "roi-h", &rh, nullptr);
        CHECK(rw > 0.4 && rh > 0.4);
        gst_element_set_state(pipe.get(), GST_STATE_NULL);
    }
    {
        GError* err = nullptr;
        gstcv::GstPtr<GstElement> pipe(
            gst_parse_launch("videotestsrc is-live=true num-buffers=5 ! "
                             "video/x-raw,format=BGR,width=160,height=120,framerate=30/1 ! "
                             "cvasync name=a simulated-work-ms=15 ! fakesink",
                             &err));
        CHECK(err == nullptr && pipe != nullptr);
        gstcv::GstPtr<GstElement> async_el(gst_bin_get_by_name(GST_BIN(pipe.get()), "a"));
        CHECK(async_el != nullptr);
        CHECK(gst_element_set_state(pipe.get(), GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE);
        CHECK(gst_element_get_state(pipe.get(), nullptr, nullptr, 5 * GST_SECOND) !=
              GST_STATE_CHANGE_FAILURE);
        gstcv::GstPtr<GstPad> asrc(gst_element_get_static_pad(async_el.get(), "src"));
        CHECK(asrc != nullptr);
        GstQuery* q = gst_query_new_latency();
        CHECK(gst_pad_query(asrc.get(), q));
        gboolean live = FALSE;
        GstClockTime min_lat = 0;
        GstClockTime max_lat = GST_CLOCK_TIME_NONE;
        gst_query_parse_latency(q, &live, &min_lat, &max_lat);
        gst_query_unref(q);
        CHECK(live == TRUE);
        CHECK(min_lat >= 15 * GST_MSECOND);
        gst_element_set_state(pipe.get(), GST_STATE_NULL);
    }

    gst_deinit();
    return 0;
}

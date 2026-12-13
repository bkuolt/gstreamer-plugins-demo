#include "app/pipeline_builder.hpp"

#include "app/gst_pipeline_helpers.hpp"

#include <vector>

namespace cvcam {

gstcv::GstPtr<GstElement> build_pipeline(const AppConfig& cfg, std::string& error_msg) {
    if (!cfg.use_fakesink && !check_v4l2_output_ready(cfg.output_device, error_msg)) {
        return nullptr;
    }

    gstcv::GstPtr<GstElement> pipeline(gst_pipeline_new("cvcam-pipeline"));
    if (!pipeline) {
        error_msg = "Failed to create GStreamer pipeline";
        return nullptr;
    }

    std::vector<GstElement*> chain;

    SourceSpec src_spec;
    src_spec.input_device = cfg.input_device;
    src_spec.test_pattern = cfg.test_pattern;
    src_spec.width = cfg.width;
    src_spec.height = cfg.height;
    src_spec.fps = cfg.fps;
    src_spec.num_buffers = cfg.num_buffers;
    src_spec.is_live = false;
    if (!append_source_chain(pipeline.get(), chain, src_spec, error_msg)) {
        return nullptr;
    }

    // Optional OpenCV core filters
    if (cfg.kernel != "none") {
        GstElement* kernel = add_element(pipeline.get(), "cvkernel", "kernel", error_msg);
        if (!kernel) {
            return nullptr;
        }
        gst_util_set_object_arg(G_OBJECT(kernel), "kernel", cfg.kernel.c_str());
        g_object_set(G_OBJECT(kernel), "strength", cfg.strength, "split", cfg.split, nullptr);
        if (!cfg.matrix.empty()) {
            g_object_set(G_OBJECT(kernel), "matrix", cfg.matrix.c_str(), nullptr);
        }
        chain.push_back(kernel);
    }

    if (cfg.peaking || cfg.hud) {
        GstElement* focus = add_element(pipeline.get(), "cvfocus", "focus", error_msg);
        if (!focus) {
            return nullptr;
        }
        g_object_set(G_OBJECT(focus), "peaking", cfg.peaking ? TRUE : FALSE, "roi-scale", 0.5,
                     nullptr);
        gst_util_set_object_arg(G_OBJECT(focus), "peaking-color", cfg.peaking_color.c_str());
        chain.push_back(focus);
    }

    if (cfg.motion) {
        GstElement* motion = add_element(pipeline.get(), "cvmotion", "motion", error_msg);
        if (!motion) {
            return nullptr;
        }
        g_object_set(G_OBJECT(motion), "enabled", TRUE, "min-area", cfg.min_area, nullptr);
        chain.push_back(motion);
    }

    if (cfg.hud || cfg.grid || cfg.crosshair || cfg.histogram || cfg.motion) {
        GstElement* overlay = add_element(pipeline.get(), "cvoverlay", "overlay", error_msg);
        if (!overlay) {
            return nullptr;
        }
        g_object_set(G_OBJECT(overlay), "hud", cfg.hud ? TRUE : FALSE, "grid",
                     cfg.grid ? TRUE : FALSE, "crosshair", cfg.crosshair ? TRUE : FALSE,
                     "histogram", cfg.histogram ? TRUE : FALSE, "draw-meta",
                     (cfg.motion || cfg.hud) ? TRUE : FALSE, "title", cfg.title.c_str(), nullptr);
        if (cfg.test_pattern.empty() && cfg.hud) {
            g_object_set(G_OBJECT(overlay), "v4l2-device", cfg.input_device.c_str(), nullptr);
        }
        chain.push_back(overlay);
    }

    // Sink branch
    GstElement* sink_convert =
        add_element(pipeline.get(), "videoconvert", "sink_convert", error_msg);
    if (!sink_convert) {
        return nullptr;
    }

    GstElement* sink_caps = add_element(pipeline.get(), "capsfilter", "sink_caps", error_msg);
    if (!sink_caps) {
        return nullptr;
    }
    if (!set_capsfilter_string(sink_caps, "video/x-raw,format=" + cfg.sink_format, error_msg)) {
        return nullptr;
    }

    GstElement* sink = nullptr;
    if (cfg.use_fakesink) {
        sink = add_element(pipeline.get(), "fakesink", "sink", error_msg);
        if (!sink) {
            return nullptr;
        }
    } else {
        sink = add_element(pipeline.get(), "v4l2sink", "sink", error_msg);
        if (!sink) {
            return nullptr;
        }
        g_object_set(G_OBJECT(sink), "device", cfg.output_device.c_str(), "sync", FALSE, nullptr);
    }

    if (cfg.preview) {
        GstElement* tee = add_element(pipeline.get(), "tee", "tee", error_msg);
        if (!tee) {
            return nullptr;
        }
        chain.push_back(tee);
        if (!link_elements(chain, error_msg)) {
            return nullptr;
        }

        GstElement* q_out = make_leaky_queue(pipeline.get(), "queue_out", error_msg);
        GstElement* q_prev = make_leaky_queue(pipeline.get(), "queue_prev", error_msg);
        GstElement* prev_convert =
            add_element(pipeline.get(), "videoconvert", "prev_convert", error_msg);
        GstElement* prev_sink =
            add_element(pipeline.get(), "autovideosink", "prev_sink", error_msg);
        if (!q_out || !q_prev || !prev_convert || !prev_sink) {
            return nullptr;
        }

        if (!link_elements({tee, q_out, sink_convert, sink_caps, sink}, error_msg)) {
            return nullptr;
        }
        if (!link_elements({tee, q_prev, prev_convert, prev_sink}, error_msg)) {
            return nullptr;
        }
    } else {
        chain.push_back(sink_convert);
        chain.push_back(sink_caps);
        chain.push_back(sink);
        if (!link_elements(chain, error_msg)) {
            return nullptr;
        }
    }

    return pipeline;
}

} // namespace cvcam

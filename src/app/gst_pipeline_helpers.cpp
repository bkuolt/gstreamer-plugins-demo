#include "app/gst_pipeline_helpers.hpp"

#include "common/gst_raii.hpp"

#include <unistd.h>

#include <filesystem>
#include <sstream>

namespace cvcam {

bool check_v4l2_output_ready(std::string_view device, std::string& error_msg) {
    if (device.empty()) {
        error_msg = "V4L2 output device path is empty.";
        return false;
    }

    const std::string dev_str(device);
    std::error_code ec;
    const bool exists = std::filesystem::exists(dev_str, ec);
    const bool rw_ok = exists && (::access(dev_str.c_str(), R_OK | W_OK) == 0);
    if (!rw_ok) {
        error_msg = "V4L2 output device '" + dev_str +
                    "' is missing or not writable.\n"
                    "Load v4l2loopback for MS Teams with:\n"
                    "  sudo modprobe v4l2loopback video_nr=10 card_label=\"CV Virtual Camera\" "
                    "exclusive_caps=1\n"
                    "Ensure permissions: sudo usermod -aG video $USER";
        return false;
    }
    return true;
}

GstElement* add_element(GstElement* pipeline, const char* factory, const char* name,
                        std::string& error_msg) {
    GstElement* el = gst_element_factory_make(factory, name);
    if (!el) {
        error_msg =
            std::string("Failed to create GStreamer element '") + factory +
            "'. Ensure required GStreamer plugins are installed and GST_PLUGIN_PATH is set.";
        return nullptr;
    }
    if (!gst_bin_add(GST_BIN(pipeline), el)) {
        gst_object_unref(el);
        error_msg = std::string("Failed to add GStreamer element '") + factory + "' to pipeline.";
        return nullptr;
    }
    return el;
}

bool set_capsfilter_string(GstElement* capsfilter, std::string_view caps_str,
                           std::string& error_msg) {
    const std::string owned(caps_str);
    gstcv::CapsPtr caps(gst_caps_from_string(owned.c_str()));
    if (!caps) {
        error_msg = "Failed to parse GStreamer caps string: " + owned;
        return false;
    }
    g_object_set(G_OBJECT(capsfilter), "caps", caps.get(), nullptr);
    return true;
}

bool append_source_chain(GstElement* pipeline, std::vector<GstElement*>& chain,
                         const SourceSpec& spec, std::string& error_msg) {
    GstElement* src = nullptr;
    if (!spec.test_pattern.empty()) {
        src = add_element(pipeline, "videotestsrc", "src", error_msg);
        if (!src) {
            return false;
        }
        gst_util_set_object_arg(G_OBJECT(src), "pattern", spec.test_pattern.c_str());
        if (spec.is_live) {
            g_object_set(G_OBJECT(src), "is-live", TRUE, nullptr);
        }
        if (spec.num_buffers > 0) {
            g_object_set(G_OBJECT(src), "num-buffers", spec.num_buffers, nullptr);
        }
    } else {
        src = add_element(pipeline, "v4l2src", "src", error_msg);
        if (!src) {
            return false;
        }
        g_object_set(G_OBJECT(src), "device", spec.input_device.c_str(), nullptr);
    }
    chain.push_back(src);

    GstElement* src_convert = add_element(pipeline, "videoconvert", "src_convert", error_msg);
    if (!src_convert) {
        return false;
    }
    chain.push_back(src_convert);

    GstElement* src_scale = add_element(pipeline, "videoscale", "src_scale", error_msg);
    if (!src_scale) {
        return false;
    }
    chain.push_back(src_scale);

    GstElement* src_rate = add_element(pipeline, "videorate", "src_rate", error_msg);
    if (!src_rate) {
        return false;
    }
    chain.push_back(src_rate);

    GstElement* src_caps = add_element(pipeline, "capsfilter", "src_caps", error_msg);
    if (!src_caps) {
        return false;
    }

    std::ostringstream oss;
    oss << "video/x-raw,format=BGR,width=" << spec.width << ",height=" << spec.height
        << ",framerate=" << spec.fps << "/1";
    if (!set_capsfilter_string(src_caps, oss.str(), error_msg)) {
        return false;
    }
    chain.push_back(src_caps);
    return true;
}

bool link_elements(const std::vector<GstElement*>& elems, std::string& error_msg) {
    for (std::size_t i = 0; i + 1 < elems.size(); ++i) {
        if (!gst_element_link(elems[i], elems[i + 1])) {
            error_msg = std::string("Failed to link '") + GST_ELEMENT_NAME(elems[i]) + "' -> '" +
                        GST_ELEMENT_NAME(elems[i + 1]) + "'";
            return false;
        }
    }
    return true;
}

GstElement* make_leaky_queue(GstElement* pipeline, const char* name, std::string& error_msg) {
    GstElement* queue = add_element(pipeline, "queue", name, error_msg);
    if (!queue) {
        return nullptr;
    }
    g_object_set(G_OBJECT(queue), "leaky", 2, "max-size-buffers", 2, "max-size-bytes", 0,
                 "max-size-time", static_cast<guint64>(0), nullptr);
    return queue;
}

} // namespace cvcam

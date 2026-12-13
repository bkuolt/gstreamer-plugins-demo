/**
 * @file cv_filter_utils.hpp
 * @brief Shared helpers for color GStreamer video filter plugins.
 * @ingroup gstcv_common
 */

#pragma once

#include <gst/video/video.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>

#ifndef GST_PACKAGE_AUTHOR
/** @brief Default GStreamer element author string when not provided by CMake. */
#define GST_PACKAGE_AUTHOR "Bastian"
#endif

namespace gstcv {

/**
 * @brief Builds the standard color sink pad template supporting BGR, RGB, BGRA, and RGBA.
 * @return Static sink pad template.
 */
[[nodiscard]] inline GstStaticPadTemplate make_color_sink_template() {
    return GST_STATIC_PAD_TEMPLATE(
        "sink", GST_PAD_SINK, GST_PAD_ALWAYS,
        GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA }")));
}

/**
 * @brief Builds the standard color source pad template supporting BGR, RGB, BGRA, and RGBA.
 * @return Static source pad template.
 */
[[nodiscard]] inline GstStaticPadTemplate make_color_src_template() {
    return GST_STATIC_PAD_TEMPLATE(
        "src", GST_PAD_SRC, GST_PAD_ALWAYS,
        GST_STATIC_CAPS(GST_VIDEO_CAPS_MAKE("{ BGR, RGB, BGRA, RGBA }")));
}

/**
 * @brief Registers standard sink and source pad templates on a @c GstElementClass.
 * @param element_class Target element class.
 * @param sink_tmpl Sink static pad template.
 * @param src_tmpl Source static pad template.
 */
inline void register_color_pad_templates(GstElementClass* element_class,
                                         GstStaticPadTemplate* sink_tmpl,
                                         GstStaticPadTemplate* src_tmpl) {
    gst_element_class_add_static_pad_template(element_class, sink_tmpl);
    gst_element_class_add_static_pad_template(element_class, src_tmpl);
}

/**
 * @brief Sets standardized GStreamer element metadata using the build-defined author.
 * @param element_class Target element class.
 * @param longname Human-readable element name.
 * @param klass GStreamer element classification string.
 * @param description Concise functional description.
 */
inline void set_element_details(GstElementClass* element_class, const char* longname,
                                const char* klass, const char* description) {
    gst_element_class_set_static_metadata(element_class, longname, klass, description,
                                          GST_PACKAGE_AUTHOR);
}

/**
 * @brief Allocates a C++ state struct inside a GLib-zero-initialized GObject instance.
 * @tparam TState C++ state struct type.
 * @param state_ptr Reference to the state pointer stored in the GObject struct.
 */
template <typename TState> inline void init_state(TState*& state_ptr) {
    state_ptr = new TState();
}

/**
 * @brief Destroys and nulls a C++ state struct inside GObject @c finalize().
 * @tparam TState C++ state struct type.
 * @param state_ptr Reference to the state pointer stored in the GObject struct.
 */
template <typename TState> inline void destroy_state(TState*& state_ptr) noexcept {
    delete state_ptr;
    state_ptr = nullptr;
}

/**
 * @brief Clamps @p v to at least @p min_v and forces it to be odd (for OpenCV kernel sizes).
 * @param v Input kernel size.
 * @param min_v Minimum odd value (default: 3).
 * @return Odd integer greater than or equal to @p min_v.
 */
[[nodiscard]] inline int clamp_odd(int v, int min_v = 3) noexcept {
    return std::max(min_v, v | 1);
}

/**
 * @brief Returns a @c CV_8UC3 BGR view or converted copy from BGR/RGB/BGRA/RGBA @p src.
 * @param src Wrapped input plane-0 matrix.
 * @param fmt Negotiated GStreamer video format.
 * @param scratch Reusable destination matrix for format conversions.
 * @return BGR @c CV_8UC3 matrix, or an empty matrix on unsupported format.
 */
[[nodiscard]] inline cv::Mat to_bgr(const cv::Mat& src, GstVideoFormat fmt, cv::Mat& scratch) {
    switch (fmt) {
    case GST_VIDEO_FORMAT_BGR:
        return src;
    case GST_VIDEO_FORMAT_RGB:
        cv::cvtColor(src, scratch, cv::COLOR_RGB2BGR);
        return scratch;
    case GST_VIDEO_FORMAT_BGRA:
        cv::cvtColor(src, scratch, cv::COLOR_BGRA2BGR);
        return scratch;
    case GST_VIDEO_FORMAT_RGBA:
        cv::cvtColor(src, scratch, cv::COLOR_RGBA2BGR);
        return scratch;
    default:
        return {};
    }
}

/**
 * @brief Writes @p bgr (@c CV_8UC3) back into @p dst (BGR/RGB/BGRA/RGBA), preserving alpha.
 * @param bgr Processed BGR matrix.
 * @param dst Destination plane-0 matrix.
 * @param fmt Negotiated GStreamer video format.
 */
inline void from_bgr(const cv::Mat& bgr, cv::Mat& dst, GstVideoFormat fmt) {
    switch (fmt) {
    case GST_VIDEO_FORMAT_BGR:
        if (bgr.data != dst.data) {
            bgr.copyTo(dst);
        }
        break;
    case GST_VIDEO_FORMAT_RGB:
        cv::cvtColor(bgr, dst, cv::COLOR_BGR2RGB);
        break;
    case GST_VIDEO_FORMAT_BGRA: {
        const int from_to[] = {0, 0, 1, 1, 2, 2};
        cv::mixChannels(&bgr, 1, &dst, 1, from_to, 3);
        break;
    }
    case GST_VIDEO_FORMAT_RGBA: {
        const int from_to[] = {0, 2, 1, 1, 2, 0};
        cv::mixChannels(&bgr, 1, &dst, 1, from_to, 3);
        break;
    }
    default:
        break;
    }
}

} // namespace gstcv

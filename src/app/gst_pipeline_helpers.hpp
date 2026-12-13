/**
 * @file gst_pipeline_helpers.hpp
 * @brief Shared GStreamer pipeline construction helpers for CLI and Qt6/QML modes.
 * @ingroup gstcv_app
 */

#pragma once

#include <gst/gst.h>

#include <string>
#include <string_view>
#include <vector>

namespace cvcam {

/**
 * @brief Video source configuration shared between headless CLI and Qt6/QML pipelines.
 */
struct SourceSpec {
    std::string input_device = "/dev/video0"; ///< V4L2 capture device path.
    std::string test_pattern;                 ///< Non-empty selects @c videotestsrc pattern.
    int width = 1280;                         ///< Target negotiated frame width in pixels.
    int height = 720;                         ///< Target negotiated frame height in pixels.
    int fps = 30;                             ///< Target negotiated framerate in FPS.
    int num_buffers = -1;                     ///< Optional @c videotestsrc buffer count limit.
    bool is_live = false;                     ///< Whether @c videotestsrc runs in live mode.
};

/**
 * @brief Verifies that a V4L2 output device exists and is readable/writable by the current user.
 * @param device Path to the target V4L2 loopback node (e.g. @c "/dev/video10").
 * @param[out] error_msg Populated with an actionable setup hint if the device is not ready.
 * @return @c true if @p device is accessible for R/W, @c false otherwise.
 */
[[nodiscard]] bool check_v4l2_output_ready(std::string_view device, std::string& error_msg);

/**
 * @brief Creates a GStreamer element from @p factory and adds it to @p pipeline.
 *
 * Ownership of the floating element reference is transferred to @p pipeline.
 *
 * @param pipeline Destination @c GstPipeline / @c GstBin.
 * @param factory Registered GStreamer element factory name.
 * @param name Instance name inside the pipeline.
 * @param[out] error_msg Populated on failure.
 * @return Borrowed pointer to the added element, or @c nullptr on error.
 */
[[nodiscard]] GstElement* add_element(GstElement* pipeline, const char* factory, const char* name,
                                      std::string& error_msg);

/**
 * @brief Parses @p caps_str and assigns the resulting @c GstCaps to a @c capsfilter element.
 * @param capsfilter Target @c capsfilter element.
 * @param caps_str GStreamer caps string (e.g. @c "video/x-raw,format=BGR,width=1280,height=720").
 * @param[out] error_msg Populated if parsing fails.
 * @return @c true on success, @c false otherwise.
 */
[[nodiscard]] bool set_capsfilter_string(GstElement* capsfilter, std::string_view caps_str,
                                         std::string& error_msg);

/**
 * @brief Appends a normalized video source chain to @p pipeline and @p chain.
 *
 * Constructs:
 * @c (v4l2src|videotestsrc) -> @c videoconvert -> @c videoscale -> @c videorate -> @c
 * capsfilter(BGR).
 *
 * @param pipeline Owning GStreamer pipeline.
 * @param[in,out] chain Element sequence to append the source elements to.
 * @param spec Source device, test pattern, resolution, and framerate specification.
 * @param[out] error_msg Populated on failure.
 * @return @c true on success, @c false otherwise.
 */
[[nodiscard]] bool append_source_chain(GstElement* pipeline, std::vector<GstElement*>& chain,
                                       const SourceSpec& spec, std::string& error_msg);

/**
 * @brief Links elements sequentially in @p elems via @c gst_element_link().
 * @param elems Ordered vector of elements to link pairwise.
 * @param[out] error_msg Populated with the failing element names on link error.
 * @return @c true if all links succeeded, @c false otherwise.
 */
[[nodiscard]] bool link_elements(const std::vector<GstElement*>& elems, std::string& error_msg);

/**
 * @brief Adds a downstream-leaky 2-buffer @c queue element to @p pipeline.
 * @param pipeline Owning GStreamer pipeline.
 * @param name Queue element name.
 * @param[out] error_msg Populated on failure.
 * @return Borrowed pointer to the configured @c queue, or @c nullptr on failure.
 */
[[nodiscard]] GstElement* make_leaky_queue(GstElement* pipeline, const char* name,
                                           std::string& error_msg);

} // namespace cvcam

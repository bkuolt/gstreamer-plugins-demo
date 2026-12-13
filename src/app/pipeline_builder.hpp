/**
 * @file pipeline_builder.hpp
 * @brief Headless CLI GStreamer pipeline builder for @c cvcam.
 * @ingroup gstcv_app
 */

#pragma once

#include "app/cli.hpp"
#include "common/gst_raii.hpp"

#include <string>

namespace cvcam {

/**
 * @brief Constructs a complete GStreamer pipeline for headless CLI execution.
 * @param cfg Parsed command-line configuration.
 * @param[out] error_msg Human-readable error message on failure.
 * @return Owning RAII handle to the constructed pipeline, or empty pointer on error.
 */
[[nodiscard]] gstcv::GstPtr<GstElement> build_pipeline(const AppConfig& cfg,
                                                       std::string& error_msg);

} // namespace cvcam

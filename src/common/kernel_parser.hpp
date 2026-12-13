/**
 * @file kernel_parser.hpp
 * @brief Locale-independent parser for 3x3 and 5x5 OpenCV convolution kernel strings.
 * @ingroup gstcv_common
 */

#pragma once

#include <opencv2/core.hpp>

#include <optional>
#include <string_view>

namespace gstcv {

/**
 * @brief Parses 9 (3x3) or 25 (5x5) comma-, semicolon-, or whitespace-separated finite floats
 * into a @c CV_32F @c cv::Mat.
 *
 * Uses C++17 @c std::from_chars so decimal parsing is completely independent of @c LC_NUMERIC.
 *
 * @param spec Kernel specification string (e.g. @c "0,-1,0,-1,5,-1,0,-1,0").
 * @return Parsed square @c CV_32F matrix on success, or @c std::nullopt on invalid input.
 */
[[nodiscard]] std::optional<cv::Mat> parse_kernel_matrix(std::string_view spec);

} // namespace gstcv

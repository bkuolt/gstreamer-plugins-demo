/**
 * @file cv_frame.hpp
 * @brief Zero-copy GstVideoFrame to OpenCV cv::Mat wrappers and format utilities.
 * @ingroup gstcv_common
 */

#pragma once

#include <gst/video/video.h>
#include <opencv2/core.hpp>

#include <cstdint>
#include <string_view>

namespace gstcv {

/**
 * @brief High-level pixel plane layout classification for supported GStreamer formats.
 */
enum class FrameLayout {
    Unsupported = 0, ///< Unsupported or unknown pixel format.
    Color3,          ///< Packed 3-channel 8-bit color (BGR, RGB -> @c CV_8UC3 on plane 0).
    Color4,          ///< Packed 4-channel 8-bit color (BGRA, RGBA -> @c CV_8UC4 on plane 0).
    Gray8,           ///< Single-channel 8-bit grayscale (GRAY8 -> @c CV_8UC1 on plane 0).
    YuvPlanarY,      ///< Planar YUV with luma on plane 0 (NV12, I420 -> @c CV_8UC1 on plane 0).
};

/**
 * @brief Classifies a GStreamer pixel format into a @ref FrameLayout.
 * @param format GStreamer video format.
 * @return Layout category for @p format.
 */
[[nodiscard]] FrameLayout classify_format(GstVideoFormat format) noexcept;

/**
 * @brief Wraps plane 0 of a mapped @c GstVideoFrame without copying pixel data.
 * @param frame Mapped GStreamer video frame.
 * @return Zero-copy @c cv::Mat header, or an empty matrix if unsupported or invalid.
 */
[[nodiscard]] cv::Mat wrap_plane0(GstVideoFrame* frame);

/**
 * @brief Returns a @c CV_8UC1 grayscale view of @p frame.
 *
 * Zero-copy for GRAY8, NV12, and I420; converts into @p scratch for BGR, RGB, BGRA, and RGBA.
 *
 * @param frame Mapped GStreamer video frame.
 * @param scratch Reusable scratch matrix for color-to-gray conversions.
 * @return Grayscale @c CV_8UC1 matrix, or an empty matrix on error.
 */
[[nodiscard]] cv::Mat extract_grayscale(GstVideoFrame* frame, cv::Mat& scratch);

/**
 * @brief Copies auxiliary planes @c 1..(N-1) from @p src to @p dst.
 *
 * Preserves chroma planes for planar YUV formats such as NV12 and I420 in out-of-place filters.
 *
 * @param dst Destination mapped frame.
 * @param src Source mapped frame.
 * @return @c true if all extra planes were copied successfully, @c false otherwise.
 */
[[nodiscard]] bool copy_extra_planes(GstVideoFrame* dst, const GstVideoFrame* src);

/**
 * @brief Converts logical RGBA color channels into a format-ordered @c cv::Scalar.
 * @param format Target GStreamer video format.
 * @param r Red channel value (0..255).
 * @param g Green channel value (0..255).
 * @param b Blue channel value (0..255).
 * @param a Alpha channel value (0..255, default: 255).
 * @return Channel-ordered @c cv::Scalar suitable for OpenCV drawing operations.
 */
[[nodiscard]] cv::Scalar make_color_scalar(GstVideoFormat format, uint8_t r, uint8_t g, uint8_t b,
                                           uint8_t a = 255) noexcept;

/**
 * @brief Returns the human-readable name of a @c GstVideoFormat.
 * @param format GStreamer video format.
 * @return Format name string view, or @c "UNKNOWN" if unrecognized.
 */
[[nodiscard]] std::string_view format_name(GstVideoFormat format) noexcept;

} // namespace gstcv

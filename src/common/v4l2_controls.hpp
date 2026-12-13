/**
 * @file v4l2_controls.hpp
 * @brief Non-blocking Linux V4L2 device enumeration and camera control queries.
 * @ingroup gstcv_common
 */

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gstcv {

/**
 * @brief Snapshot of capabilities and selected camera controls read from a V4L2 device.
 */
struct V4l2ControlSnapshot {
    bool device_accessible =
        false;               ///< @c true if the device opened and answered @c VIDIOC_QUERYCAP.
    bool is_capture = false; ///< @c true if the device supports @c V4L2_CAP_VIDEO_CAPTURE.
    bool is_output = false;  ///< @c true if the device supports @c V4L2_CAP_VIDEO_OUTPUT.
    std::string card_name;   ///< Human-readable card name reported by the kernel driver.
    std::string driver_name; ///< V4L2 driver name (e.g. @c "uvcvideo", @c "v4l2 loopback").
    std::optional<int32_t>
        exposure_absolute;                 ///< @c V4L2_CID_EXPOSURE_ABSOLUTE value, if available.
    std::optional<int32_t> gain;           ///< @c V4L2_CID_GAIN value, if available.
    std::optional<int32_t> focus_absolute; ///< @c V4L2_CID_FOCUS_ABSOLUTE value, if available.
    std::optional<int32_t> brightness;     ///< @c V4L2_CID_BRIGHTNESS value, if available.
};

/**
 * @brief Summary metadata for an enumerated @c /dev/video* device.
 */
struct V4l2DeviceInfo {
    std::string path;        ///< Device node path (e.g. @c "/dev/video0").
    std::string card_name;   ///< Device card name.
    std::string driver_name; ///< Kernel driver name.
    bool is_capture = false; ///< Supports video capture.
    bool is_output = false;  ///< Supports video output (e.g. @c v4l2loopback).
};

/**
 * @brief Queries V4L2 capabilities and camera controls without blocking.
 * @param device_path Path to a V4L2 device node (e.g. @c "/dev/video0").
 * @return Populated control snapshot; @ref V4l2ControlSnapshot::device_accessible is @c false on
 * error.
 */
[[nodiscard]] V4l2ControlSnapshot read_v4l2_controls(std::string_view device_path);

/**
 * @brief Scans @c /dev/video0 through @c /dev/video63 and returns accessible V4L2 devices.
 * @return Vector of discovered device descriptors.
 */
[[nodiscard]] std::vector<V4l2DeviceInfo> list_v4l2_devices();

} // namespace gstcv

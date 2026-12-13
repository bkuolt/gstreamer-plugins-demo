#include "common/v4l2_controls.hpp"

#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cstring>
#include <filesystem>

namespace gstcv {
namespace {

struct FdGuard {
    int fd = -1;
    ~FdGuard() {
        if (fd >= 0) {
            ::close(fd);
        }
    }
    FdGuard(const FdGuard&) = delete;
    FdGuard& operator=(const FdGuard&) = delete;
    FdGuard(FdGuard&&) = delete;
    FdGuard& operator=(FdGuard&&) = delete;
};

[[nodiscard]] std::optional<int32_t> query_ctrl(int fd, uint32_t cid) {
    struct v4l2_queryctrl qctrl{};
    qctrl.id = cid;
    if (::ioctl(fd, VIDIOC_QUERYCTRL, &qctrl) != 0) {
        return std::nullopt;
    }
    if ((qctrl.flags & V4L2_CTRL_FLAG_DISABLED) != 0) {
        return std::nullopt;
    }

    struct v4l2_control ctrl{};
    ctrl.id = cid;
    if (::ioctl(fd, VIDIOC_G_CTRL, &ctrl) != 0) {
        return std::nullopt;
    }
    return ctrl.value;
}

} // namespace

V4l2ControlSnapshot read_v4l2_controls(std::string_view device_path) {
    V4l2ControlSnapshot snapshot;
    if (device_path.empty()) {
        return snapshot;
    }

    const std::string path(device_path);
    const FdGuard guard{::open(path.c_str(), O_RDONLY | O_NONBLOCK)};
    if (guard.fd < 0) {
        return snapshot;
    }

    struct v4l2_capability cap{};
    if (::ioctl(guard.fd, VIDIOC_QUERYCAP, &cap) != 0) {
        return snapshot;
    }

    const uint32_t caps =
        (cap.capabilities & V4L2_CAP_DEVICE_CAPS) != 0 ? cap.device_caps : cap.capabilities;

    snapshot.device_accessible = true;
    snapshot.is_capture = (caps & V4L2_CAP_VIDEO_CAPTURE) != 0;
    snapshot.is_output = (caps & V4L2_CAP_VIDEO_OUTPUT) != 0;
    const auto* card_ptr = reinterpret_cast<const char*>(cap.card);
    snapshot.card_name.assign(card_ptr, ::strnlen(card_ptr, sizeof(cap.card)));
    const auto* drv_ptr = reinterpret_cast<const char*>(cap.driver);
    snapshot.driver_name.assign(drv_ptr, ::strnlen(drv_ptr, sizeof(cap.driver)));

    snapshot.exposure_absolute = query_ctrl(guard.fd, V4L2_CID_EXPOSURE_ABSOLUTE);
    snapshot.gain = query_ctrl(guard.fd, V4L2_CID_GAIN);
    snapshot.focus_absolute = query_ctrl(guard.fd, V4L2_CID_FOCUS_ABSOLUTE);
    snapshot.brightness = query_ctrl(guard.fd, V4L2_CID_BRIGHTNESS);
    return snapshot;
}

std::vector<V4l2DeviceInfo> list_v4l2_devices() {
    std::vector<V4l2DeviceInfo> devices;
    for (int idx = 0; idx < 64; ++idx) {
        const std::string path = "/dev/video" + std::to_string(idx);
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) {
            continue;
        }
        const auto snap = read_v4l2_controls(path);
        if (!snap.device_accessible) {
            continue;
        }
        devices.push_back(V4l2DeviceInfo{
            path,
            snap.card_name,
            snap.driver_name,
            snap.is_capture,
            snap.is_output,
        });
    }
    return devices;
}

} // namespace gstcv

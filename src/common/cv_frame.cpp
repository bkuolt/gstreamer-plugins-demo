#include "common/cv_frame.hpp"

#include <opencv2/imgproc.hpp>

namespace gstcv {

FrameLayout classify_format(GstVideoFormat format) noexcept {
    switch (format) {
    case GST_VIDEO_FORMAT_BGR:
    case GST_VIDEO_FORMAT_RGB:
        return FrameLayout::Color3;
    case GST_VIDEO_FORMAT_BGRA:
    case GST_VIDEO_FORMAT_RGBA:
        return FrameLayout::Color4;
    case GST_VIDEO_FORMAT_GRAY8:
        return FrameLayout::Gray8;
    case GST_VIDEO_FORMAT_NV12:
    case GST_VIDEO_FORMAT_I420:
        return FrameLayout::YuvPlanarY;
    default:
        return FrameLayout::Unsupported;
    }
}

cv::Mat wrap_plane0(GstVideoFrame* frame) {
    if (!frame || !GST_VIDEO_FRAME_PLANE_DATA(frame, 0)) {
        return {};
    }

    int cv_type = -1;
    switch (classify_format(GST_VIDEO_FRAME_FORMAT(frame))) {
    case FrameLayout::Color3:
        cv_type = CV_8UC3;
        break;
    case FrameLayout::Color4:
        cv_type = CV_8UC4;
        break;
    case FrameLayout::Gray8:
    case FrameLayout::YuvPlanarY:
        cv_type = CV_8UC1;
        break;
    case FrameLayout::Unsupported:
    default:
        return {};
    }

    return {GST_VIDEO_FRAME_HEIGHT(frame), GST_VIDEO_FRAME_WIDTH(frame), cv_type,
            GST_VIDEO_FRAME_PLANE_DATA(frame, 0),
            static_cast<size_t>(GST_VIDEO_FRAME_PLANE_STRIDE(frame, 0))};
}

cv::Mat extract_grayscale(GstVideoFrame* frame, cv::Mat& scratch) {
    cv::Mat plane0 = wrap_plane0(frame);
    if (plane0.empty()) {
        return {};
    }

    switch (GST_VIDEO_FRAME_FORMAT(frame)) {
    case GST_VIDEO_FORMAT_GRAY8:
    case GST_VIDEO_FORMAT_NV12:
    case GST_VIDEO_FORMAT_I420:
        return plane0;
    case GST_VIDEO_FORMAT_BGR:
        cv::cvtColor(plane0, scratch, cv::COLOR_BGR2GRAY);
        return scratch;
    case GST_VIDEO_FORMAT_RGB:
        cv::cvtColor(plane0, scratch, cv::COLOR_RGB2GRAY);
        return scratch;
    case GST_VIDEO_FORMAT_BGRA:
        cv::cvtColor(plane0, scratch, cv::COLOR_BGRA2GRAY);
        return scratch;
    case GST_VIDEO_FORMAT_RGBA:
        cv::cvtColor(plane0, scratch, cv::COLOR_RGBA2GRAY);
        return scratch;
    default:
        return {};
    }
}

bool copy_extra_planes(GstVideoFrame* dst, const GstVideoFrame* src) {
    if (!dst || !src) {
        return false;
    }
    const guint planes = GST_VIDEO_FRAME_N_PLANES(src);
    for (guint p = 1; p < planes; ++p) {
        if (!gst_video_frame_copy_plane(dst, src, p)) {
            return false;
        }
    }
    return true;
}

cv::Scalar make_color_scalar(GstVideoFormat format, uint8_t r, uint8_t g, uint8_t b,
                             uint8_t a) noexcept {
    switch (format) {
    case GST_VIDEO_FORMAT_BGR:
    case GST_VIDEO_FORMAT_BGRA:
        return {static_cast<double>(b), static_cast<double>(g), static_cast<double>(r),
                static_cast<double>(a)};
    case GST_VIDEO_FORMAT_RGB:
    case GST_VIDEO_FORMAT_RGBA:
        return {static_cast<double>(r), static_cast<double>(g), static_cast<double>(b),
                static_cast<double>(a)};
    case GST_VIDEO_FORMAT_GRAY8:
    case GST_VIDEO_FORMAT_NV12:
    case GST_VIDEO_FORMAT_I420: {
        const auto y = static_cast<uint8_t>(0.299 * r + 0.587 * g + 0.114 * b);
        return {static_cast<double>(y)};
    }
    default:
        return {static_cast<double>(b), static_cast<double>(g), static_cast<double>(r),
                static_cast<double>(a)};
    }
}

std::string_view format_name(GstVideoFormat format) noexcept {
    const char* name = gst_video_format_to_string(format);
    return name ? std::string_view(name) : std::string_view("UNKNOWN");
}

} // namespace gstcv

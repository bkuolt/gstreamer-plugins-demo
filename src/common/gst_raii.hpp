/**
 * @file gst_raii.hpp
 * @brief Lightweight C++17 RAII wrappers for GStreamer and GLib resources.
 * @ingroup gstcv_common
 *
 * @note Ownership rule: @c gst_element_factory_make() returns a floating reference
 * whose ownership is transferred to its parent @c GstBin on @c gst_bin_add().
 * Only wrap strong (caller-owned) references in @ref gstcv::GstPtr.
 */

#pragma once

#include <gst/gst.h>
#include <gst/video/video.h>

#include <memory>

namespace gstcv {

/**
 * @brief Standard GObject/GParamFlags combination for read-write static-string properties.
 */
inline constexpr GParamFlags kPropReadWrite =
    static_cast<GParamFlags>(G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);

/**
 * @brief RAII scope guard for @c GST_OBJECT_LOCK / @c GST_OBJECT_UNLOCK.
 */
class ObjectLock {
public:
    /**
     * @brief Acquires the GstObject mutex for @p obj.
     * @param obj Pointer to a GstObject (or derived instance).
     */
    explicit ObjectLock(gpointer obj) noexcept : obj_(obj) { GST_OBJECT_LOCK(obj_); }

    /**
     * @brief Releases the GstObject mutex.
     */
    ~ObjectLock() { GST_OBJECT_UNLOCK(obj_); }

    ObjectLock(const ObjectLock&) = delete;
    ObjectLock& operator=(const ObjectLock&) = delete;
    ObjectLock(ObjectLock&&) = delete;
    ObjectLock& operator=(ObjectLock&&) = delete;

private:
    gpointer obj_;
};

/// @cond INTERNAL
namespace detail {

template <typename T> struct GstObjectDeleter {
    void operator()(T* ptr) const noexcept {
        if (ptr) {
            gst_object_unref(ptr);
        }
    }
};

struct CapsDeleter {
    void operator()(GstCaps* p) const noexcept {
        if (p) {
            gst_caps_unref(p);
        }
    }
};

struct BufferDeleter {
    void operator()(GstBuffer* p) const noexcept {
        if (p) {
            gst_buffer_unref(p);
        }
    }
};

struct SampleDeleter {
    void operator()(GstSample* p) const noexcept {
        if (p) {
            gst_sample_unref(p);
        }
    }
};

struct MessageDeleter {
    void operator()(GstMessage* p) const noexcept {
        if (p) {
            gst_message_unref(p);
        }
    }
};

struct ErrorDeleter {
    void operator()(GError* p) const noexcept {
        if (p) {
            g_error_free(p);
        }
    }
};

struct GlibStrDeleter {
    void operator()(gchar* p) const noexcept { g_free(p); }
};

struct MainLoopDeleter {
    void operator()(GMainLoop* p) const noexcept {
        if (p) {
            g_main_loop_unref(p);
        }
    }
};

} // namespace detail
/// @endcond

/** @brief Unique owning pointer for strong @c GstObject references. */
template <typename T> using GstPtr = std::unique_ptr<T, detail::GstObjectDeleter<T>>;

/** @brief Unique owning pointer for @c GstCaps. */
using CapsPtr = std::unique_ptr<GstCaps, detail::CapsDeleter>;

/** @brief Unique owning pointer for @c GstBuffer. */
using BufferPtr = std::unique_ptr<GstBuffer, detail::BufferDeleter>;

/** @brief Unique owning pointer for @c GstSample. */
using SamplePtr = std::unique_ptr<GstSample, detail::SampleDeleter>;

/** @brief Unique owning pointer for @c GstMessage. */
using MessagePtr = std::unique_ptr<GstMessage, detail::MessageDeleter>;

/** @brief Unique owning pointer for @c GError. */
using ErrorPtr = std::unique_ptr<GError, detail::ErrorDeleter>;

/** @brief Unique owning pointer for GLib heap-allocated strings (@c g_free). */
using GlibStrPtr = std::unique_ptr<gchar, detail::GlibStrDeleter>;

/** @brief Unique owning pointer for @c GMainLoop. */
using MainLoopPtr = std::unique_ptr<GMainLoop, detail::MainLoopDeleter>;

/**
 * @brief RAII wrapper mapping a @c GstVideoFrame and unmapping automatically on scope exit.
 */
class MappedVideoFrame {
public:
    /** @brief Constructs an unmapped video frame wrapper. */
    MappedVideoFrame() = default;

    /** @brief Unmaps the video frame if currently mapped. */
    ~MappedVideoFrame() { unmap(); }

    MappedVideoFrame(const MappedVideoFrame&) = delete;
    MappedVideoFrame& operator=(const MappedVideoFrame&) = delete;
    MappedVideoFrame(MappedVideoFrame&&) = delete;
    MappedVideoFrame& operator=(MappedVideoFrame&&) = delete;

    /**
     * @brief Maps @p buffer using video metadata @p info and access @p flags.
     * @param info Video format/layout descriptor.
     * @param buffer GStreamer buffer to map.
     * @param flags Mapping flags (e.g. @c GST_MAP_READ or @c GST_MAP_READWRITE).
     * @return @c true on success, @c false otherwise.
     */
    [[nodiscard]] bool map(const GstVideoInfo* info, GstBuffer* buffer,
                           GstMapFlags flags) noexcept {
        unmap();
        if (!info || !buffer) {
            return false;
        }
        mapped_ = gst_video_frame_map(&frame_, info, buffer, flags) != FALSE;
        return mapped_;
    }

    /**
     * @brief Unmaps the currently mapped video frame, if any.
     */
    void unmap() noexcept {
        if (mapped_) {
            gst_video_frame_unmap(&frame_);
            mapped_ = false;
        }
    }

    /**
     * @brief Returns a pointer to the mapped @c GstVideoFrame, or @c nullptr if unmapped.
     * @return Mapped @c GstVideoFrame pointer or @c nullptr.
     */
    [[nodiscard]] GstVideoFrame* get() noexcept { return mapped_ ? &frame_ : nullptr; }

private:
    GstVideoFrame frame_{};
    bool mapped_ = false;
};

} // namespace gstcv

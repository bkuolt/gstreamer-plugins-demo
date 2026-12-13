/**
 * @file video_surface.hpp
 * @brief Thread-safe Qt Quick video surface item for rendering live GStreamer frames.
 * @ingroup gstcv_app
 */

#pragma once

#include <QImage>
#include <QMutex>
#include <QQuickPaintedItem>

namespace cvcam {

/**
 * @brief Custom @c QQuickPaintedItem displaying RGBA frames pushed from the GStreamer streaming
 * thread, with optional horizontal preview mirroring and frame freeze.
 */
class VideoSurfaceItem : public QQuickPaintedItem {
    Q_OBJECT

    Q_PROPERTY(bool mirrored READ mirrored WRITE setMirrored NOTIFY mirroredChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)

public:
    /**
     * @brief Constructs a video surface item.
     * @param parent Optional parent Quick item.
     */
    explicit VideoSurfaceItem(QQuickItem* parent = nullptr);

    /**
     * @brief Stores a new video frame in a thread-safe manner and schedules a UI repaint.
     * @param frame Deep-copied RGBA video frame.
     */
    void pushFrame(const QImage& frame);

    /**
     * @brief Clears the currently displayed frame and triggers a repaint.
     */
    void clear();

    /**
     * @brief Returns a thread-safe copy of the most recently rendered frame.
     * @return Latest frame image, or a null @c QImage when idle.
     */
    [[nodiscard]] QImage currentFrame();

    /** @brief Returns @c true when the local preview is horizontally mirrored. */
    [[nodiscard]] bool mirrored() const noexcept { return m_mirrored; }

    /** @brief Enables or disables horizontal mirroring of the local preview only. */
    void setMirrored(bool mirrored);

    /** @brief Returns @c true when preview frame updates are temporarily frozen. */
    [[nodiscard]] bool paused() const noexcept { return m_paused; }

    /** @brief Freezes or resumes preview updates without stopping the GStreamer stream. */
    void setPaused(bool paused);

    /**
     * @brief Renders the most recent frame letterboxed inside the item bounds.
     * @param painter Qt painter provided by the scene graph.
     */
    void paint(QPainter* painter) override;

signals:
    /** @brief Emitted when @ref mirrored changes. */
    void mirroredChanged();
    /** @brief Emitted when @ref paused changes. */
    void pausedChanged();

private:
    QMutex m_mutex;
    QImage m_frame;
    bool m_mirrored = false;
    bool m_paused = false;
};

} // namespace cvcam

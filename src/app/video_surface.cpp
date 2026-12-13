#include "app/video_surface.hpp"

#include <QColor>
#include <QFont>
#include <QMetaObject>
#include <QMutexLocker>
#include <QPainter>
#include <QPen>
#include <QRadialGradient>

namespace cvcam {

VideoSurfaceItem::VideoSurfaceItem(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setOpaquePainting(true);
    setRenderTarget(QQuickPaintedItem::Image);
}

void VideoSurfaceItem::pushFrame(const QImage& frame) {
    {
        QMutexLocker lock(&m_mutex);
        if (m_paused) {
            return;
        }
        m_frame = frame;
    }
    QMetaObject::invokeMethod(this, "update", Qt::QueuedConnection);
}

void VideoSurfaceItem::clear() {
    {
        QMutexLocker lock(&m_mutex);
        m_frame = QImage();
    }
    QMetaObject::invokeMethod(this, "update", Qt::QueuedConnection);
}

QImage VideoSurfaceItem::currentFrame() {
    QMutexLocker lock(&m_mutex);
    return m_frame;
}

void VideoSurfaceItem::setMirrored(bool mirrored) {
    {
        QMutexLocker lock(&m_mutex);
        if (m_mirrored == mirrored) {
            return;
        }
        m_mirrored = mirrored;
    }
    emit mirroredChanged();
    update();
}

void VideoSurfaceItem::setPaused(bool paused) {
    {
        QMutexLocker lock(&m_mutex);
        if (m_paused == paused) {
            return;
        }
        m_paused = paused;
    }
    emit pausedChanged();
    update();
}

void VideoSurfaceItem::paint(QPainter* painter) {
    QImage frame;
    bool mirrored = false;
    {
        QMutexLocker lock(&m_mutex);
        frame = m_frame;
        mirrored = m_mirrored;
    }

    const QRectF bounds = boundingRect();
    QRadialGradient bg(bounds.center(), bounds.width() * 0.7);
    bg.setColorAt(0.0, QColor("#101724"));
    bg.setColorAt(1.0, QColor("#06090E"));
    painter->fillRect(bounds, bg);

    if (frame.isNull()) {
        painter->setRenderHint(QPainter::Antialiasing, true);
        const QPointF c = bounds.center();

        // Subtle studio viewfinder reticle
        painter->setPen(QPen(QColor("#1F2C3F"), 1.5));
        painter->drawEllipse(c, 34, 34);
        painter->setPen(QPen(QColor("#38BDF8"), 1.5));
        painter->drawEllipse(c, 12, 12);

        const qreal bracket = 18.0;
        const qreal rx = std::min(bounds.width() * 0.28, 180.0);
        const qreal ry = std::min(bounds.height() * 0.28, 110.0);
        painter->setPen(QPen(QColor("#233248"), 1.5));
        // Top-left
        painter->drawLine(QPointF(c.x() - rx, c.y() - ry),
                          QPointF(c.x() - rx + bracket, c.y() - ry));
        painter->drawLine(QPointF(c.x() - rx, c.y() - ry),
                          QPointF(c.x() - rx, c.y() - ry + bracket));
        // Top-right
        painter->drawLine(QPointF(c.x() + rx, c.y() - ry),
                          QPointF(c.x() + rx - bracket, c.y() - ry));
        painter->drawLine(QPointF(c.x() + rx, c.y() - ry),
                          QPointF(c.x() + rx, c.y() - ry + bracket));
        // Bottom-left
        painter->drawLine(QPointF(c.x() - rx, c.y() + ry),
                          QPointF(c.x() - rx + bracket, c.y() + ry));
        painter->drawLine(QPointF(c.x() - rx, c.y() + ry),
                          QPointF(c.x() - rx, c.y() + ry - bracket));
        // Bottom-right
        painter->drawLine(QPointF(c.x() + rx, c.y() + ry),
                          QPointF(c.x() + rx - bracket, c.y() + ry));
        painter->drawLine(QPointF(c.x() + rx, c.y() + ry),
                          QPointF(c.x() + rx, c.y() + ry - bracket));

        painter->setPen(QColor("#94A3B8"));
        QFont titleFont = painter->font();
        titleFont.setPixelSize(14);
        titleFont.setBold(true);
        painter->setFont(titleFont);
        painter->drawText(QRectF(0, c.y() + 48, bounds.width(), 24),
                          Qt::AlignHCenter | Qt::AlignTop,
                          QStringLiteral("STANDBY — READY TO STREAM"));

        painter->setPen(QColor("#64748B"));
        QFont subFont = painter->font();
        subFont.setPixelSize(12);
        painter->setFont(subFont);
        painter->drawText(QRectF(0, c.y() + 72, bounds.width(), 22),
                          Qt::AlignHCenter | Qt::AlignTop,
                          QStringLiteral("Choose a Studio Preset or press Start Stream"));
        return;
    }

    const QSize targetSize = frame.size().scaled(bounds.size().toSize(), Qt::KeepAspectRatio);
    const int x = static_cast<int>((bounds.width() - targetSize.width()) * 0.5);
    const int y = static_cast<int>((bounds.height() - targetSize.height()) * 0.5);
    const QRect targetRect(x, y, targetSize.width(), targetSize.height());

    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (mirrored) {
        painter->save();
        painter->translate(targetRect.x() * 2 + targetRect.width(), 0);
        painter->scale(-1.0, 1.0);
        painter->drawImage(targetRect, frame);
        painter->restore();
    } else {
        painter->drawImage(targetRect, frame);
    }
}

} // namespace cvcam

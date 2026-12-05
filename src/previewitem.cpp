#include "previewitem.h"

#include <QPainter>

PreviewItem::PreviewItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setFillColor(Qt::black);
    connect(this, &QQuickItem::widthChanged, this, &PreviewItem::place);
    connect(this, &QQuickItem::heightChanged, this, &PreviewItem::place);
}

void PreviewItem::setSource(Backend *source) {
    if (source == m_source)
        return;
    if (m_source)
        disconnect(m_source, nullptr, this, nullptr);
    m_source = source;
    if (m_source)
        connect(m_source, &Backend::preview, this, &PreviewItem::show);
    emit sourceChanged();
}

void PreviewItem::show(const QImage &image) {
    const bool resized = image.size() != m_image.size();
    m_image = image;
    if (resized)
        place();
    update();
}

void PreviewItem::place() {
    QRectF rect;
    if (!m_image.isNull() && width() > 0 && height() > 0) {
        const QSizeF fitted = QSizeF(m_image.size()).scaled(QSizeF(width(), height()), Qt::KeepAspectRatio);
        rect = QRectF(QPointF((width() - fitted.width()) / 2, (height() - fitted.height()) / 2), fitted);
    }
    if (rect != m_pictureRect) {
        m_pictureRect = rect;
        emit pictureRectChanged();
    }
}

void PreviewItem::paint(QPainter *painter) {
    if (!m_image.isNull()) {
        // Nearest-neighbour scaling: smooth scaling of thirty pictures a
        // second is more than a phone's processor should spend on a preview.
        painter->setRenderHint(QPainter::SmoothPixmapTransform, false);
        painter->drawImage(m_pictureRect, m_image);
    }
    // Only now may the camera send the next picture, so pictures never queue
    // up behind a window that draws slower than the camera delivers.
    if (m_source)
        m_source->previewShown();
}

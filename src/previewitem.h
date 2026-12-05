#pragma once

#include <QImage>
#include <QPointer>
#include <QQuickPaintedItem>

#include "backend.h"

// Draws the camera's picture, fitted into the item. Painted rather than
// handed to the GPU, because the phones this runs on draw in software, where
// a painted picture costs a fraction of a video surface.
class PreviewItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Backend *source READ source WRITE setSource NOTIFY sourceChanged)
    // Where the picture lies within the item, for placing things on it.
    Q_PROPERTY(QRectF pictureRect READ pictureRect NOTIFY pictureRectChanged)

public:
    explicit PreviewItem(QQuickItem *parent = nullptr);

    Backend *source() const { return m_source; }
    void setSource(Backend *source);
    QRectF pictureRect() const { return m_pictureRect; }

    void paint(QPainter *painter) override;

signals:
    void sourceChanged();
    void pictureRectChanged();

private:
    void show(const QImage &image);
    void place();

    QPointer<Backend> m_source;
    QImage m_image;
    QRectF m_pictureRect;
};

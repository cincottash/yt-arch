// The hovered video's picture, title and details, shown in the list's right-hand side. It never takes clicks.
// Until the real thumbnails are fetched (with the real engine) it draws a stand-in picture.
#pragma once

#include "core/Library.h"

#include <QImage>
#include <QWidget>

class ThumbPreview : public QWidget {
public:
    explicit ThumbPreview(QWidget* parent = nullptr);
    void showVideo(const core::Video& v, const QString& sizeText);
    void setImage(const QImage& image);         // the real thumbnail, once it's there
    QString videoId() const { return m_video.id; }
    int heightForWidth(int w) const override;
    bool hasHeightForWidth() const override { return true; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QRect pictureRect(int w) const;
    core::Video m_video;
    QString m_size;
    QImage m_image;
};

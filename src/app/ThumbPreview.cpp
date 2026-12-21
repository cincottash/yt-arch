#include "ThumbPreview.h"

#include "core/Format.h"

#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>

namespace {
constexpr int kPad = 10;

// Lays text out in at most maxLines lines of width w; the last line ends in "…" if it doesn't fit. Returns the
// height used; draws only when p is given.
int drawWrapped(QPainter* p, const QString& text, const QFont& font, int x, int y, int w, int maxLines)
{
    QTextLayout layout(text, font);
    layout.beginLayout();
    const QFontMetrics fm(font);
    int h = 0, lines = 0;
    QStringList parts;
    while (lines < maxLines) {
        QTextLine line = layout.createLine();
        if (!line.isValid()) break;
        line.setLineWidth(w);
        QString s = text.mid(line.textStart(), line.textLength());
        if (lines == maxLines - 1 && line.textStart() + line.textLength() < text.size())
            s = fm.elidedText(text.mid(line.textStart()), Qt::ElideRight, w);
        parts << s.trimmed();
        h += fm.lineSpacing();
        ++lines;
    }
    layout.endLayout();
    if (p) {
        p->setFont(font);
        for (int i = 0; i < parts.size(); ++i) p->drawText(x, y + i * fm.lineSpacing() + fm.ascent(), parts.at(i));
    }
    return h;
}
}  // namespace

ThumbPreview::ThumbPreview(QWidget* parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    hide();
}

void ThumbPreview::showVideo(const core::Video& v, const QString& sizeText)
{
    if (v.id != m_video.id) m_image = QImage();
    m_video = v;
    m_size = sizeText;
    update();
    show();
    raise();
}

void ThumbPreview::setImage(const QImage& image)
{
    m_image = image;
    update();
}

QRect ThumbPreview::pictureRect(int w) const
{
    const int pw = w - 2 * kPad;
    return QRect(kPad, kPad, pw, pw * 9 / 16);
}

int ThumbPreview::heightForWidth(int w) const
{
    QFont bold = font();
    bold.setBold(true);
    const int titleH = drawWrapped(nullptr, m_video.title, bold, 0, 0, w - 2 * kPad, 2);
    return pictureRect(w).bottom() + 8 + titleH + 4 + fontMetrics().lineSpacing() + kPad;
}

void ThumbPreview::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPalette pal = palette();
    QPainterPath frame;
    frame.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
    p.fillPath(frame, pal.color(QPalette::Button));
    p.setPen(QPen(pal.color(QPalette::Mid), 1));
    p.drawPath(frame);

    const QRect pic = pictureRect(width());
    QPainterPath picPath;
    picPath.addRoundedRect(pic, 6, 6);
    p.save();
    p.setClipPath(picPath);
    if (!m_image.isNull()) {
        p.drawImage(pic, m_image);
    } else {
        // A stand-in picture: a gradient in a colour of its own for each video, and a play sign.
        const int hue = int(qHash(m_video.id) % 360);
        QLinearGradient g(pic.topLeft(), pic.bottomRight());
        g.setColorAt(0, QColor::fromHsv(hue, 120, 150));
        g.setColorAt(1, QColor::fromHsv((hue + 40) % 360, 160, 60));
        p.fillRect(pic, g);
        const QPointF c = QRectF(pic).center();
        const double r = pic.height() * 0.16;
        QPainterPath tri;
        tri.moveTo(c.x() - r * 0.6, c.y() - r);
        tri.lineTo(c.x() + r, c.y());
        tri.lineTo(c.x() - r * 0.6, c.y() + r);
        tri.closeSubpath();
        p.fillPath(tri, QColor(255, 255, 255, 220));
    }
    p.restore();

    // The length, in a dark badge at the picture's bottom right, as video sites show it.
    QFont small = font();
    small.setPointSizeF(font().pointSizeF() * 0.85);
    small.setBold(true);
    p.setFont(small);
    const QString len = core::fmt::length(m_video.seconds);
    const QFontMetrics sfm(small);
    QRect badge(0, 0, sfm.horizontalAdvance(len) + 10, sfm.height() + 2);
    badge.moveBottomRight(pic.bottomRight() - QPoint(6, 6));
    QPainterPath bp;
    bp.addRoundedRect(badge, 4, 4);
    p.fillPath(bp, QColor(0, 0, 0, 190));
    p.setPen(Qt::white);
    p.drawText(badge, Qt::AlignCenter, len);

    QFont bold = font();
    bold.setBold(true);
    p.setPen(pal.color(QPalette::Text));
    int y = pic.bottom() + 8;
    y += drawWrapped(&p, m_video.title, bold, kPad, y, width() - 2 * kPad, 2) + 4;
    QStringList details;
    if (m_video.uploaded.isValid()) details << QLocale::system().toString(m_video.uploaded, QLocale::ShortFormat);
    details << core::kindName(m_video.kind).chopped(1);   // "Video", "Short", "Live Stream"
    if (!m_size.isEmpty()) details << m_size;
    p.setFont(font());
    p.setPen(pal.color(QPalette::PlaceholderText));
    p.drawText(QRect(kPad, y, width() - 2 * kPad, fontMetrics().lineSpacing()), Qt::AlignLeft | Qt::AlignVCenter,
               fontMetrics().elidedText(details.join(QStringLiteral(" · ")), Qt::ElideRight, width() - 2 * kPad));
}

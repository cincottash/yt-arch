#include "RemotePreview.h"

#include <QIcon>
#include <QLabel>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QVBoxLayout>

RemotePreview::RemotePreview(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("previewPane"));
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(10, 6, 6, 6);
    v->setSpacing(8);
    m_picture = new QLabel;
    m_picture->setAlignment(Qt::AlignCenter);
    m_picture->setMinimumHeight(64);
    m_name = new QLabel;
    m_name->setWordWrap(true);
    m_name->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont f = m_name->font();
    f.setBold(true);
    m_name->setFont(f);
    m_details = new QLabel;
    m_details->setObjectName(QStringLiteral("muted"));
    m_details->setWordWrap(true);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_details->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_text = new QPlainTextEdit;
    m_text->setReadOnly(true);
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_text->hide();
    v->addWidget(m_picture);
    v->addWidget(m_name);
    v->addWidget(m_details);
    v->addWidget(m_text, 1);
    v->addStretch(0);
    setMinimumWidth(180);
    showMessage(QStringLiteral("Choose a file to see it here."));
}

void RemotePreview::showMessage(const QString& text)
{
    m_image = QImage();
    m_picture->clear();
    m_picture->hide();
    m_name->setText(QString());
    m_lines.clear();
    m_details->setText(text);
    m_text->clear();
    m_text->hide();
}

void RemotePreview::showItem(const QIcon& icon, const QString& name, const QStringList& details)
{
    m_image = QImage();
    m_picture->setPixmap(icon.pixmap(64, 64));
    m_picture->show();
    m_name->setText(name);
    m_lines = details;
    m_details->setText(m_lines.join(QLatin1Char('\n')));
    m_text->clear();
    m_text->hide();
}

void RemotePreview::setImage(const QImage& img)
{
    if (img.isNull()) return;
    m_image = img;
    m_picture->show();
    scaleImage();
}

void RemotePreview::scaleImage()
{
    if (m_image.isNull()) return;
    const int w = qMax(64, width() - 20);
    const int h = qMin(qMax(64, height() / 2), w * 3 / 2);
    m_picture->setPixmap(QPixmap::fromImage(m_image.scaled(w, h, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
}

void RemotePreview::setText(const QString& text)
{
    m_text->setPlainText(text);
    m_text->show();
}

void RemotePreview::addDetails(const QStringList& lines)
{
    m_lines += lines;
    m_details->setText(m_lines.join(QLatin1Char('\n')));
}

QString RemotePreview::shownName() const { return m_name->text(); }
bool RemotePreview::showsImage() const { return !m_image.isNull(); }
bool RemotePreview::showsText() const { return m_text->isVisible() || (!m_text->toPlainText().isEmpty() && !m_text->isHidden()); }

void RemotePreview::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    scaleImage();
}

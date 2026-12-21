// The Server page's preview pane (Alt+P), as File Explorer's details pane: the selected item's picture or text, its
// name and details. What it shows is fetched by the page; this only lays it out.
#pragma once

#include <QImage>
#include <QWidget>

class QLabel;
class QPlainTextEdit;

class RemotePreview : public QWidget {
    Q_OBJECT
public:
    explicit RemotePreview(QWidget* parent = nullptr);
    void showMessage(const QString& text);                         // nothing chosen, several chosen, ...
    void showItem(const QIcon& icon, const QString& name, const QStringList& details);
    void setImage(const QImage& img);                              // a picture file
    void setText(const QString& text);                             // the start of a text file
    void addDetails(const QStringList& lines);                     // more found later (a video's length, ...)
    QString shownName() const;                                     // tests
    bool showsImage() const;
    bool showsText() const;

protected:
    void resizeEvent(QResizeEvent* e) override;

private:
    void scaleImage();
    QLabel* m_picture;
    QLabel* m_name;
    QLabel* m_details;
    QPlainTextEdit* m_text;
    QImage m_image;
    QStringList m_lines;
};

// A terminal: libvterm turns what the server sends into a screen of characters with colours (so full-screen programs
// such as htop, nano and less work), and keys typed here into what the server expects. Scroll back with the wheel;
// select with the mouse; Ctrl+Shift+C copies, Ctrl+Shift+V pastes.
#pragma once

#include <QColor>
#include <QFont>
#include <QList>
#include <QPoint>
#include <QVector>
#include <QWidget>

extern "C" {
#include <vterm.h>
}

class TerminalWidget : public QWidget {
    Q_OBJECT
public:
    explicit TerminalWidget(QWidget* parent = nullptr);
    ~TerminalWidget() override;

    void feed(const QByteArray& data);            // what the server sent
    int columns() const { return m_cols; }
    int rows() const { return m_rows; }
    void setColors(const QColor& text, const QColor& background, const QColor& selection);
    QString lineText(int row) const;              // the screen's text, for tests and copying
    QString selectedText() const;
    void paste(const QString& text);

signals:
    void send(const QByteArray& data);            // keys typed, for the server
    void sizeChanged(int columns, int rows);
    void titleChanged(const QString& title);

protected:
    void paintEvent(QPaintEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    bool focusNextPrevChild(bool) override { return false; }   // Tab goes to the server, not to the next control
    bool event(QEvent* e) override;

private:
    static int onDamage(VTermRect rect, void* user);
    static int onMoveCursor(VTermPos pos, VTermPos old, int visible, void* user);
    static int onSetTermProp(VTermProp prop, VTermValue* val, void* user);
    static int onBell(void* user);
    static int onPushLine(int cols, const VTermScreenCell* cells, void* user);
    static int onPopLine(int cols, VTermScreenCell* cells, void* user);
    static void onOutput(const char* s, size_t len, void* user);

    VTermScreenCell cellAt(int line, int col) const;   // line < 0: scrollback
    QColor color(const VTermColor& c, bool fg) const;
    QPoint cellFromPos(const QPoint& p) const;           // (col, line) with line counting from the screen's top
    bool selected(int line, int col) const;
    void updateMetrics();

    VTerm* m_vt = nullptr;
    VTermScreen* m_screen = nullptr;
    int m_rows = 24, m_cols = 80;
    QFont m_font;
    int m_cw = 8, m_ch = 16, m_ascent = 12;
    VTermPos m_cursor{0, 0};
    bool m_cursorVisible = true;
    QList<QVector<VTermScreenCell>> m_scrollback;
    int m_scroll = 0;                                    // lines scrolled back
    QColor m_fg = Qt::white, m_bg = Qt::black, m_sel = QColor(80, 120, 200);
    bool m_selecting = false;
    QPoint m_selA{-1, -1}, m_selB{-1, -1};               // (col, line), line as in cellFromPos
};

#include "TerminalWidget.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QWheelEvent>

namespace {
constexpr int kScrollbackLines = 5000;
constexpr int kPad = 4;
}

TerminalWidget::TerminalWidget(QWidget* parent) : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAttribute(Qt::WA_InputMethodEnabled, false);
    setCursor(Qt::IBeamCursor);
    m_font = QFont(QStringLiteral("Cascadia Mono"));
    if (!QFontInfo(m_font).fixedPitch()) m_font = QFont(QStringLiteral("Consolas"));
    m_font.setStyleHint(QFont::Monospace);
    m_font.setPointSizeF(10);
    updateMetrics();

    m_vt = vterm_new(m_rows, m_cols);
    vterm_set_utf8(m_vt, 1);
    vterm_output_set_callback(m_vt, &TerminalWidget::onOutput, this);
    m_screen = vterm_obtain_screen(m_vt);
    static VTermScreenCallbacks cb = [] {
        VTermScreenCallbacks c{};
        c.damage = &TerminalWidget::onDamage;
        c.movecursor = &TerminalWidget::onMoveCursor;
        c.settermprop = &TerminalWidget::onSetTermProp;
        c.bell = &TerminalWidget::onBell;
        c.sb_pushline = &TerminalWidget::onPushLine;
        c.sb_popline = &TerminalWidget::onPopLine;
        return c;
    }();
    vterm_screen_set_callbacks(m_screen, &cb, this);
    vterm_screen_set_damage_merge(m_screen, VTERM_DAMAGE_SCROLL);
    vterm_screen_enable_altscreen(m_screen, 1);
    vterm_screen_reset(m_screen, 1);
}

TerminalWidget::~TerminalWidget()
{
    if (m_vt) vterm_free(m_vt);
}

void TerminalWidget::updateMetrics()
{
    const QFontMetrics fm(m_font);
    m_cw = qMax(1, fm.horizontalAdvance(QLatin1Char('M')));
    m_ch = qMax(1, fm.height());
    m_ascent = fm.ascent();
}

void TerminalWidget::setColors(const QColor& text, const QColor& background, const QColor& selection)
{
    m_fg = text;
    m_bg = background;
    m_sel = selection;
    VTermColor fg, bg;
    vterm_color_rgb(&fg, uint8_t(text.red()), uint8_t(text.green()), uint8_t(text.blue()));
    vterm_color_rgb(&bg, uint8_t(background.red()), uint8_t(background.green()), uint8_t(background.blue()));
    vterm_screen_set_default_colors(m_screen, &fg, &bg);
    update();
}

void TerminalWidget::feed(const QByteArray& data)
{
    vterm_input_write(m_vt, data.constData(), size_t(data.size()));
    vterm_screen_flush_damage(m_screen);
}

void TerminalWidget::paste(const QString& text)
{
    QString t = text;
    t.replace(QStringLiteral("\r\n"), QStringLiteral("\r"));
    t.replace(QLatin1Char('\n'), QLatin1Char('\r'));
    vterm_keyboard_start_paste(m_vt);
    for (const uint c : t.toUcs4()) vterm_keyboard_unichar(m_vt, c, VTERM_MOD_NONE);
    vterm_keyboard_end_paste(m_vt);
}

// ---------------------------------------------------------------------------------------------------------------
// libvterm's callbacks

int TerminalWidget::onDamage(VTermRect, void* user)
{
    static_cast<TerminalWidget*>(user)->update();
    return 1;
}

int TerminalWidget::onMoveCursor(VTermPos pos, VTermPos, int visible, void* user)
{
    auto* t = static_cast<TerminalWidget*>(user);
    t->m_cursor = pos;
    t->m_cursorVisible = visible;
    t->update();
    return 1;
}

int TerminalWidget::onSetTermProp(VTermProp prop, VTermValue* val, void* user)
{
    auto* t = static_cast<TerminalWidget*>(user);
    if (prop == VTERM_PROP_TITLE && val->string.str) emit t->titleChanged(QString::fromUtf8(val->string.str, int(val->string.len)));
    if (prop == VTERM_PROP_CURSORVISIBLE) t->m_cursorVisible = val->boolean;
    return 1;
}

int TerminalWidget::onBell(void* user)
{
    QApplication::beep();
    Q_UNUSED(user);
    return 1;
}

int TerminalWidget::onPushLine(int cols, const VTermScreenCell* cells, void* user)
{
    auto* t = static_cast<TerminalWidget*>(user);
    t->m_scrollback.append(QVector<VTermScreenCell>(cells, cells + cols));
    while (t->m_scrollback.size() > kScrollbackLines) t->m_scrollback.removeFirst();
    if (t->m_scroll > 0) t->m_scroll = qMin(t->m_scroll + 1, int(t->m_scrollback.size()));   // what's shown stays put
    return 1;
}

int TerminalWidget::onPopLine(int cols, VTermScreenCell* cells, void* user)
{
    auto* t = static_cast<TerminalWidget*>(user);
    if (t->m_scrollback.isEmpty()) return 0;
    const QVector<VTermScreenCell> line = t->m_scrollback.takeLast();
    for (int i = 0; i < cols; ++i) {
        if (i < line.size()) cells[i] = line.at(i);
        else {
            cells[i] = VTermScreenCell{};
            cells[i].width = 1;
        }
    }
    t->m_scroll = qMin(t->m_scroll, int(t->m_scrollback.size()));
    return 1;
}

void TerminalWidget::onOutput(const char* s, size_t len, void* user)
{
    emit static_cast<TerminalWidget*>(user)->send(QByteArray(s, qsizetype(len)));
}

// ---------------------------------------------------------------------------------------------------------------
// Drawing

VTermScreenCell TerminalWidget::cellAt(int line, int col) const
{
    VTermScreenCell c{};
    c.width = 1;
    if (line < 0) {
        const int i = int(m_scrollback.size()) + line;
        if (i >= 0 && i < m_scrollback.size() && col < m_scrollback.at(i).size()) c = m_scrollback.at(i).at(col);
        return c;
    }
    vterm_screen_get_cell(m_screen, VTermPos{line, col}, &c);
    return c;
}

QColor TerminalWidget::color(const VTermColor& c, bool fg) const
{
    if (fg && VTERM_COLOR_IS_DEFAULT_FG(&c)) return m_fg;
    if (!fg && VTERM_COLOR_IS_DEFAULT_BG(&c)) return m_bg;
    VTermColor rgb = c;
    vterm_screen_convert_color_to_rgb(m_screen, &rgb);
    return QColor(rgb.rgb.red, rgb.rgb.green, rgb.rgb.blue);
}

bool TerminalWidget::selected(int line, int col) const
{
    if (m_selA.x() < 0) return false;
    QPoint a = m_selA, b = m_selB;
    if (b.y() < a.y() || (b.y() == a.y() && b.x() < a.x())) std::swap(a, b);
    if (line < a.y() || line > b.y()) return false;
    if (line == a.y() && col < a.x()) return false;
    if (line == b.y() && col > b.x()) return false;
    return true;
}

void TerminalWidget::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.fillRect(rect(), m_bg);
    QFont bold = m_font;
    bold.setBold(true);
    for (int row = 0; row < m_rows; ++row) {
        const int line = row - m_scroll;   // < 0: scrollback
        const int y = kPad + row * m_ch;
        int col = 0;
        while (col < m_cols) {
            // A run of cells with the same look is drawn as one piece of text.
            const VTermScreenCell first = cellAt(line, col);
            const bool sel = selected(line, col);
            QColor fg = color(first.fg, true), bg = color(first.bg, false);
            if (first.attrs.reverse) std::swap(fg, bg);
            if (sel) bg = m_sel;
            QString text;
            const int start = col;
            while (col < m_cols) {
                const VTermScreenCell c = cellAt(line, col);
                if (c.attrs.bold != first.attrs.bold || c.attrs.underline != first.attrs.underline || c.attrs.reverse != first.attrs.reverse ||
                    c.attrs.italic != first.attrs.italic || selected(line, col) != sel || !vterm_color_is_equal(&c.fg, &first.fg) ||
                    !vterm_color_is_equal(&c.bg, &first.bg))
                    break;
                if (c.chars[0] == 0) text += QLatin1Char(' ');
                else
                    for (int k = 0; k < VTERM_MAX_CHARS_PER_CELL && c.chars[k]; ++k) text += QString::fromUcs4(reinterpret_cast<const char32_t*>(&c.chars[k]), 1);
                col += qMax(1, int(c.width));
            }
            const QRect r(kPad + start * m_cw, y, (col - start) * m_cw, m_ch);
            if (bg != m_bg) p.fillRect(r, bg);
            QFont f = first.attrs.bold ? bold : m_font;
            f.setItalic(first.attrs.italic);
            f.setUnderline(first.attrs.underline);
            p.setFont(f);
            p.setPen(fg);
            p.drawText(QPoint(r.left(), y + m_ascent), text);
        }
    }
    if (m_scroll == 0 && m_cursorVisible && m_cursor.row < m_rows) {
        const QRect c(kPad + m_cursor.col * m_cw, kPad + m_cursor.row * m_ch, m_cw, m_ch);
        if (hasFocus()) {
            QColor k = m_fg;
            k.setAlpha(160);
            p.fillRect(c, k);
        } else {
            p.setPen(m_fg);
            p.drawRect(c.adjusted(0, 0, -1, -1));
        }
    }
}

void TerminalWidget::resizeEvent(QResizeEvent*)
{
    const int cols = qMax(20, (width() - 2 * kPad) / m_cw);
    const int rows = qMax(5, (height() - 2 * kPad) / m_ch);
    if (cols == m_cols && rows == m_rows) return;
    m_cols = cols;
    m_rows = rows;
    vterm_set_size(m_vt, rows, cols);
    vterm_screen_flush_damage(m_screen);
    emit sizeChanged(cols, rows);
    update();
}

// ---------------------------------------------------------------------------------------------------------------
// Keys and mouse

bool TerminalWidget::event(QEvent* e)
{
    // Tab and Shift+Tab belong to the terminal (completion in the shell), not to moving between controls.
    if (e->type() == QEvent::KeyPress) {
        auto* k = static_cast<QKeyEvent*>(e);
        if (k->key() == Qt::Key_Tab || k->key() == Qt::Key_Backtab) {
            keyPressEvent(k);
            return true;
        }
    }
    if (e->type() == QEvent::ShortcutOverride) {   // keys the terminal needs win over the app's shortcuts
        auto* k = static_cast<QKeyEvent*>(e);
        const bool ctrlShift = (k->modifiers() & Qt::ControlModifier) && (k->modifiers() & Qt::ShiftModifier);
        if ((k->modifiers() & Qt::ControlModifier) && !ctrlShift && k->key() >= Qt::Key_A && k->key() <= Qt::Key_Z) {
            e->accept();
            return true;
        }
    }
    return QWidget::event(e);
}

void TerminalWidget::keyPressEvent(QKeyEvent* e)
{
    const Qt::KeyboardModifiers m = e->modifiers();
    if ((m & Qt::ControlModifier) && (m & Qt::ShiftModifier)) {
        if (e->key() == Qt::Key_C) {
            if (!selectedText().isEmpty()) QApplication::clipboard()->setText(selectedText());
            return;
        }
        if (e->key() == Qt::Key_V) {
            paste(QApplication::clipboard()->text());
            return;
        }
    }
    int mod = VTERM_MOD_NONE;
    if (m & Qt::ShiftModifier) mod |= VTERM_MOD_SHIFT;
    if (m & Qt::AltModifier) mod |= VTERM_MOD_ALT;
    if (m & Qt::ControlModifier) mod |= VTERM_MOD_CTRL;
    const VTermModifier vm = VTermModifier(mod);
    VTermKey key = VTERM_KEY_NONE;
    switch (e->key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter: key = VTERM_KEY_ENTER; break;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: key = VTERM_KEY_TAB; break;
    case Qt::Key_Backspace: key = VTERM_KEY_BACKSPACE; break;
    case Qt::Key_Escape: key = VTERM_KEY_ESCAPE; break;
    case Qt::Key_Up: key = VTERM_KEY_UP; break;
    case Qt::Key_Down: key = VTERM_KEY_DOWN; break;
    case Qt::Key_Left: key = VTERM_KEY_LEFT; break;
    case Qt::Key_Right: key = VTERM_KEY_RIGHT; break;
    case Qt::Key_Insert: key = VTERM_KEY_INS; break;
    case Qt::Key_Delete: key = VTERM_KEY_DEL; break;
    case Qt::Key_Home: key = VTERM_KEY_HOME; break;
    case Qt::Key_End: key = VTERM_KEY_END; break;
    case Qt::Key_PageUp:
        if (m & Qt::ShiftModifier) {   // Shift+Page Up scrolls back, as in most terminals
            m_scroll = qMin(int(m_scrollback.size()), m_scroll + m_rows / 2);
            update();
            return;
        }
        key = VTERM_KEY_PAGEUP;
        break;
    case Qt::Key_PageDown:
        if (m & Qt::ShiftModifier) {
            m_scroll = qMax(0, m_scroll - m_rows / 2);
            update();
            return;
        }
        key = VTERM_KEY_PAGEDOWN;
        break;
    default:
        if (e->key() >= Qt::Key_F1 && e->key() <= Qt::Key_F12) key = VTermKey(VTERM_KEY_FUNCTION(e->key() - Qt::Key_F1 + 1));
    }
    m_scroll = 0;   // typing shows the bottom again
    m_selA = m_selB = QPoint(-1, -1);
    if (key != VTERM_KEY_NONE) {
        if (key == VTERM_KEY_TAB && e->key() == Qt::Key_Backtab) vterm_keyboard_key(m_vt, key, VTermModifier(mod | VTERM_MOD_SHIFT));
        else vterm_keyboard_key(m_vt, key, vm);
        update();
        return;
    }
    if ((m & Qt::ControlModifier) && e->key() >= Qt::Key_A && e->key() <= Qt::Key_Z) {
        vterm_keyboard_unichar(m_vt, uint32_t('a' + (e->key() - Qt::Key_A)), VTermModifier(mod & ~VTERM_MOD_SHIFT));
        update();
        return;
    }
    const QString text = e->text();
    if (text.isEmpty()) return;
    for (const uint c : text.toUcs4())
        if (c >= 0x20 && c != 0x7F) vterm_keyboard_unichar(m_vt, c, VTermModifier(mod & ~VTERM_MOD_SHIFT));
    update();
}

void TerminalWidget::wheelEvent(QWheelEvent* e)
{
    const int lines = e->angleDelta().y() / 40;
    m_scroll = qBound(0, m_scroll + lines, int(m_scrollback.size()));
    update();
}

QPoint TerminalWidget::cellFromPos(const QPoint& p) const
{
    const int col = qBound(0, (p.x() - kPad) / m_cw, m_cols - 1);
    const int row = qBound(0, (p.y() - kPad) / m_ch, m_rows - 1);
    return QPoint(col, row - m_scroll);
}

void TerminalWidget::mousePressEvent(QMouseEvent* e)
{
    setFocus();
    if (e->button() != Qt::LeftButton) return;
    m_selecting = true;
    m_selA = m_selB = cellFromPos(e->position().toPoint());
    update();
}

void TerminalWidget::mouseMoveEvent(QMouseEvent* e)
{
    if (!m_selecting) return;
    m_selB = cellFromPos(e->position().toPoint());
    update();
}

void TerminalWidget::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton) return;
    m_selecting = false;
    if (m_selA == m_selB) m_selA = m_selB = QPoint(-1, -1);   // a plain click selects nothing
    update();
}

void TerminalWidget::contextMenuEvent(QContextMenuEvent* e)
{
    QMenu m(this);
    QAction* copy = m.addAction(QStringLiteral("Copy"), this, [this] { QApplication::clipboard()->setText(selectedText()); });
    copy->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+C")));
    copy->setEnabled(!selectedText().isEmpty());
    QAction* pasteAct = m.addAction(QStringLiteral("Paste"), this, [this] { paste(QApplication::clipboard()->text()); });
    pasteAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+V")));
    pasteAct->setEnabled(!QApplication::clipboard()->text().isEmpty());
    m.exec(e->globalPos());
}

QString TerminalWidget::lineText(int row) const
{
    QString s;
    for (int col = 0; col < m_cols;) {
        const VTermScreenCell c = cellAt(row, col);
        if (c.chars[0] == 0) s += QLatin1Char(' ');
        else
            for (int k = 0; k < VTERM_MAX_CHARS_PER_CELL && c.chars[k]; ++k) s += QString::fromUcs4(reinterpret_cast<const char32_t*>(&c.chars[k]), 1);
        col += qMax(1, int(c.width));
    }
    while (s.endsWith(QLatin1Char(' '))) s.chop(1);
    return s;
}

QString TerminalWidget::selectedText() const
{
    if (m_selA.x() < 0) return {};
    QPoint a = m_selA, b = m_selB;
    if (b.y() < a.y() || (b.y() == a.y() && b.x() < a.x())) std::swap(a, b);
    QStringList lines;
    for (int line = a.y(); line <= b.y(); ++line) {
        const QString full = lineText(line);
        const int from = line == a.y() ? a.x() : 0;
        const int to = line == b.y() ? b.x() + 1 : int(full.size());
        lines << full.mid(from, qMax(0, to - from));
    }
    return lines.join(QLatin1Char('\n'));
}

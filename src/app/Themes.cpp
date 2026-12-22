#include "Themes.h"

#include <QApplication>
#include <QColor>
#include <QPalette>
#include <QProxyStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <QWidget>

#include <algorithm>

namespace themes {

const Theme* find(const QString& key)
{
    for (const Theme& t : all())
        if (t.key == key) return &t;
    return nullptr;
}

QStringList groups() { return {QStringLiteral("Screening Room"), QStringLiteral("Dark Themes"), QStringLiteral("Light Themes")}; }

bool systemIsDark()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
#else
    return false;
#endif
}

const Theme& forChoice(const QString& key)
{
    if (const Theme* t = find(key)) return *t;
    return *find(systemIsDark() ? QStringLiteral("dark") : QStringLiteral("light"));
}

static bool isLight(const QString& color)
{
    const QColor c(color);
    return 0.299 * c.red() + 0.587 * c.green() + 0.114 * c.blue() > 150;
}

static QString styleSheet(const Theme& t)
{
    const QString tick = isLight(t.c("accent_text")) ? QStringLiteral(":/check.svg") : QStringLiteral(":/check_dark.svg");
    QString s = QStringLiteral(R"(
QWidget { font-family: "Segoe UI"; font-size: 10pt; }
QMainWindow, QWidget#root { background: @bg; }
QMenuBar { background: @card; padding: 0; margin: 0; spacing: 0; }
QMenuBar::item { padding: 4px 8px; margin: 0; border-radius: 0; background: transparent; }
QMenuBar::item:selected { background: @track; }
QMenu { background: @card; border: 1px solid @border; padding: 4px; }
QMenu::item { padding: 6px 28px 6px 26px; border-radius: 4px; color: @text; }
QMenu::item:selected { background: @accent; color: @accent_text; }
QMenu::item:disabled { color: @muted; }
QMenu::separator { height: 1px; background: @border; margin: 4px 8px; }
QFrame#header, QFrame#bottomBar { background: @card; border: none; }
QFrame#header { border-bottom: 1px solid @border; }
QFrame#bottomBar { border-top: 1px solid @border; }
QFrame#card { background: @card; border: 1px solid @border; border-radius: 8px; }
QFrame#card QLabel, QFrame#card QCheckBox, QFrame#card QRadioButton { background: transparent; }
QLabel#appTitle { font-size: 13pt; font-weight: 600; }
QLabel#cardTitle { color: @muted; font-size: 8.5pt; font-weight: 700; letter-spacing: 0.6px; }
QLabel#muted { color: @muted; }
QLabel#value { font-weight: 600; }
QLineEdit, QSpinBox, QDateTimeEdit, QComboBox, QKeySequenceEdit QLineEdit {
    background: @input; border: 1px solid @border; border-radius: 6px; padding: 4px 8px; }
QLineEdit:focus, QSpinBox:focus, QDateTimeEdit:focus, QComboBox:focus { border: 1px solid @accent; }
QLineEdit:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled, QDateTimeEdit:disabled, QComboBox:disabled,
QLabel:disabled, QCheckBox:disabled, QRadioButton:disabled { color: @muted; }
QComboBox:disabled { background: transparent; }
/* Check boxes inside table cells, styled like QCheckBox's (otherwise they are bare ticks). */
QTableView::indicator { width: 14px; height: 14px; border: 1px solid @muted; border-radius: 3px; background: @input; }
QTableView::indicator:checked { background: @accent; border-color: @accent; image: url(@tick); }
/* Lists open below their box: Fusion puts the chosen item over the box, a drop up for the last item. */
QComboBox { combobox-popup: 0; }
QComboBox::drop-down { border: none; width: 22px; }
QComboBox::down-arrow { image: url(@down); width: 12px; height: 12px; }
/* Date and time boxes (QDateEdit, QTimeEdit) are styled with the number boxes, arrows and buttons too. */
QSpinBox::up-arrow, QDateTimeEdit::up-arrow { image: url(@up); width: 10px; height: 10px; }
QSpinBox::down-arrow, QDateTimeEdit::down-arrow { image: url(@down); width: 10px; height: 10px; }
QSpinBox::up-arrow:disabled, QSpinBox::down-arrow:disabled, QDateTimeEdit::up-arrow:disabled, QDateTimeEdit::down-arrow:disabled,
QComboBox::down-arrow:disabled { image: none; }
QRadioButton::indicator { width: 12px; height: 12px; border: 2px solid @muted; border-radius: 8px; background: @input; }
QRadioButton::indicator:hover { border-color: @accent; }
QRadioButton::indicator:checked { width: 6px; height: 6px; border: 5px solid @accent; background: @accent_text; }
QRadioButton::indicator:disabled { border-color: @border; background: @track; }
QComboBox QAbstractItemView { background: @card; border: 1px solid @border; selection-background-color: @accent;
    selection-color: @accent_text; }
QSpinBox::up-button, QSpinBox::down-button, QDateTimeEdit::up-button, QDateTimeEdit::down-button { width: 16px; border: none; }
QPushButton, QToolButton#tool { background: @card; border: 1px solid @border; border-radius: 6px; padding: 6px 14px; }
QPushButton:hover, QToolButton#tool:hover { border-color: @accent; }
QPushButton:disabled, QToolButton#tool:disabled { color: @muted; border-color: @border; }
QToolButton#tool::menu-indicator { subcontrol-position: right center; right: 6px; }
QToolButton#tool[popupMode="1"], QToolButton#tool[popupMode="2"] { padding-right: 22px; }
QPushButton#primary { background: @accent; color: @accent_text; border: none; font-weight: 600; padding: 7px 22px; }
QPushButton#primary:hover { background: @accent_hover; }
QPushButton#primary:disabled { background: @track; color: @muted; }
QPushButton#record { background: @err_bg; color: @err; border: 1px solid @err; font-weight: 600; padding: 7px 18px; }
QPushButton#record:disabled { background: @track; color: @muted; border-color: @border; }
QToolButton#link { border: none; color: @accent; padding: 2px 0; background: transparent; }
/* The Server page's path: a box like a text box, each folder a flat button in it. */
QFrame#pathBar { background: @input; border: 1px solid @border; border-radius: 6px; }
QToolButton#crumb { border: none; border-radius: 4px; padding: 3px 6px; background: transparent; color: @text; }
QToolButton#crumb:hover, QToolButton#crumb:pressed { background: @track; }
QToolButton#crumb[current="true"] { font-weight: 600; }
QToolButton#crumb::menu-indicator { image: none; width: 0; }
QLineEdit#pathEdit { border: none; background: transparent; }
QToolButton#link:disabled { color: @muted; }
QPlainTextEdit { background: @log_bg; border: 1px solid @border; border-radius: 6px;
    font-family: "Cascadia Mono", Consolas, monospace; font-size: 9pt; padding: 4px; }
QTableView { background: @input; alternate-background-color: @log_bg; border: 1px solid @border; border-radius: 6px;
    gridline-color: @border; selection-background-color: @accent; selection-color: @accent_text; outline: none; }
QTableView::item { padding: 2px 6px; }
QHeaderView::section { background: @card; color: @muted; border: none;
    padding: 5px 6px 5px 10px; font-weight: 600; }
/* The line under the headings is the header's own, so it reaches past the last column too. */
QHeaderView { background: @card; border: none; border-bottom: 1px solid @border; }
QTableCornerButton::section { background: @card; border: none; }
QLabel#pill { border-radius: 11px; padding: 3px 12px; font-weight: 600; }
QLabel#pill[tone="ok"] { color: @ok; background: @ok_bg; }
QLabel#pill[tone="warn"] { color: @warn; background: @warn_bg; }
QLabel#pill[tone="err"] { color: @err; background: @err_bg; }
QLabel#pill[tone="idle"] { color: @muted; background: @track; }
QLabel[tone="err"] { color: @err; }
QLabel[tone="warn"] { color: @warn; }
/* The scroll area, its viewport and what scrolls in it are see-through; not its scroll bars (a plain
   "QScrollArea > QWidget > QWidget" also hit them, and they lost their look: heavy black bars, 2026-12-20). */
QScrollArea { background: transparent; border: none; }
QScrollArea > QWidget#qt_scrollarea_viewport, QScrollArea > QWidget#qt_scrollarea_viewport > QWidget { background: transparent; border: none; }
QCheckBox, QRadioButton { spacing: 8px; }
QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid @muted; border-radius: 4px; background: @input; }
QCheckBox::indicator:hover { border-color: @accent; }
QCheckBox::indicator:checked { background: @accent; border-color: @accent; image: url(@tick); }
QCheckBox::indicator:disabled { background: @track; border-color: @border; }
QCheckBox::indicator:checked:disabled { background: @muted; border-color: @muted; }
/* Sliders. The :disabled rules need the three rules above them: Fusion's own slider looks the same disabled. */
QSlider::groove:horizontal { height: 4px; background: @track; border-radius: 2px; }
QSlider::sub-page:horizontal { background: @accent; border-radius: 2px; }
QSlider::handle:horizontal { background: @text; width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; }
QSlider::sub-page:horizontal:disabled { background: @track; }
QSlider::handle:horizontal:disabled { background: @muted; }
QToolTip { background: @card; color: @text; border: 1px solid @border; padding: 4px; }
QProgressBar { background: @track; border: none; border-radius: 4px; max-height: 8px; min-height: 8px; color: transparent; }
QProgressBar::chunk { background: @accent; border-radius: 4px; }
QListView { background: @input; border: 1px solid @border; border-radius: 6px; outline: none; }
QListView::item { border-radius: 4px; padding: 3px 4px; }
/* The chosen row as in the tables (without these the text took the selection's color with no background behind it,
   which was invisible in light themes: the Server page's list, 2026-12-20). Lists with their own drawing (channels,
   sidebar) paint over this. */
QListView::item:selected { background: @accent; color: @accent_text; }
QListView::item:hover:!selected { background: @track; }
QTabWidget::pane { border: 1px solid @border; border-radius: 6px; top: -1px; background: @card; padding: 10px; }
QTabBar::tab { background: transparent; color: @muted; padding: 7px 12px; border: none; border-bottom: 2px solid transparent; }
QTabBar::tab:selected { color: @text; border-bottom: 2px solid @accent; }
QTabBar::tab:hover { color: @text; }
QTabWidget > QWidget > QWidget QLabel, QTabWidget QCheckBox { background: transparent; }
QLabel#banner { background: @warn_bg; color: @warn; border: 1px solid @warn_border; border-radius: 6px; padding: 6px 10px; }
QLabel#emptyText { color: @muted; font-size: 11pt; background: transparent; }
QListWidget#sidebar { background: @card; border: none; border-right: 1px solid @border; border-radius: 0; padding: 8px 0; }
QFrame#dropSpot { background: transparent; border: none; }
)");
    // Longest keys first, so "@accent" doesn't eat the start of "@accent_text".
    QStringList keys = t.colors.keys();
    std::sort(keys.begin(), keys.end(), [](const QString& a, const QString& b) { return a.size() > b.size(); });
    for (const QString& k : keys) s.replace(QLatin1Char('@') + k, t.colors.value(k));
    s.replace(QStringLiteral("@tick"), tick);
    const bool darkTheme = !isLight(t.c("bg"));
    s.replace(QStringLiteral("@down"), darkTheme ? QStringLiteral(":/down_light.svg") : QStringLiteral(":/down_dark.svg"));
    s.replace(QStringLiteral("@up"), darkTheme ? QStringLiteral(":/up_light.svg") : QStringLiteral(":/up_dark.svg"));
    return s;
}

namespace {
// Fusion underlines every shortcut letter (File, Edit, View...) all the time; this draws them plain.
class NoUnderlineStyle : public QProxyStyle
{
public:
    using QProxyStyle::QProxyStyle;
    int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget, QStyleHintReturn* ret) const override
    {
        if (hint == QStyle::SH_UnderlineShortcut) return 0;
        return QProxyStyle::styleHint(hint, option, widget, ret);
    }
};
}  // namespace

void installStyle()
{
    QApplication::setStyle(new NoUnderlineStyle(QStyleFactory::create(QStringLiteral("Fusion"))));
}

void apply(const Theme& t, QWidget* only)
{
    QPalette pal;
    const std::pair<QPalette::ColorRole, const char*> roles[] = {
        {QPalette::Window, "bg"},          {QPalette::Base, "input"},          {QPalette::AlternateBase, "log_bg"},
        {QPalette::Text, "text"},          {QPalette::WindowText, "text"},     {QPalette::Button, "card"},
        {QPalette::ButtonText, "text"},    {QPalette::Highlight, "accent"},    {QPalette::HighlightedText, "accent_text"},
        {QPalette::ToolTipBase, "card"},   {QPalette::ToolTipText, "text"},    {QPalette::PlaceholderText, "muted"},
        {QPalette::Mid, "border"},         {QPalette::Link, "accent"},         {QPalette::LinkVisited, "accent"},
    };
    for (const auto& [role, key] : roles) pal.setColor(role, QColor(t.c(QString::fromLatin1(key))));
    for (auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText})
        pal.setColor(QPalette::Disabled, role, QColor(t.c(QStringLiteral("muted"))));

    if (only) {
        only->setPalette(pal);
        only->setStyleSheet(styleSheet(t));
    } else {
        QApplication::setPalette(pal);
        qApp->setStyleSheet(styleSheet(t));
    }
}

}  // namespace themes

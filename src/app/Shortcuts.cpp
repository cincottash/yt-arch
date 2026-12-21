#include "Shortcuts.h"

#include "Settings.h"

#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QWidgetAction>

namespace {

QString plain(QString text)
{
    // "&Remove Channel…" -> "Remove Channel…"; "&&" stays one "&".
    text.replace(QStringLiteral("&&"), QStringLiteral("\x01"));
    text.remove(QLatin1Char('&'));
    text.replace(QStringLiteral("\x01"), QStringLiteral("&"));
    return text;
}

}  // namespace

Shortcuts::Shortcuts(Settings& s, QObject* parent) : QObject(parent), m_s(s) {}

void Shortcuts::addMenu(QMenu* menu, const QString& group, const QString& scope)
{
    for (QAction* a : menu->actions()) {
        if (a->isSeparator()) continue;
        if (QMenu* sub = a->menu()) {
            addMenu(sub, group + QStringLiteral(" ▸ ") + plain(sub->title()), scope);
            continue;
        }
        if (qobject_cast<QWidgetAction*>(a)) continue;
        const QVariant flag = a->property("command");
        if (flag.isValid() && !flag.toBool()) continue;
        if (!flag.isValid() && a->actionGroup() && a->actionGroup()->isExclusive()) continue;
        add(a, group, scope);
    }
}

Command* Shortcuts::add(QAction* a, const QString& group, const QString& scope)
{
    if (Command* known = forAction(a)) return known;
    auto c = std::make_unique<Command>();
    c->label = plain(a->text());
    const QString base = (scope.isEmpty() ? QStringLiteral("app") : scope) + QLatin1Char('/') + QString(c->label).remove(QLatin1Char('='));
    QString id = base;
    for (int n = 2; find(id); ++n) id = base + QStringLiteral(" %1").arg(n);
    c->id = id;
    c->group = group;
    c->scope = scope;
    c->order = ++m_order;
    c->action = a;
    // A page's command may have been put away already (its page hidden): its keys are kept in "keys".
    const QVariant kept = a->property("keys");
    c->defaultKeys = kept.isValid() ? kept.value<QKeySequence>() : a->shortcut();
    c->keys = c->defaultKeys;
    m_commands.push_back(std::move(c));
    return m_commands.back().get();
}

Command* Shortcuts::find(const QString& id) const
{
    for (const auto& c : m_commands)
        if (c->id == id) return c.get();
    return nullptr;
}

Command* Shortcuts::forAction(const QAction* a) const
{
    if (!a) return nullptr;
    for (const auto& c : m_commands)
        if (c->action == a) return c.get();
    return nullptr;
}

void Shortcuts::setActive(QAction* a, bool active)
{
    if (!a->property("keys").isValid()) a->setProperty("keys", QVariant::fromValue(a->shortcut()));
    a->setProperty("keysOff", !active);
    a->setShortcut(active ? a->property("keys").value<QKeySequence>() : QKeySequence());
}

void Shortcuts::apply(Command* c)
{
    QAction* a = c->action;
    if (!a) return;
    a->setProperty("keys", QVariant::fromValue(c->keys));
    a->setShortcut(a->property("keysOff").toBool() ? QKeySequence() : c->keys);
}

void Shortcuts::applySaved()
{
    for (auto& c : m_commands) c->keys = c->defaultKeys;
    for (const QString& entry : std::as_const(m_s.shortcuts)) {
        const int eq = int(entry.indexOf(QLatin1Char('=')));   // ids have none; keys may ("Ctrl+=")
        if (eq <= 0) continue;
        if (Command* c = find(entry.left(eq))) c->keys = QKeySequence::fromString(entry.mid(eq + 1), QKeySequence::PortableText);
    }
    for (auto& c : m_commands) apply(c.get());
}

QString Shortcuts::set(const QString& id, const QKeySequence& keys)
{
    Command* target = find(id);
    if (!target) return {};
    if (!keys.isEmpty()) {
        for (const auto& c : m_commands) {
            if (c.get() == target || c->keys != keys) continue;
            // Two pages' commands may share keys: only one page is shown at a time.
            const bool together = c->scope.isEmpty() || target->scope.isEmpty() || c->scope == target->scope;
            if (!together) continue;
            return tr("%1 is already used by %2 (%3). Change that one first.")
                .arg(keys.toString(QKeySequence::NativeText), QString(c->label).remove(QStringLiteral("…")), c->group);
        }
    }
    QStringList kept;
    for (const QString& entry : std::as_const(m_s.shortcuts))
        if (entry.left(int(entry.indexOf(QLatin1Char('=')))) != id) kept << entry;
    if (keys != target->defaultKeys) kept << id + QLatin1Char('=') + keys.toString(QKeySequence::PortableText);
    m_s.shortcuts = kept;
    target->keys = keys;
    apply(target);
    emit changed();
    return {};
}

void Shortcuts::resetAll()
{
    m_s.shortcuts.clear();
    reload();
}

void Shortcuts::reload()
{
    applySaved();
    emit changed();
}

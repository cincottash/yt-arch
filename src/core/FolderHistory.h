// Back and forward through the folders opened, as File Explorer: going somewhere new clears Forward; Back and
// Forward move one step along. The folder is counted only once it has opened (arrived()).
#pragma once

#include <QString>
#include <QStringList>

namespace core {

class FolderHistory {
public:
    enum class Step { Go, Back, Forward };
    // The folder shown changed from `from` to `to` (a Refresh, or the same folder again, changes nothing).
    void arrived(const QString& from, const QString& to, Step step)
    {
        if (from.isEmpty() || from == to) return;
        if (step == Step::Back) {
            if (!m_back.isEmpty()) m_back.removeLast();
            m_forward << from;
        } else if (step == Step::Forward) {
            if (!m_forward.isEmpty()) m_forward.removeLast();
            m_back << from;
        } else {
            m_back << from;
            m_forward.clear();
            while (m_back.size() > 100) m_back.removeFirst();
        }
    }
    QString backTarget() const { return m_back.isEmpty() ? QString() : m_back.last(); }
    QString forwardTarget() const { return m_forward.isEmpty() ? QString() : m_forward.last(); }
    bool canGoBack() const { return !m_back.isEmpty(); }
    bool canGoForward() const { return !m_forward.isEmpty(); }
    void clear()
    {
        m_back.clear();
        m_forward.clear();
    }

private:
    QStringList m_back, m_forward;   // newest last
};

}  // namespace core

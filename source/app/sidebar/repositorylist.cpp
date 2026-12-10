#include "repositorylist.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QCollator>

#include <algorithm>

namespace Waypoint
{

namespace
{
KConfigGroup repositoriesGroup()
{
    return KSharedConfig::openConfig()->group(QStringLiteral("Repositories"));
}

void sortByName(QStringList &paths)
{
    QCollator collator;
    collator.setNumericMode(true);
    std::sort(paths.begin(), paths.end(), [&collator](const QString &a, const QString &b) {
        return collator.compare(a.section(QLatin1Char('/'), -1), b.section(QLatin1Char('/'), -1)) < 0;
    });
}
} // namespace

RepositoryList::RepositoryList(QObject *parent)
    : QObject(parent)
{
    const KConfigGroup group = repositoriesGroup();
    m_pinned = group.readPathEntry("Pinned", QStringList());
    m_recent = group.readPathEntry("Recent", QStringList());
    m_pinned.removeDuplicates();
    m_recent.removeDuplicates();
    for (const QString &path : std::as_const(m_pinned)) {
        m_recent.removeAll(path);
    }
    while (m_recent.size() > maxRecent) {
        m_recent.removeLast();
    }
}

QStringList RepositoryList::pinned() const
{
    return m_pinned;
}

QStringList RepositoryList::recent() const
{
    return m_recent;
}

bool RepositoryList::contains(const QString &root) const
{
    return m_pinned.contains(root) || m_recent.contains(root);
}

bool RepositoryList::isPinned(const QString &root) const
{
    return m_pinned.contains(root);
}

void RepositoryList::addRecent(const QString &root)
{
    if (root.isEmpty() || m_pinned.contains(root) || (!m_recent.isEmpty() && m_recent.constFirst() == root)) {
        return;
    }
    m_recent.removeAll(root);
    m_recent.prepend(root);
    while (m_recent.size() > maxRecent) {
        m_recent.removeLast();
    }
    save();
}

void RepositoryList::pin(const QString &root)
{
    pinAll({root});
}

void RepositoryList::pinAll(const QStringList &roots)
{
    bool changed = false;
    for (const QString &root : roots) {
        if (root.isEmpty() || m_pinned.contains(root)) {
            continue;
        }
        m_recent.removeAll(root);
        m_pinned.append(root);
        changed = true;
    }
    if (changed) {
        sortByName(m_pinned);
        save();
    }
}

void RepositoryList::unpin(const QString &root)
{
    if (!m_pinned.removeAll(root)) {
        return;
    }
    m_recent.prepend(root);
    while (m_recent.size() > maxRecent) {
        m_recent.removeLast();
    }
    save();
}

void RepositoryList::remove(const QString &root)
{
    const bool removed = m_pinned.removeAll(root) + m_recent.removeAll(root) > 0;
    if (removed) {
        save();
    }
}

void RepositoryList::save()
{
    KConfigGroup group = repositoriesGroup();
    group.writePathEntry("Pinned", m_pinned);
    group.writePathEntry("Recent", m_recent);
    group.sync();
    Q_EMIT changed();
}

} // namespace Waypoint

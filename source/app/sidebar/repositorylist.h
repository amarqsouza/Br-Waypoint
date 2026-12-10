#pragma once

#include <QObject>
#include <QStringList>

namespace Waypoint
{

/**
 * The repositories of the side panel (specs.md, seção 6.1): the pinned ones
 * and the recent ones, kept in the app settings. A repository is in one list
 * or the other, never both.
 */
class RepositoryList : public QObject
{
    Q_OBJECT

public:
    static constexpr int maxRecent = 10;

    explicit RepositoryList(QObject *parent = nullptr);

    QStringList pinned() const;
    /// Most recent first.
    QStringList recent() const;
    bool contains(const QString &root) const;
    bool isPinned(const QString &root) const;

    /// A repository the user entered: first of the recent ones, unless pinned.
    void addRecent(const QString &root);
    void pin(const QString &root);
    void pinAll(const QStringList &roots);
    void unpin(const QString &root);
    void remove(const QString &root);

Q_SIGNALS:
    void changed();

private:
    void save();

    QStringList m_pinned;
    QStringList m_recent;
};

} // namespace Waypoint

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

namespace Waypoint
{

class GitRunner;

/**
 * Repositories whose own filters (git-crypt, Git LFS installed with --local)
 * the user trusts (specs.md, seção 16, item 14). Kept in the settings of the
 * app, by folder; every GitRunner of the app follows the list.
 */
class FilterTrust : public QObject
{
    Q_OBJECT

public:
    static FilterTrust *instance();

    QStringList folders() const;
    bool isTrusted(const QString &repositoryRoot) const;
    void setTrusted(const QString &repositoryRoot, bool trusted);

    /// @p runner follows the list from now on.
    void follow(GitRunner *runner);

Q_SIGNALS:
    void changed();

private:
    explicit FilterTrust(QObject *parent = nullptr);
    static QString key(const QString &repositoryRoot);

    QStringList m_folders;
};

} // namespace Waypoint

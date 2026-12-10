#pragma once

#include <QHash>
#include <QPointer>
#include <QWidget>

class QPushButton;
class QStandardItem;
class QStandardItemModel;
class QToolButton;
class QTreeView;

namespace Waypoint
{

class GitJob;
class GitRunner;
class RepositoryList;
struct RepositoryStatus;

/**
 * "Repositórios" in the side bar (specs.md, seção 6.1): pinned and recent
 * repositories, with ● when one has pending changes or commits not sent.
 *
 * That state is learned when a tab enters the repository or when the user
 * asks ("Check for Changes"); the listed repositories are never watched.
 */
class RepositoryPanel : public QWidget
{
    Q_OBJECT

public:
    enum Role {
        PathRole = Qt::UserRole + 1,
        HasChangesRole,
        MissingRole,
    };

    RepositoryPanel(RepositoryList *list, GitRunner *runner, QWidget *parent = nullptr);

    /// What a tab learned about a repository.
    void setRepositoryState(const QString &root, bool hasChanges);
    /// Reads the state of every listed repository, one at a time.
    void checkForChanges();
    bool isChecking() const;

    /// For the tests.
    QStringList shownRepositories() const;
    bool hasChangesShown(const QString &root) const;

    /// Pending changes or commits not sent.
    static bool hasChanges(const RepositoryStatus &status);

Q_SIGNALS:
    void repositoryActivated(const QString &root);
    void openInNewTabRequested(const QString &root);

private:
    void rebuild();
    QStandardItem *itemFor(const QString &root) const;
    void itemClicked(const QModelIndex &index);
    void showContextMenu(const QPoint &position);
    void findRepositories();
    void checkNext();
    void checkFinished(const QString &root, GitJob *job);

    RepositoryList *m_list;
    QPointer<GitRunner> m_runner;
    QTreeView *m_view = nullptr;
    QStandardItemModel *m_model = nullptr;
    QToolButton *m_checkButton = nullptr;
    QPushButton *m_findButton = nullptr;
    QHash<QString, bool> m_hasChanges;
    QStringList m_checkQueue;
    bool m_checking = false;
};

} // namespace Waypoint

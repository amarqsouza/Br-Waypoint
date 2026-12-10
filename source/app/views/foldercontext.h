#pragma once

#include "operations/conflicts.h"
#include "parsers/statusparser.h"
#include "repo/repocontext.h"
#include "theme/statecolors.h"

#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QUrl>

#include <optional>

namespace Waypoint
{

class GitJob;
class GitRunner;

/** How a file or folder of the view is marked (specs.md, seção 6.1). */
struct FileMark {
    FileState state = FileState::Modified;
    /// A folder that is not changed itself but holds changed files.
    bool containsChanges = false;
    /// An empty folder: Git does not version folders, so it is not sent (seção 6.3).
    bool emptyFolder = false;
};

/**
 * Git state of the folder shown in one tab: its RepoContext and, inside a
 * repository, the state of its files.
 *
 * The status is read when the tab enters a repository, when the git
 * directory or the folder change on disk, and when asked (refresh()).
 * Only the repositories open in tabs are watched (specs.md, seção 7.1).
 */
class FolderContext : public QObject
{
    Q_OBJECT

public:
    explicit FolderContext(GitRunner *runner, QObject *parent = nullptr);

    /// The folder shown by the tab. Only local folders have a Git context.
    void setFolder(const QUrl &url);
    QUrl folder() const;

    /// Detects the context again and reads the status.
    void refresh();
    /// Reads the status again, unless it was read very recently.
    void refreshStatusIfStale();
    /// Reads the status again soon, merging bursts of requests.
    void scheduleStatus();

    bool hasContext() const;
    RepoContext context() const;
    bool hasStatus() const;
    /// The last status could not be read.
    bool statusFailed() const;
    RepositoryStatus status() const;
    /// Changed files, not counting ignored ones.
    int pendingChangeCount() const;
    /// A merge or a rebase waits to be finished or canceled (seções 7.4 e 9).
    bool mergeInProgress() const;
    /// Which one: .git/MERGE_HEAD, or .git/rebase-merge (advanced mode).
    PendingOperation pendingOperation() const;
    /// The remotes were read with the last status.
    bool serversKnown() const;
    /// The repository's remotes ("origin"...), read with the status (seção 7.2.4).
    QStringList servers() const;
    /// Filters the repository defines itself, found with the last status (seção 16, item 14).
    QStringList repositoryFilters() const;
    /// They ran, because the user trusts them.
    bool filtersTrusted() const;

    /// The mark of a path shown in the view, or nothing.
    std::optional<FileMark> markFor(const QString &localPath, bool isDirectory) const;
    /// Path relative to the repository root ("" for the root itself), or a null string outside it.
    QString relativePathOf(const QString &localPath) const;

    /// Maps a status entry to the state shown in the view.
    static FileState stateFor(const StatusEntry &entry);

Q_SIGNALS:
    void contextChanged();
    void statusChanged();

private:
    void detect();
    void contextDetected(quint64 generation, const RepoContext &context);
    void startStatus();
    void statusFinished(const QString &root, GitJob *job);
    void rebuildMarks();
    void watchGitDir();
    QString canonicalFor(const QString &localPath) const;

    QPointer<GitRunner> m_runner;
    QUrl m_folder;
    QString m_folderPath;
    QString m_folderCanonical;

    quint64 m_generation = 0;
    bool m_hasContext = false;
    RepoContext m_context;

    bool m_forceStatus = false;
    bool m_hasStatus = false;
    bool m_statusFailed = false;
    bool m_statusRunning = false;
    bool m_statusPending = false;
    PendingOperation m_pending = PendingOperation::None;
    bool m_serversKnown = false;
    QStringList m_servers;
    QStringList m_repositoryFilters;
    bool m_filtersTrusted = false;
    RepositoryStatus m_status;
    QElapsedTimer m_statusAge;
    QTimer m_statusTimer;

    QFileSystemWatcher m_watcher;
    QString m_watchedGitDir;

    QHash<QString, FileState> m_states;
    QSet<QString> m_newDirs;
    QSet<QString> m_ignoredDirs;
    QSet<QString> m_changedDirs;
    mutable QHash<QString, bool> m_emptyFolders;
};

} // namespace Waypoint

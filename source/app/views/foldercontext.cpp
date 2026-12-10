#include "foldercontext.h"

#include "operations/repositorysetup.h"
#include "operations/statusoperation.h"
#include "runner/gitrunner.h"

#include <QDir>
#include <QFileInfo>

namespace Waypoint
{

namespace
{
/// Bursts of changes on disk (a build, a checkout) become one status.
constexpr int statusDelayMs = 400;
/// Switching tabs or windows re-reads a status older than this.
constexpr qint64 staleAfterMs = 2000;
} // namespace

FolderContext::FolderContext(GitRunner *runner, QObject *parent)
    : QObject(parent)
    , m_runner(runner)
{
    m_statusTimer.setSingleShot(true);
    m_statusTimer.setInterval(statusDelayMs);
    connect(&m_statusTimer, &QTimer::timeout, this, &FolderContext::startStatus);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &FolderContext::scheduleStatus);
}

void FolderContext::setFolder(const QUrl &url)
{
    m_folder = url;
    m_folderPath = url.isLocalFile() ? QDir::cleanPath(url.toLocalFile()) : QString();
    m_folderCanonical = m_folderPath.isEmpty() ? QString() : QFileInfo(m_folderPath).canonicalFilePath();
    ++m_generation;
    detect();
}

QUrl FolderContext::folder() const
{
    return m_folder;
}

void FolderContext::refresh()
{
    m_forceStatus = true;
    ++m_generation;
    detect();
}

void FolderContext::refreshStatusIfStale()
{
    if (m_context.isRepository() && (!m_hasStatus || !m_statusAge.isValid() || m_statusAge.elapsed() > staleAfterMs)) {
        scheduleStatus();
    }
}

void FolderContext::scheduleStatus()
{
    if (m_context.isRepository()) {
        m_statusTimer.start();
    }
}

bool FolderContext::hasContext() const
{
    return m_hasContext;
}

RepoContext FolderContext::context() const
{
    return m_context;
}

bool FolderContext::hasStatus() const
{
    return m_hasStatus;
}

bool FolderContext::statusFailed() const
{
    return m_statusFailed;
}

RepositoryStatus FolderContext::status() const
{
    return m_status;
}

int FolderContext::pendingChangeCount() const
{
    int count = 0;
    for (const StatusEntry &entry : m_status.entries) {
        if (!entry.isIgnored()) {
            ++count;
        }
    }
    return count;
}

bool FolderContext::mergeInProgress() const
{
    return m_pending != PendingOperation::None;
}

PendingOperation FolderContext::pendingOperation() const
{
    return m_pending;
}

bool FolderContext::serversKnown() const
{
    return m_serversKnown;
}

QStringList FolderContext::servers() const
{
    return m_servers;
}

QStringList FolderContext::repositoryFilters() const
{
    return m_repositoryFilters;
}

bool FolderContext::filtersTrusted() const
{
    return m_filtersTrusted;
}

void FolderContext::detect()
{
    if (m_folderPath.isEmpty() || !m_runner) {
        // Not a local folder: a plain file browser here.
        RepoContext outside;
        outside.kind = RepoContext::Kind::Outside;
        contextDetected(m_generation, outside);
        return;
    }
    const quint64 generation = m_generation;
    RepoContextJob *job = RepoContextJob::detect(m_runner, m_folderPath, this);
    connect(job, &RepoContextJob::finished, this, [this, generation](const RepoContext &context) {
        contextDetected(generation, context);
    });
}

void FolderContext::contextDetected(quint64 generation, const RepoContext &context)
{
    if (generation != m_generation) {
        return; // the tab has moved on since
    }
    const bool sameRepository = m_hasStatus && context.isRepository() && m_context.isRepository() && context.root == m_context.root;
    const bool force = m_forceStatus;
    m_forceStatus = false;
    m_context = context;
    m_hasContext = true;
    watchGitDir();

    if (!context.isRepository()) {
        m_statusTimer.stop();
        m_pending = PendingOperation::None;
        m_serversKnown = false;
        m_servers.clear();
        m_repositoryFilters.clear();
        m_filtersTrusted = false;
        m_hasStatus = false;
        m_statusFailed = false;
        m_status = RepositoryStatus();
        rebuildMarks();
        Q_EMIT contextChanged();
        Q_EMIT statusChanged();
        return;
    }

    Q_EMIT contextChanged();
    if (sameRepository && !force) {
        // Moving inside the same repository: the marks still hold.
        Q_EMIT statusChanged();
        refreshStatusIfStale();
        return;
    }
    if (!sameRepository) {
        m_serversKnown = false;
        m_servers.clear();
        m_repositoryFilters.clear();
        m_filtersTrusted = false;
        m_hasStatus = false;
        m_statusFailed = false;
        m_status = RepositoryStatus();
        rebuildMarks();
        Q_EMIT statusChanged();
    }
    startStatus();
}

void FolderContext::startStatus()
{
    if (!m_runner || !m_context.isRepository()) {
        return;
    }
    if (m_statusRunning) {
        m_statusPending = true;
        return;
    }
    m_statusTimer.stop();
    m_statusRunning = true;
    const QString root = m_context.root;
    // The remotes come along: "Conectar a um servidor" when there is none (seção 7.2.4).
    GitJob *job = m_runner->run(root, {StatusOperation::command(), RemoteOperations::list()});
    connect(job, &GitJob::finished, this, [this, root](GitJob *finished) {
        statusFinished(root, finished);
    });
}

void FolderContext::statusFinished(const QString &root, GitJob *job)
{
    m_statusRunning = false;
    if (m_context.isRepository() && m_context.root == root) {
        const QList<GitResult> results = job->results();
        const RepositoryStatus status = StatusOperation::parse(results.value(0));
        m_statusFailed = !status.valid;
        if (status.valid) {
            m_status = status;
            m_hasStatus = true;
        }
        m_repositoryFilters = job->repositoryFilters();
        m_filtersTrusted = job->filtersTrusted();
        m_serversKnown = results.size() > 1 && results.at(1).ok;
        m_servers = m_serversKnown ? RemoteOperations::parseList(results.at(1)) : QStringList();
        m_pending = Waypoint::pendingOperation(m_context.gitDir);
        m_statusAge.start();
        rebuildMarks();
        Q_EMIT statusChanged();
    }
    if (m_statusPending) {
        m_statusPending = false;
        scheduleStatus();
    }
}

void FolderContext::watchGitDir()
{
    // Only the repository of this tab is watched: one inotify watch, on the
    // git directory, where index and HEAD change (specs.md, seção 7.1).
    const QString gitDir = m_context.isRepository() ? m_context.gitDir : QString();
    if (gitDir == m_watchedGitDir) {
        return;
    }
    if (!m_watchedGitDir.isEmpty()) {
        m_watcher.removePath(m_watchedGitDir);
    }
    m_watchedGitDir = gitDir;
    if (!gitDir.isEmpty() && QFileInfo(gitDir).isDir()) {
        m_watcher.addPath(gitDir);
    }
}

FileState FolderContext::stateFor(const StatusEntry &entry)
{
    switch (entry.kind) {
    case StatusEntry::Kind::Unmerged:
        return FileState::Conflicted;
    case StatusEntry::Kind::Untracked:
        return FileState::New;
    case StatusEntry::Kind::Ignored:
        return FileState::Ignored;
    case StatusEntry::Kind::Renamed:
    case StatusEntry::Kind::Copied:
        // At its new path, a moved file is new to this folder.
        return FileState::New;
    case StatusEntry::Kind::Ordinary:
        break;
    }
    if (entry.isDeleted()) {
        return FileState::Removed;
    }
    if (entry.index == 'A') {
        return FileState::New;
    }
    return FileState::Modified;
}

void FolderContext::rebuildMarks()
{
    m_states.clear();
    m_newDirs.clear();
    m_ignoredDirs.clear();
    m_changedDirs.clear();
    m_emptyFolders.clear();
    if (!m_hasStatus || !m_context.isRepository()) {
        return;
    }

    const QString &root = m_context.root;
    for (const StatusEntry &entry : std::as_const(m_status.entries)) {
        QString relative = entry.path;
        const bool isDirectory = relative.endsWith(QLatin1Char('/'));
        if (isDirectory) {
            relative.chop(1);
        }
        const QString path = root + QLatin1Char('/') + relative;
        m_states.insert(path, stateFor(entry));
        if (isDirectory && entry.isUntracked()) {
            m_newDirs.insert(path);
        } else if (isDirectory && entry.isIgnored()) {
            m_ignoredDirs.insert(path);
        }

        if (entry.isIgnored()) {
            continue;
        }
        // Every folder above a change "contains changes".
        QString parent = path;
        while (true) {
            const qsizetype slash = parent.lastIndexOf(QLatin1Char('/'));
            if (slash <= root.size()) {
                break;
            }
            parent.truncate(slash);
            if (m_changedDirs.contains(parent)) {
                break;
            }
            m_changedDirs.insert(parent);
        }
    }
}

QString FolderContext::canonicalFor(const QString &localPath) const
{
    // git reports canonical paths; the view may have reached the folder
    // through a symbolic link. Items of the view are under the folder.
    const QString clean = QDir::cleanPath(localPath);
    if (!m_folderPath.isEmpty() && !m_folderCanonical.isEmpty() && m_folderPath != QLatin1String("/")) {
        if (clean == m_folderPath) {
            return m_folderCanonical;
        }
        if (clean.startsWith(m_folderPath + QLatin1Char('/'))) {
            return m_folderCanonical + clean.mid(m_folderPath.size());
        }
    }
    return QFileInfo(clean).canonicalFilePath();
}

std::optional<FileMark> FolderContext::markFor(const QString &localPath, bool isDirectory) const
{
    if (!m_hasStatus || !m_context.isRepository() || localPath.isEmpty()) {
        return std::nullopt;
    }
    const QString path = canonicalFor(localPath);
    const QString &root = m_context.root;
    if (path.isEmpty() || !path.startsWith(root + QLatin1Char('/'))) {
        return std::nullopt;
    }

    const auto it = m_states.constFind(path);
    if (it != m_states.cend()) {
        return FileMark{it.value(), false, false};
    }

    // Inside a folder that is untracked or ignored as a whole.
    QString parent = path;
    while (true) {
        const qsizetype slash = parent.lastIndexOf(QLatin1Char('/'));
        if (slash <= root.size()) {
            break;
        }
        parent.truncate(slash);
        if (m_ignoredDirs.contains(parent)) {
            return FileMark{FileState::Ignored, false, false};
        }
        if (m_newDirs.contains(parent)) {
            return FileMark{FileState::New, false, false};
        }
    }

    if (isDirectory && m_changedDirs.contains(path)) {
        return FileMark{FileState::Modified, true, false};
    }
    if (isDirectory) {
        // Git keeps files only: an empty folder is not sent (seção 6.3). Cached until the next status.
        auto cached = m_emptyFolders.constFind(path);
        if (cached == m_emptyFolders.cend()) {
            const bool empty = QDir(path).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
            cached = m_emptyFolders.insert(path, empty);
        }
        if (cached.value()) {
            return FileMark{FileState::Ignored, false, true};
        }
    }
    return std::nullopt;
}

QString FolderContext::relativePathOf(const QString &localPath) const
{
    if (!m_context.isRepository() || localPath.isEmpty()) {
        return QString();
    }
    const QString path = canonicalFor(localPath);
    const QString &root = m_context.root;
    if (path == root) {
        return QStringLiteral("");
    }
    if (!path.startsWith(root + QLatin1Char('/'))) {
        return QString();
    }
    return path.mid(root.size() + 1);
}

} // namespace Waypoint

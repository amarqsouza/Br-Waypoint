#pragma once

#include <QMetaType>
#include <QObject>
#include <QPointer>
#include <QString>

namespace Waypoint
{

class GitJob;
class GitRunner;
struct GitResult;

/** Where a folder stands in relation to Git (specs.md, seções 5.2 e 7.1). */
struct RepoContext {
    enum class Kind {
        /// Not in a repository: the app is a plain file browser here.
        Outside,
        /// In the work tree of a repository: Git functions are on.
        WorkTree,
        /// A bare repository: cannot be browsed as a work tree.
        Bare,
        /// Inside the .git folder of a repository.
        InsideGitDir,
        /// Git refuses the repository because another user owns it.
        DubiousOwnership,
        /// The git program could not be started.
        GitMissing,
        /// Anything else; errorDetail has git's message.
        Error,
    };

    Kind kind = Kind::Error;
    /// The folder that was examined.
    QString folder;
    /// Root of the work tree (WorkTree only). The innermost repository always wins.
    QString root;
    /// The repository's git directory (WorkTree only).
    QString gitDir;
    /// A linked worktree: `.git` is a file pointing into another repository's worktrees/.
    bool linkedWorktree = false;
    /// The repository is a submodule of superproject.
    bool submodule = false;
    /// The repository is inside another one (a submodule or not).
    bool nested = false;
    /// Root of the enclosing repository, when nested.
    QString superproject;
    /// The folder is ignored by the repository (.gitignore): no commit actions.
    bool folderIgnored = false;
    /// For DubiousOwnership: the path git reports, for safe.directory.
    QString dubiousPath;
    /// Git's own message, for "Detalhes".
    QString errorDetail;

    bool isRepository() const
    {
        return kind == Kind::WorkTree;
    }
};

/**
 * Finds the RepoContext of a folder with a few automatic `git rev-parse`
 * and `git check-ignore` commands. None of them runs a program of the
 * repository (P9). Deleted by itself after finished().
 */
class RepoContextJob : public QObject
{
    Q_OBJECT

public:
    static RepoContextJob *detect(GitRunner *runner, const QString &folder, QObject *parent = nullptr);

    RepoContext context() const;

Q_SIGNALS:
    void finished(const Waypoint::RepoContext &context);

private:
    RepoContextJob(GitRunner *runner, const QString &folder, QObject *parent);

    void start();
    void probeFinished(GitJob *job);
    void readGitFile();
    void superprojectFinished(GitJob *job);
    void parentFinished(GitJob *job);
    void checkIgnored();
    void ignoredFinished(GitJob *job);
    void finish();

    QPointer<GitRunner> m_runner;
    RepoContext m_context;
};

/// Parses the first command of the detection, for the tests.
RepoContext parseRepoProbe(const QString &folder, const GitResult &result);

} // namespace Waypoint

Q_DECLARE_METATYPE(Waypoint::RepoContext)

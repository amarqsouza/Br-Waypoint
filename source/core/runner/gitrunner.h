#pragma once

#include "gitcommand.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QProcess>
#include <QString>

namespace Waypoint
{

class GitRunner;

/**
 * A sequence of git commands run one after the other in one repository. It
 * stops at the first command that fails. Created by GitRunner::run(); it
 * starts on the next turn of the event loop, so signals can be connected
 * right after run() returns. Deleted by itself after finished().
 */
class GitJob : public QObject
{
    Q_OBJECT

public:
    ~GitJob() override;

    QString repositoryRoot() const;
    QList<GitCommand> commands() const;
    /// One result per command that ran, in order. A job declined in "Ver
    /// comando" has one result, canceled and not started.
    QList<GitResult> results() const;
    GitResult lastResult() const;
    bool succeeded() const;
    bool isCanceled() const;
    /// The user gave up in "Ver comando": nothing ran. Also counts as canceled.
    bool wasDeclined() const;
    bool isFinished() const;
    bool writes() const;
    /// Some command of the job stops at "Ver comando" (P7).
    bool needsReview() const;
    /**
     * The filters the repository defines itself (scope local or worktree),
     * as found before an automatic command that reads file contents (P9).
     * Empty when the job had no such command.
     */
    QStringList repositoryFilters() const;
    /// Those filters ran, because the user trusts them for this repository (seção 16, item 14).
    bool filtersTrusted() const;

public Q_SLOTS:
    /**
     * Stops the job: the running git process is terminated and the remaining
     * commands do not run. Safe for push, since the server never applies half a push.
     */
    void cancel();

Q_SIGNALS:
    void started();
    /// From git's progress output, such as "Receiving objects:  45%".
    void progress(int percent, const QString &phase);
    /// Every git process that ran, including internal ones (P7: the command log shows everything).
    void commandFinished(const Waypoint::GitCommand &command, const Waypoint::GitResult &result);
    void finished(Waypoint::GitJob *job);

private:
    friend class GitRunner;

    GitJob(GitRunner *runner, const QString &repositoryRoot, const QList<GitCommand> &commands);

    void start();
    void startNext();
    void launch(const GitCommand &command, bool internal);
    void processFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void processErrorOccurred(QProcess::ProcessError error);
    void readStandardError();
    void filterQueryFinished(const GitResult &result);
    void finish();
    QStringList argumentsFor(const GitCommand &command) const;

    GitRunner *m_runner;
    QString m_root;
    QList<GitCommand> m_commands;
    QList<GitResult> m_results;
    qsizetype m_next = 0;

    QPointer<QProcess> m_process;
    GitCommand m_current;
    bool m_currentInternal = false;
    QByteArray m_standardError;
    QByteArray m_progressBuffer;

    bool m_filtersKnown = false;
    bool m_filtersTrusted = false;
    QStringList m_filterOptions;
    QStringList m_repositoryFilters;

    bool m_started = false;
    bool m_reviewing = false;
    bool m_declined = false;
    bool m_canceled = false;
    bool m_finished = false;
    bool m_failed = false;
};

/**
 * Runs the system git asynchronously (specs.md, seção 5.2). Every command
 * runs as `git -C <repository root> ...`, with the environment of
 * gitEnvironment(). Writing jobs are queued per repository: at most one runs
 * at a time in each repository. Reading jobs start at once.
 */
class GitRunner : public QObject
{
    Q_OBJECT

public:
    explicit GitRunner(QObject *parent = nullptr);
    ~GitRunner() override;

    /// "git" by default; tests point it to a stand-in.
    void setGitProgram(const QString &program);
    QString gitProgram() const;

    /// An empty @p repositoryRoot runs without -C (e.g. `git --version`).
    GitJob *run(const QString &repositoryRoot, const QList<GitCommand> &commands);
    GitJob *run(const QString &repositoryRoot, const GitCommand &command);

    /// Writing jobs waiting or running in the repository of @p repositoryRoot.
    int writeJobCount(const QString &repositoryRoot) const;

    /**
     * Repositories whose own filters the user trusts (seção 16, item 14):
     * their automatic commands run the filters instead of neutralizing them.
     * Everything else of P9 (core.fsmonitor, submodules) stays.
     */
    void setTrustedFilterRoots(const QStringList &roots);
    bool filtersTrusted(const QString &repositoryRoot) const;

Q_SIGNALS:
    /// Every git process that ran, for the command log (P7).
    void commandFinished(const QString &repositoryRoot, const Waypoint::GitCommand &command, const Waypoint::GitResult &result);

private:
    void jobFinished(GitJob *job);
    static QString queueKey(const QString &repositoryRoot);

    QString m_gitProgram;
    QHash<QString, QList<GitJob *>> m_writeQueues;
    QSet<QString> m_trustedFilterRoots;
};

} // namespace Waypoint

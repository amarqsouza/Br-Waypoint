#pragma once

#include "operations/gitfailure.h"

#include <QMetaType>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

namespace Waypoint
{

class GitJob;
class GitRunner;

struct ReceiveResult {
    enum class Outcome {
        /// The server's commits are here now.
        Received,
        AlreadyUpToDate,
        /// The server has no counterpart of this branch yet.
        NothingOnServer,
        /// HEAD detached: receiving into no branch is off.
        NoBranch,
        NoServer,
        /// The server's repository was created with files of its own: joining needs the user's yes.
        UnrelatedHistories,
        /// The merge stopped with conflicts: the conflicts screen takes over (seção 7.4).
        Conflicts,
        /// Changes not recorded yet are in the way: record them first (seção 7.4).
        LocalChangesInTheWay,
        /// Untracked files would be overwritten (seção 9).
        UntrackedInTheWay,
        Failed,
        Canceled,
    };

    Outcome outcome = Outcome::Failed;
    GitFailure failure = GitFailure::None;
    QString remote;
    QString remoteUrl; ///< credentials masked
    QString branch;
    /// Commits that came from the server.
    int received = 0;
    /// For LocalChangesInTheWay and UntrackedInTheWay: the files git named.
    QStringList files;
    QString details;
};

/**
 * "Receber" (specs.md, seção 7.4): `git fetch`, then, when the server has
 * news, `git merge --no-edit`. Merge is the strategy; rebase is for the
 * advanced mode. A branch without upstream receives from the branch of the
 * same name on the server, and gets it as upstream.
 */
class ReceiveFlow : public QObject
{
    Q_OBJECT

public:
    /// How the server's commits come in (seção 7.4): rebase only in the advanced mode.
    enum class Strategy {
        Merge,
        Rebase,
    };

    ReceiveFlow(GitRunner *runner, const QString &repositoryRoot, QObject *parent = nullptr);

    /// @p joinUnrelated: the user agreed to join histories with nothing in common.
    void start(bool joinUnrelated = false, Strategy strategy = Strategy::Merge);
    void cancel();
    bool isBusy() const;

    static QStringList mergeArguments(const QString &trackingRef, bool joinUnrelated);
    /// `git rebase <tracking>`; the repository's own autostash setting is turned off.
    static QStringList rebaseArguments(const QString &trackingRef);
    /// Files listed by git after "would be overwritten by merge:".
    static QStringList filesInTheWay(const QByteArray &output);

Q_SIGNALS:
    void progress(int percent, const QString &phase);
    void finished(const Waypoint::ReceiveResult &result);

private:
    GitJob *run(const QList<GitCommand> &commands);
    void basicsFinished(GitJob *job);
    void upstreamFinished(GitJob *job);
    void urlFinished(GitJob *job);
    void fetchFinished(GitJob *job);
    void trackingFinished(GitJob *job);
    void countsFinished(GitJob *job);
    void mergeBaseFinished(GitJob *job);
    void merge();
    void mergeFinished(GitJob *job);
    void upstreamSet(GitJob *job);
    void finishWith(ReceiveResult::Outcome outcome, const GitResult &cause);
    void finishWith(ReceiveResult::Outcome outcome);

    QPointer<GitRunner> m_runner;
    QString m_root;
    QPointer<GitJob> m_job;
    bool m_busy = false;
    bool m_canceled = false;
    bool m_joinUnrelated = false;
    Strategy m_strategy = Strategy::Merge;
    bool m_unborn = false;
    bool m_setUpstream = false;
    QStringList m_remotes;
    QString m_remoteRef;
    QString m_trackingRef;
    ReceiveResult m_result;
};

} // namespace Waypoint

Q_DECLARE_METATYPE(Waypoint::ReceiveResult)

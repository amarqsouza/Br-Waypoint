#pragma once

#include "operations/filechecks.h"
#include "operations/gitfailure.h"
#include "parsers/pushparser.h"

#include <QHash>
#include <QList>
#include <QMetaType>
#include <QObject>
#include <QPointer>
#include <QString>

namespace Waypoint
{

class GitJob;
class GitRunner;

/** Where "Enviar" sends to. */
struct SendTarget {
    QString branch; ///< local branch, e.g. "main"
    QString remote; ///< e.g. "origin"
    QString remoteRef; ///< e.g. "refs/heads/main"
    QString remoteUrl; ///< for display, credentials masked (specs.md, seção 7.2.3)
    /// The branch has no counterpart on the server yet: `git push -u`, showing the destination first (seção 9).
    bool setsUpstream = false;
    bool newBranchOnServer = false;
    int commitsToSend = 0;
};

/** A file in a commit about to be sent that deserves a look (seção 7.3). */
struct SendWarning {
    QString path;
    qint64 size = 0;
    bool secretName = false;

    bool isLarge() const
    {
        return size >= FileChecks::largeFileBytes;
    }
    bool isRefused() const
    {
        return size >= FileChecks::refusedFileBytes;
    }
};

struct SendResult {
    enum class Outcome {
        Sent,
        NothingToSend,
        /// HEAD detached: sending is off until the user is back on a branch (seção 9).
        NoBranch,
        NoCommits,
        /// The repository has no server yet (seção 9: "Conectar a um servidor").
        NoServer,
        /// The server has commits that are not here yet.
        BehindServer,
        /// The server's repository was created with files of its own.
        UnrelatedHistories,
        /// Protected branch, hook...: the server's message goes to "Detalhes".
        ServerRejected,
        LargeFileRefused,
        /// failure tells why: authentication, network, repository not found...
        Failed,
        Canceled,
    };

    Outcome outcome = Outcome::Failed;
    GitFailure failure = GitFailure::None;
    SendTarget target;
    PushResult push;
    /// git's own output, for "Detalhes".
    QString details;
    QString serverMessage;
    QString refusedFile;
};

/**
 * Step 2 of "Enviar" (specs.md, seção 7.3): prepare() finds the destination,
 * fetches, compares with the server and looks at what is about to be sent;
 * then send() runs `git push --porcelain --progress`. Each step is a short,
 * documented git command; cancel() is always safe.
 */
class SendFlow : public QObject
{
    Q_OBJECT

public:
    SendFlow(GitRunner *runner, const QString &repositoryRoot, QObject *parent = nullptr);

    void prepare();
    /// Only after prepared().
    void send();
    void cancel();

    bool isBusy() const;
    SendTarget target() const;

    /// The commands, for "Ver comando" (seção 7.9).
    static QStringList fetchArguments(const QString &remote);
    static QStringList pushArguments(const SendTarget &target);

Q_SIGNALS:
    void progress(int percent, const QString &phase);
    /// Ready to send: confirm the destination and the warnings, then call send().
    void prepared(const Waypoint::SendTarget &target, const QList<Waypoint::SendWarning> &warnings);
    void finished(const Waypoint::SendResult &result);

private:
    GitJob *run(const QList<GitCommand> &commands);
    void basicsFinished(GitJob *job);
    void upstreamFinished(GitJob *job);
    void urlFinished(GitJob *job);
    void fetchFinished(GitJob *job);
    void trackingFinished(GitJob *job);
    void countsFinished(GitJob *job);
    void mergeBaseFinished(GitJob *job);
    void newBranchCountFinished(GitJob *job);
    void scanHistory();
    void objectsListed(GitJob *job);
    void sizesRead(GitJob *job);
    void pushFinished(GitJob *job);
    void finishWith(SendResult::Outcome outcome, const GitResult &cause = GitResult());
    QString trackingRef() const;

    QPointer<GitRunner> m_runner;
    QString m_root;
    QPointer<GitJob> m_job;
    bool m_busy = false;
    bool m_canceled = false;

    SendTarget m_target;
    QStringList m_remotes;
    QHash<QByteArray, QString> m_objectPaths;
};

} // namespace Waypoint

Q_DECLARE_METATYPE(Waypoint::SendTarget)
Q_DECLARE_METATYPE(Waypoint::SendResult)

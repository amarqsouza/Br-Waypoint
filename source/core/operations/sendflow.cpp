#include "sendflow.h"

#include "runner/gitrunner.h"

#include <QMap>

namespace Waypoint
{

namespace
{
QString firstLine(const QByteArray &output)
{
    const qsizetype newline = output.indexOf('\n');
    return QString::fromUtf8(newline >= 0 ? output.left(newline) : output).trimmed();
}

QString combinedOutput(const GitResult &result)
{
    QString text = QString::fromUtf8(result.standardError).trimmed();
    const QString out = QString::fromUtf8(result.standardOutput).trimmed();
    if (!out.isEmpty()) {
        text += (text.isEmpty() ? QString() : QStringLiteral("\n")) + out;
    }
    return maskCredentials(text);
}
} // namespace

SendFlow::SendFlow(GitRunner *runner, const QString &repositoryRoot, QObject *parent)
    : QObject(parent)
    , m_runner(runner)
    , m_root(repositoryRoot)
{
}

bool SendFlow::isBusy() const
{
    return m_busy;
}

SendTarget SendFlow::target() const
{
    return m_target;
}

QStringList SendFlow::fetchArguments(const QString &remote)
{
    return {QStringLiteral("fetch"), QStringLiteral("--progress"), QStringLiteral("--"), remote};
}

QStringList SendFlow::pushArguments(const SendTarget &target)
{
    QStringList arguments{QStringLiteral("push"), QStringLiteral("--porcelain"), QStringLiteral("--progress")};
    if (target.setsUpstream) {
        arguments << QStringLiteral("-u");
    }
    // The remote's name, never its URL: no credential can show up in the
    // arguments (specs.md, P3).
    arguments << QStringLiteral("--") << target.remote << QStringLiteral("refs/heads/%1:%2").arg(target.branch, target.remoteRef);
    return arguments;
}

GitJob *SendFlow::run(const QList<GitCommand> &commands)
{
    GitJob *job = m_runner->run(m_root, commands);
    m_job = job;
    connect(job, &GitJob::progress, this, &SendFlow::progress);
    return job;
}

void SendFlow::cancel()
{
    if (!m_busy) {
        return;
    }
    m_canceled = true;
    if (m_job) {
        m_job->cancel();
    } else {
        finishWith(SendResult::Outcome::Canceled);
    }
}

QString SendFlow::trackingRef() const
{
    QString branchOnServer = m_target.remoteRef;
    if (branchOnServer.startsWith(QLatin1String("refs/heads/"))) {
        branchOnServer = branchOnServer.mid(11);
    }
    return QStringLiteral("refs/remotes/%1/%2").arg(m_target.remote, branchOnServer);
}

void SendFlow::finishWith(SendResult::Outcome outcome, const GitResult &cause)
{
    SendResult result;
    // Canceled by the user, also in "Ver comando" (P7).
    result.outcome = m_canceled || cause.canceled ? SendResult::Outcome::Canceled : outcome;
    result.target = m_target;
    if (outcome == SendResult::Outcome::Failed) {
        result.failure = classifyFailure(cause);
    }
    result.details = combinedOutput(cause);
    result.serverMessage = serverMessage(cause.standardError);
    m_busy = false;
    m_job = nullptr;
    Q_EMIT finished(result);
}

// ---------------------------------------------------------------- prepare

void SendFlow::prepare()
{
    if (m_busy || !m_runner) {
        return;
    }
    m_busy = true;
    m_canceled = false;
    m_target = SendTarget();

    GitJob *job = run({
        GitCommand::automatic({QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("-q"), QStringLiteral("HEAD")}).accepting({0, 1}),
        GitCommand::automatic({QStringLiteral("symbolic-ref"), QStringLiteral("-q"), QStringLiteral("--short"), QStringLiteral("HEAD")}).accepting({0, 1}),
        GitCommand::automatic({QStringLiteral("remote")}),
    });
    connect(job, &GitJob::finished, this, &SendFlow::basicsFinished);
}

void SendFlow::basicsFinished(GitJob *job)
{
    const QList<GitResult> results = job->results();
    if (m_canceled || !job->succeeded() || results.size() != 3) {
        finishWith(SendResult::Outcome::Failed, job->lastResult());
        return;
    }
    if (results.at(0).exitCode != 0) {
        finishWith(SendResult::Outcome::NoCommits);
        return;
    }
    if (results.at(1).exitCode != 0) {
        finishWith(SendResult::Outcome::NoBranch);
        return;
    }
    m_target.branch = firstLine(results.at(1).standardOutput);
    m_remotes.clear();
    for (const QByteArray &line : results.at(2).standardOutput.split('\n')) {
        if (!line.trimmed().isEmpty()) {
            m_remotes << QString::fromUtf8(line.trimmed());
        }
    }
    if (m_remotes.isEmpty()) {
        finishWith(SendResult::Outcome::NoServer);
        return;
    }

    GitJob *next = run({GitCommand::automatic({QStringLiteral("for-each-ref"),
                                               QStringLiteral("--format=%(upstream:remotename)%00%(upstream:remoteref)"),
                                               QStringLiteral("refs/heads/%1").arg(m_target.branch)})});
    connect(next, &GitJob::finished, this, &SendFlow::upstreamFinished);
}

void SendFlow::upstreamFinished(GitJob *job)
{
    if (m_canceled || !job->succeeded()) {
        finishWith(SendResult::Outcome::Failed, job->lastResult());
        return;
    }
    const QList<QByteArray> fields = job->lastResult().standardOutput.trimmed().split('\0');
    const QString upstreamRemote = fields.size() == 2 ? QString::fromUtf8(fields.at(0)) : QString();
    const QString upstreamRef = fields.size() == 2 ? QString::fromUtf8(fields.at(1)) : QString();

    // "." is an upstream on this same computer, not a server.
    if (!upstreamRemote.isEmpty() && upstreamRemote != QLatin1String(".") && m_remotes.contains(upstreamRemote) && !upstreamRef.isEmpty()) {
        m_target.remote = upstreamRemote;
        m_target.remoteRef = upstreamRef;
    } else {
        m_target.remote = m_remotes.contains(QStringLiteral("origin")) ? QStringLiteral("origin") : m_remotes.constFirst();
        m_target.remoteRef = QStringLiteral("refs/heads/") + m_target.branch;
        m_target.setsUpstream = true;
    }

    GitJob *next = run({GitCommand::automatic({QStringLiteral("remote"), QStringLiteral("get-url"), QStringLiteral("--"), m_target.remote})});
    connect(next, &GitJob::finished, this, &SendFlow::urlFinished);
}

void SendFlow::urlFinished(GitJob *job)
{
    if (m_canceled) {
        finishWith(SendResult::Outcome::Canceled);
        return;
    }
    m_target.remoteUrl = maskCredentials(firstLine(job->lastResult().standardOutput));

    GitJob *next = run({GitCommand::user(fetchArguments(m_target.remote)).writing().withProgress()});
    connect(next, &GitJob::finished, this, &SendFlow::fetchFinished);
}

void SendFlow::fetchFinished(GitJob *job)
{
    if (m_canceled) {
        finishWith(SendResult::Outcome::Canceled);
        return;
    }
    if (!job->succeeded()) {
        finishWith(SendResult::Outcome::Failed, job->lastResult());
        return;
    }
    GitJob *next = run({GitCommand::automatic({QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("-q"), trackingRef()}).accepting({0, 1})});
    connect(next, &GitJob::finished, this, &SendFlow::trackingFinished);
}

void SendFlow::trackingFinished(GitJob *job)
{
    if (m_canceled || !job->succeeded()) {
        finishWith(SendResult::Outcome::Failed, job->lastResult());
        return;
    }
    if (job->lastResult().exitCode != 0) {
        // The branch does not exist on the server yet.
        m_target.newBranchOnServer = true;
        GitJob *next = run({GitCommand::automatic({QStringLiteral("rev-list"),
                                                   QStringLiteral("--count"),
                                                   QStringLiteral("HEAD"),
                                                   QStringLiteral("--not"),
                                                   QStringLiteral("--remotes=%1").arg(m_target.remote)})});
        connect(next, &GitJob::finished, this, &SendFlow::newBranchCountFinished);
        return;
    }
    GitJob *next =
        run({GitCommand::automatic({QStringLiteral("rev-list"), QStringLiteral("--left-right"), QStringLiteral("--count"), QStringLiteral("HEAD...") + trackingRef()})});
    connect(next, &GitJob::finished, this, &SendFlow::countsFinished);
}

void SendFlow::newBranchCountFinished(GitJob *job)
{
    if (m_canceled || !job->succeeded()) {
        finishWith(SendResult::Outcome::Failed, job->lastResult());
        return;
    }
    m_target.commitsToSend = firstLine(job->lastResult().standardOutput).toInt();
    scanHistory();
}

void SendFlow::countsFinished(GitJob *job)
{
    if (m_canceled || !job->succeeded()) {
        finishWith(SendResult::Outcome::Failed, job->lastResult());
        return;
    }
    // "<ahead>\t<behind>"
    const QStringList counts = firstLine(job->lastResult().standardOutput).split(QLatin1Char('\t'));
    const int ahead = counts.value(0).toInt();
    const int behind = counts.value(1).toInt();
    m_target.commitsToSend = ahead;
    if (behind > 0) {
        // The server has commits this branch lacks: are the histories related at all?
        GitJob *next = run({GitCommand::automatic({QStringLiteral("merge-base"), QStringLiteral("HEAD"), trackingRef()}).accepting({0, 1})});
        connect(next, &GitJob::finished, this, &SendFlow::mergeBaseFinished);
        return;
    }
    if (ahead == 0) {
        finishWith(SendResult::Outcome::NothingToSend);
        return;
    }
    scanHistory();
}

void SendFlow::mergeBaseFinished(GitJob *job)
{
    if (m_canceled || !job->succeeded()) {
        finishWith(SendResult::Outcome::Failed, job->lastResult());
        return;
    }
    finishWith(job->lastResult().exitCode == 0 ? SendResult::Outcome::BehindServer : SendResult::Outcome::UnrelatedHistories);
}

void SendFlow::scanHistory()
{
    // Everything about to be sent, old commits included (specs.md, seção 7.3).
    GitJob *next = run({GitCommand::automatic(
        {QStringLiteral("rev-list"), QStringLiteral("--objects"), QStringLiteral("HEAD"), QStringLiteral("--not"), QStringLiteral("--remotes=%1").arg(m_target.remote)})});
    connect(next, &GitJob::finished, this, &SendFlow::objectsListed);
}

void SendFlow::objectsListed(GitJob *job)
{
    if (m_canceled || !job->succeeded()) {
        finishWith(SendResult::Outcome::Failed, job->lastResult());
        return;
    }
    // "<sha> <path>" for trees and blobs; commits have no path.
    m_objectPaths.clear();
    QByteArray shas;
    for (const QByteArray &line : job->lastResult().standardOutput.split('\n')) {
        const qsizetype space = line.indexOf(' ');
        if (space <= 0 || space + 1 >= line.size()) {
            continue;
        }
        const QByteArray sha = line.left(space);
        m_objectPaths.insert(sha, QString::fromUtf8(line.mid(space + 1)));
        shas += sha + '\n';
    }
    if (shas.isEmpty()) {
        m_busy = false;
        Q_EMIT prepared(m_target, {});
        return;
    }
    GitJob *next = run({GitCommand::automatic({QStringLiteral("cat-file"), QStringLiteral("--batch-check=%(objectname) %(objecttype) %(objectsize)")}).withInput(shas)});
    connect(next, &GitJob::finished, this, &SendFlow::sizesRead);
}

void SendFlow::sizesRead(GitJob *job)
{
    if (m_canceled || !job->succeeded()) {
        finishWith(SendResult::Outcome::Failed, job->lastResult());
        return;
    }
    QMap<QString, SendWarning> warnings;
    for (const QByteArray &line : job->lastResult().standardOutput.split('\n')) {
        const QList<QByteArray> fields = line.split(' ');
        if (fields.size() != 3 || fields.at(1) != "blob") {
            continue;
        }
        const QString path = m_objectPaths.value(fields.at(0));
        const qint64 size = fields.at(2).toLongLong();
        const bool secret = FileChecks::looksLikeSecret(path);
        if (size < FileChecks::largeFileBytes && !secret) {
            continue;
        }
        SendWarning &warning = warnings[path];
        warning.path = path;
        warning.size = std::max(warning.size, size);
        warning.secretName = secret;
    }
    m_busy = false;
    m_job = nullptr;
    Q_EMIT prepared(m_target, warnings.values());
}

// ------------------------------------------------------------------- send

void SendFlow::send()
{
    if (m_busy || !m_runner || m_target.remote.isEmpty()) {
        return;
    }
    m_busy = true;
    m_canceled = false;
    // Exit 1 is a rejection that --porcelain describes; anything else is read from stderr.
    GitJob *job = run({GitCommand::user(pushArguments(m_target)).writing().withProgress().accepting({0, 1})});
    connect(job, &GitJob::finished, this, &SendFlow::pushFinished);
}

void SendFlow::pushFinished(GitJob *job)
{
    const GitResult result = job->lastResult();
    if (m_canceled || result.canceled) {
        finishWith(SendResult::Outcome::Canceled, result);
        return;
    }

    SendResult outcome;
    outcome.target = m_target;
    outcome.details = combinedOutput(result);
    outcome.serverMessage = serverMessage(result.standardError);
    outcome.push = parsePushPorcelain(result.standardOutput);

    // Exit 1 is accepted (so --porcelain can be read), but it is still a failure to classify.
    GitResult asFailure = result;
    asFailure.ok = false;
    const GitFailure failure = result.started && result.exitCode == 0 ? GitFailure::None : classifyFailure(asFailure);
    if (result.ok && !outcome.push.refs.isEmpty()) {
        if (outcome.push.hasRejection(PushRefStatus::Rejection::FetchFirst) || outcome.push.hasRejection(PushRefStatus::Rejection::NonFastForward)) {
            outcome.outcome = SendResult::Outcome::BehindServer;
        } else if (outcome.push.anyRejected()) {
            if (failure == GitFailure::LargeFileRefused) {
                outcome.outcome = SendResult::Outcome::LargeFileRefused;
                outcome.refusedFile = refusedFilePath(result.standardError);
            } else {
                outcome.outcome = SendResult::Outcome::ServerRejected;
                if (outcome.serverMessage.isEmpty()) {
                    for (const PushRefStatus &ref : std::as_const(outcome.push.refs)) {
                        if (!ref.reason.isEmpty()) {
                            outcome.serverMessage = ref.reason;
                        }
                    }
                }
            }
        } else {
            outcome.outcome = SendResult::Outcome::Sent;
        }
    } else if (failure == GitFailure::LargeFileRefused) {
        outcome.outcome = SendResult::Outcome::LargeFileRefused;
        outcome.refusedFile = refusedFilePath(result.standardError);
    } else {
        outcome.outcome = SendResult::Outcome::Failed;
        outcome.failure = failure == GitFailure::None ? GitFailure::Other : failure;
    }

    m_busy = false;
    m_job = nullptr;
    Q_EMIT finished(outcome);
}

} // namespace Waypoint

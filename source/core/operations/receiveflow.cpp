#include "receiveflow.h"

#include "runner/gitrunner.h"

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
    const QByteArray text = result.standardError + '\n' + result.standardOutput;
    return maskCredentials(QString::fromUtf8(text).trimmed());
}
} // namespace

ReceiveFlow::ReceiveFlow(GitRunner *runner, const QString &repositoryRoot, QObject *parent)
    : QObject(parent)
    , m_runner(runner)
    , m_root(repositoryRoot)
{
}

bool ReceiveFlow::isBusy() const
{
    return m_busy;
}

QStringList ReceiveFlow::mergeArguments(const QString &trackingRef, bool joinUnrelated)
{
    // The default message of git; never an editor (specs.md, seção 5.2).
    QStringList arguments{QStringLiteral("merge"), QStringLiteral("--no-edit")};
    if (joinUnrelated) {
        arguments << QStringLiteral("--allow-unrelated-histories");
    }
    arguments << trackingRef;
    return arguments;
}

QStringList ReceiveFlow::rebaseArguments(const QString &trackingRef)
{
    // Changes not recorded are never stashed behind the user's back: rebase refuses, and the screen says why.
    return {QStringLiteral("-c"), QStringLiteral("rebase.autoStash=false"), QStringLiteral("rebase"), trackingRef};
}

QStringList ReceiveFlow::filesInTheWay(const QByteArray &output)
{
    // "error: Your local changes to the following files would be overwritten by merge:\n\tfile\n..."
    QStringList files;
    bool inList = false;
    for (const QByteArray &line : output.split('\n')) {
        if (line.contains("would be overwritten by merge:") || line.contains("would be overwritten by checkout:")) {
            inList = true;
            continue;
        }
        if (inList) {
            if (line.startsWith('\t')) {
                files << QString::fromUtf8(line.mid(1));
            } else {
                inList = false;
            }
        }
    }
    return files;
}

GitJob *ReceiveFlow::run(const QList<GitCommand> &commands)
{
    GitJob *job = m_runner->run(m_root, commands);
    m_job = job;
    connect(job, &GitJob::progress, this, &ReceiveFlow::progress);
    return job;
}

void ReceiveFlow::cancel()
{
    if (!m_busy) {
        return;
    }
    m_canceled = true;
    if (m_job) {
        m_job->cancel();
    } else {
        finishWith(ReceiveResult::Outcome::Canceled);
    }
}

void ReceiveFlow::finishWith(ReceiveResult::Outcome outcome)
{
    finishWith(outcome, GitResult());
}

void ReceiveFlow::finishWith(ReceiveResult::Outcome outcome, const GitResult &cause)
{
    ReceiveResult result = m_result;
    // Canceled by the user, also in "Ver comando" (P7).
    result.outcome = m_canceled || cause.canceled ? ReceiveResult::Outcome::Canceled : outcome;
    if (outcome == ReceiveResult::Outcome::Failed) {
        GitResult failed = cause;
        failed.ok = false;
        result.failure = classifyFailure(failed);
    }
    if (result.details.isEmpty()) {
        result.details = combinedOutput(cause);
    }
    m_busy = false;
    m_job = nullptr;
    Q_EMIT finished(result);
}

void ReceiveFlow::start(bool joinUnrelated, Strategy strategy)
{
    if (m_busy || !m_runner) {
        return;
    }
    m_busy = true;
    m_canceled = false;
    m_joinUnrelated = joinUnrelated;
    m_strategy = strategy;
    m_setUpstream = false;
    m_result = ReceiveResult();

    GitJob *job = run({
        GitCommand::automatic({QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("-q"), QStringLiteral("HEAD")}).accepting({0, 1}),
        GitCommand::automatic({QStringLiteral("symbolic-ref"), QStringLiteral("-q"), QStringLiteral("--short"), QStringLiteral("HEAD")}).accepting({0, 1}),
        GitCommand::automatic({QStringLiteral("remote")}),
    });
    connect(job, &GitJob::finished, this, &ReceiveFlow::basicsFinished);
}

void ReceiveFlow::basicsFinished(GitJob *job)
{
    const QList<GitResult> results = job->results();
    if (m_canceled || !job->succeeded() || results.size() != 3) {
        finishWith(ReceiveResult::Outcome::Failed, job->lastResult());
        return;
    }
    // A repository without commits can receive: its branch just starts at the server's.
    m_unborn = results.at(0).exitCode != 0;
    if (results.at(1).exitCode != 0) {
        finishWith(ReceiveResult::Outcome::NoBranch);
        return;
    }
    m_result.branch = firstLine(results.at(1).standardOutput);
    m_remotes.clear();
    for (const QByteArray &line : results.at(2).standardOutput.split('\n')) {
        if (!line.trimmed().isEmpty()) {
            m_remotes << QString::fromUtf8(line.trimmed());
        }
    }
    if (m_remotes.isEmpty()) {
        finishWith(ReceiveResult::Outcome::NoServer);
        return;
    }
    GitJob *next = run({GitCommand::automatic({QStringLiteral("for-each-ref"),
                                               QStringLiteral("--format=%(upstream:remotename)%00%(upstream:remoteref)"),
                                               QStringLiteral("refs/heads/%1").arg(m_result.branch)})});
    connect(next, &GitJob::finished, this, &ReceiveFlow::upstreamFinished);
}

void ReceiveFlow::upstreamFinished(GitJob *job)
{
    if (m_canceled || !job->succeeded()) {
        finishWith(ReceiveResult::Outcome::Failed, job->lastResult());
        return;
    }
    const QList<QByteArray> fields = job->lastResult().standardOutput.trimmed().split('\0');
    const QString upstreamRemote = fields.size() == 2 ? QString::fromUtf8(fields.at(0)) : QString();
    const QString upstreamRef = fields.size() == 2 ? QString::fromUtf8(fields.at(1)) : QString();
    if (!upstreamRemote.isEmpty() && upstreamRemote != QLatin1String(".") && m_remotes.contains(upstreamRemote) && !upstreamRef.isEmpty()) {
        m_result.remote = upstreamRemote;
        m_remoteRef = upstreamRef;
    } else {
        m_result.remote = m_remotes.contains(QStringLiteral("origin")) ? QStringLiteral("origin") : m_remotes.constFirst();
        m_remoteRef = QStringLiteral("refs/heads/") + m_result.branch;
        m_setUpstream = true;
    }
    QString branchOnServer = m_remoteRef;
    if (branchOnServer.startsWith(QLatin1String("refs/heads/"))) {
        branchOnServer = branchOnServer.mid(11);
    }
    m_trackingRef = QStringLiteral("refs/remotes/%1/%2").arg(m_result.remote, branchOnServer);

    GitJob *next = run({GitCommand::automatic({QStringLiteral("remote"), QStringLiteral("get-url"), QStringLiteral("--"), m_result.remote})});
    connect(next, &GitJob::finished, this, &ReceiveFlow::urlFinished);
}

void ReceiveFlow::urlFinished(GitJob *job)
{
    if (m_canceled) {
        finishWith(ReceiveResult::Outcome::Canceled);
        return;
    }
    m_result.remoteUrl = maskCredentials(firstLine(job->lastResult().standardOutput));
    GitJob *next = run({GitCommand::user({QStringLiteral("fetch"), QStringLiteral("--progress"), QStringLiteral("--"), m_result.remote}).writing().withProgress()});
    connect(next, &GitJob::finished, this, &ReceiveFlow::fetchFinished);
}

void ReceiveFlow::fetchFinished(GitJob *job)
{
    if (m_canceled) {
        finishWith(ReceiveResult::Outcome::Canceled);
        return;
    }
    if (!job->succeeded()) {
        finishWith(ReceiveResult::Outcome::Failed, job->lastResult());
        return;
    }
    GitJob *next = run({GitCommand::automatic({QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("-q"), m_trackingRef}).accepting({0, 1})});
    connect(next, &GitJob::finished, this, &ReceiveFlow::trackingFinished);
}

void ReceiveFlow::trackingFinished(GitJob *job)
{
    if (m_canceled || !job->succeeded()) {
        finishWith(ReceiveResult::Outcome::Failed, job->lastResult());
        return;
    }
    if (job->lastResult().exitCode != 0) {
        finishWith(ReceiveResult::Outcome::NothingOnServer);
        return;
    }
    if (m_unborn) {
        GitJob *next = run({GitCommand::automatic({QStringLiteral("rev-list"), QStringLiteral("--count"), m_trackingRef})});
        connect(next, &GitJob::finished, this, [this](GitJob *finished) {
            if (m_canceled || !finished->succeeded()) {
                finishWith(ReceiveResult::Outcome::Failed, finished->lastResult());
                return;
            }
            m_result.received = firstLine(finished->lastResult().standardOutput).toInt();
            merge();
        });
        return;
    }
    GitJob *next =
        run({GitCommand::automatic({QStringLiteral("rev-list"), QStringLiteral("--left-right"), QStringLiteral("--count"), QStringLiteral("HEAD...") + m_trackingRef})});
    connect(next, &GitJob::finished, this, &ReceiveFlow::countsFinished);
}

void ReceiveFlow::countsFinished(GitJob *job)
{
    if (m_canceled || !job->succeeded()) {
        finishWith(ReceiveResult::Outcome::Failed, job->lastResult());
        return;
    }
    const QStringList counts = firstLine(job->lastResult().standardOutput).split(QLatin1Char('\t'));
    m_result.received = counts.value(1).toInt();
    if (m_result.received == 0) {
        finishWith(ReceiveResult::Outcome::AlreadyUpToDate);
        return;
    }
    GitJob *next = run({GitCommand::automatic({QStringLiteral("merge-base"), QStringLiteral("HEAD"), m_trackingRef}).accepting({0, 1})});
    connect(next, &GitJob::finished, this, &ReceiveFlow::mergeBaseFinished);
}

void ReceiveFlow::mergeBaseFinished(GitJob *job)
{
    if (m_canceled || !job->succeeded()) {
        finishWith(ReceiveResult::Outcome::Failed, job->lastResult());
        return;
    }
    if (job->lastResult().exitCode != 0 && !m_joinUnrelated) {
        finishWith(ReceiveResult::Outcome::UnrelatedHistories);
        return;
    }
    merge();
}

void ReceiveFlow::merge()
{
    // Exit 1 is a merge that stopped (conflicts, files in the way): read below.
    // Rebase (advanced mode) replays the local commits; joining unrelated
    // histories and a branch without commits always merge.
    const bool rebase = m_strategy == Strategy::Rebase && !m_joinUnrelated && !m_unborn;
    const QStringList arguments = rebase ? rebaseArguments(m_trackingRef) : mergeArguments(m_trackingRef, m_joinUnrelated && !m_unborn);
    GitJob *next = run({GitCommand::user(arguments).writing().accepting({0, 1, 2, 128})});
    connect(next, &GitJob::finished, this, &ReceiveFlow::mergeFinished);
}

void ReceiveFlow::mergeFinished(GitJob *job)
{
    const GitResult result = job->lastResult();
    if (m_canceled || result.canceled) {
        finishWith(ReceiveResult::Outcome::Canceled, result);
        return;
    }
    if (!result.started) {
        finishWith(ReceiveResult::Outcome::Failed, result);
        return;
    }
    const QByteArray output = result.standardError + '\n' + result.standardOutput;
    if (result.exitCode != 0) {
        if (output.contains("Your local changes to the following files would be overwritten")) {
            m_result.files = filesInTheWay(output);
            finishWith(ReceiveResult::Outcome::LocalChangesInTheWay, result);
        } else if (output.contains("cannot rebase:")) {
            // Rebase refuses with any change not recorded, and names no file.
            finishWith(ReceiveResult::Outcome::LocalChangesInTheWay, result);
        } else if (output.contains("untracked working tree files would be overwritten")) {
            m_result.files = filesInTheWay(output);
            finishWith(ReceiveResult::Outcome::UntrackedInTheWay, result);
        } else if (output.contains("CONFLICT") || output.contains("Automatic merge failed") || output.contains("could not apply")) {
            finishWith(ReceiveResult::Outcome::Conflicts, result);
        } else if (output.contains("refusing to merge unrelated histories")) {
            finishWith(ReceiveResult::Outcome::UnrelatedHistories, result);
        } else {
            finishWith(ReceiveResult::Outcome::Failed, result);
        }
        return;
    }
    if (!m_setUpstream) {
        finishWith(ReceiveResult::Outcome::Received, result);
        return;
    }
    // Received from the branch of the same name: it becomes the upstream.
    GitJob *next = run({GitCommand::user({QStringLiteral("branch"), QStringLiteral("--set-upstream-to=") + m_trackingRef.mid(13)}).writing()});
    connect(next, &GitJob::finished, this, &ReceiveFlow::upstreamSet);
}

void ReceiveFlow::upstreamSet(GitJob *job)
{
    Q_UNUSED(job)
    // Already received; a missing upstream is not worth a failure.
    finishWith(ReceiveResult::Outcome::Received);
}

} // namespace Waypoint

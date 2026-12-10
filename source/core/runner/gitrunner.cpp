#include "gitrunner.h"

#include "commandlog.h"
#include "commandreview.h"
#include "gitenvironment.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>

namespace Waypoint
{

namespace
{
constexpr int terminateGraceMs = 3000;
constexpr int killOnDestructionMs = 1000;

GitResult refusedResult(const QByteArray &reason, const GitResult &cause)
{
    GitResult result;
    result.started = cause.started;
    result.exitCode = cause.exitCode;
    result.standardError = reason;
    if (!cause.standardError.isEmpty()) {
        result.standardError += '\n';
        result.standardError += cause.standardError;
    }
    result.executedArguments = cause.executedArguments;
    result.ok = false;
    return result;
}
} // namespace

// ------------------------------------------------------------------ GitJob

GitJob::GitJob(GitRunner *runner, const QString &repositoryRoot, const QList<GitCommand> &commands)
    : QObject(runner)
    , m_runner(runner)
    , m_root(repositoryRoot)
    , m_commands(commands)
{
}

GitJob::~GitJob()
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(killOnDestructionMs);
    }
}

QString GitJob::repositoryRoot() const
{
    return m_root;
}

QList<GitCommand> GitJob::commands() const
{
    return m_commands;
}

QList<GitResult> GitJob::results() const
{
    return m_results;
}

GitResult GitJob::lastResult() const
{
    return m_results.isEmpty() ? GitResult() : m_results.constLast();
}

bool GitJob::succeeded() const
{
    return m_finished && !m_canceled && !m_failed;
}

bool GitJob::isCanceled() const
{
    return m_canceled;
}

bool GitJob::wasDeclined() const
{
    return m_declined;
}

QStringList GitJob::repositoryFilters() const
{
    return m_repositoryFilters;
}

bool GitJob::filtersTrusted() const
{
    return m_filtersTrusted;
}

bool GitJob::needsReview() const
{
    return std::any_of(m_commands.cbegin(), m_commands.cend(), [](const GitCommand &command) {
        return command.needsReview();
    });
}

bool GitJob::isFinished() const
{
    return m_finished;
}

bool GitJob::writes() const
{
    return std::any_of(m_commands.cbegin(), m_commands.cend(), [](const GitCommand &command) {
        return command.writes;
    });
}

void GitJob::cancel()
{
    if (m_finished) {
        return;
    }
    m_canceled = true;
    if (!m_started || m_reviewing) {
        // Still waiting in the queue, or in "Ver comando": it never runs.
        finish();
        return;
    }
    if (!m_process) {
        return;
    }
    if (m_process->state() == QProcess::Starting) {
        connect(m_process, &QProcess::started, m_process, &QProcess::terminate);
    } else if (m_process->state() == QProcess::Running) {
        m_process->terminate();
    }
    QPointer<QProcess> process = m_process;
    QTimer::singleShot(terminateGraceMs, this, [process] {
        if (process && process->state() != QProcess::NotRunning) {
            process->kill();
        }
    });
}

void GitJob::start()
{
    if (m_started || m_finished) {
        return;
    }
    m_started = true;
    Q_EMIT started();

    // "Ver comando" (P7): the user sees the commands before they run.
    CommandReview *review = CommandReview::current();
    if (review && needsReview()) {
        m_reviewing = true;
        QStringList lines;
        for (const GitCommand &command : std::as_const(m_commands)) {
            lines << command.displayString(m_root);
        }
        const QPointer<GitJob> self(this);
        review->review(lines, m_root, [self](bool run) {
            if (!self || self->m_finished || !self->m_reviewing) {
                return;
            }
            self->m_reviewing = false;
            if (!run) {
                self->m_declined = true;
                self->m_canceled = true;
                GitResult declined;
                declined.canceled = true;
                self->m_results.append(declined);
                self->finish();
                return;
            }
            self->startNext();
        });
        return;
    }
    startNext();
}

void GitJob::startNext()
{
    if (m_canceled || m_failed || m_next >= m_commands.size()) {
        finish();
        return;
    }
    const GitCommand &command = m_commands.at(m_next);
    if (command.isAutomatic() && command.readsFileContents && !m_filtersKnown && !m_root.isEmpty()) {
        // P9: first learn which filters the repository defines, to neutralize them.
        launch(GitCommand::automatic(filterQueryArguments()).accepting({0, 1}), true);
        return;
    }
    launch(command, false);
}

QStringList GitJob::argumentsFor(const GitCommand &command) const
{
    QStringList arguments;
    if (!m_root.isEmpty()) {
        arguments << QStringLiteral("-C") << m_root;
    }
    if (command.isAutomatic()) {
        // P9: a repository can make `git status` run a program through core.fsmonitor.
        arguments << QStringLiteral("-c") << QStringLiteral("core.fsmonitor=false");
        if (command.readsFileContents) {
            arguments << m_filterOptions;
        }
    }
    arguments << command.arguments;
    return arguments;
}

void GitJob::launch(const GitCommand &command, bool internal)
{
    m_current = command;
    m_currentInternal = internal;
    m_standardError.clear();
    m_progressBuffer.clear();

    auto *process = new QProcess(this);
    m_process = process;
    process->setProgram(m_runner->gitProgram());
    process->setArguments(argumentsFor(command));
    process->setProcessEnvironment(gitEnvironment(QProcessEnvironment::systemEnvironment(), command.isAutomatic()));
    connect(process, &QProcess::readyReadStandardError, this, &GitJob::readStandardError);
    connect(process, &QProcess::finished, this, &GitJob::processFinished);
    connect(process, &QProcess::errorOccurred, this, &GitJob::processErrorOccurred);

    process->start();
    if (!command.standardInput.isEmpty()) {
        process->write(command.standardInput);
    }
    // Git never waits for input: the channel is closed right away.
    process->closeWriteChannel();
}

void GitJob::readStandardError()
{
    if (!m_process) {
        return;
    }
    const QByteArray chunk = m_process->readAllStandardError();
    if (chunk.isEmpty()) {
        return;
    }
    m_standardError += chunk;
    if (!m_current.reportsProgress) {
        return;
    }

    // Progress lines end with \r while they update and with \n at the end.
    static const QRegularExpression pattern(QStringLiteral("^(?:remote:\\s*)?([A-Za-z][A-Za-z ]*[A-Za-z]):\\s+(\\d{1,3})%"));
    m_progressBuffer += chunk;
    qsizetype lineStart = 0;
    for (qsizetype i = 0; i < m_progressBuffer.size(); ++i) {
        const char c = m_progressBuffer.at(i);
        if (c != '\r' && c != '\n') {
            continue;
        }
        const QString line = QString::fromUtf8(m_progressBuffer.mid(lineStart, i - lineStart)).trimmed();
        lineStart = i + 1;
        const QRegularExpressionMatch match = pattern.match(line);
        if (match.hasMatch()) {
            Q_EMIT progress(std::min(match.captured(2).toInt(), 100), match.captured(1));
        }
    }
    m_progressBuffer.remove(0, lineStart);
}

void GitJob::processFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    QProcess *process = m_process;
    if (!process) {
        return;
    }
    readStandardError();

    GitResult result;
    result.started = true;
    result.exitCode = exitCode;
    result.crashed = exitStatus == QProcess::CrashExit;
    result.canceled = m_canceled;
    result.standardOutput = process->readAllStandardOutput();
    result.standardError = m_standardError;
    result.executedArguments = process->arguments();
    result.ok = !result.crashed && !result.canceled && m_current.accepts(exitCode);

    m_process = nullptr;
    process->deleteLater();

    Q_EMIT commandFinished(m_current, result);
    if (m_currentInternal) {
        filterQueryFinished(result);
        return;
    }
    m_results.append(result);
    ++m_next;
    if (!result.ok) {
        m_failed = true;
    }
    startNext();
}

void GitJob::processErrorOccurred(QProcess::ProcessError error)
{
    // Other errors also end with finished(), handled there.
    if (error != QProcess::FailedToStart || !m_process) {
        return;
    }
    QProcess *process = m_process;

    GitResult result;
    result.started = false;
    result.canceled = m_canceled;
    result.standardError = process->errorString().toUtf8();
    result.executedArguments = process->arguments();

    m_process = nullptr;
    process->deleteLater();

    Q_EMIT commandFinished(m_current, result);
    if (m_currentInternal) {
        filterQueryFinished(result);
        return;
    }
    m_results.append(result);
    ++m_next;
    m_failed = true;
    startNext();
}

void GitJob::filterQueryFinished(const GitResult &result)
{
    // Without knowing the filters, the content of files is not read automatically.
    if (!result.ok) {
        m_results.append(refusedResult("br-waypoint: could not read the repository configuration", result));
        ++m_next;
        m_failed = true;
        startNext();
        return;
    }
    const QStringList names = repositoryFilterNames(result.standardOutput);
    m_repositoryFilters = names;
    if (!names.isEmpty() && m_runner->filtersTrusted(m_root)) {
        // The user trusts this repository's filters (seção 16, item 14): they run.
        m_filtersTrusted = true;
        m_filterOptions.clear();
        m_filtersKnown = true;
        startNext();
        return;
    }
    for (const QString &name : names) {
        // A name that cannot be passed safely to -c: refuse instead of guessing.
        if (name.contains(QLatin1Char('=')) || name.contains(QLatin1Char('\n'))) {
            m_results.append(refusedResult(QByteArray("br-waypoint: the repository defines a filter with an unusual name: ") + name.toUtf8(), result));
            ++m_next;
            m_failed = true;
            startNext();
            return;
        }
    }
    m_filterOptions = filterNeutralizingOptions(names);
    m_filtersKnown = true;
    startNext();
}

void GitJob::finish()
{
    if (m_finished) {
        return;
    }
    m_finished = true;
    Q_EMIT finished(this);
    deleteLater();
}

// --------------------------------------------------------------- GitRunner

GitRunner::GitRunner(QObject *parent)
    : QObject(parent)
    , m_gitProgram(QStringLiteral("git"))
{
}

GitRunner::~GitRunner() = default;

void GitRunner::setGitProgram(const QString &program)
{
    m_gitProgram = program;
}

QString GitRunner::gitProgram() const
{
    return m_gitProgram;
}

GitJob *GitRunner::run(const QString &repositoryRoot, const GitCommand &command)
{
    return run(repositoryRoot, QList<GitCommand>{command});
}

GitJob *GitRunner::run(const QString &repositoryRoot, const QList<GitCommand> &commands)
{
    auto *job = new GitJob(this, repositoryRoot, commands);
    connect(job, &GitJob::commandFinished, this, [this, repositoryRoot](const GitCommand &command, const GitResult &result) {
        // The command log of the session (P7), credentials masked (P3).
        CommandLog::instance()->recordGit(repositoryRoot, command, result);
        Q_EMIT commandFinished(repositoryRoot, command, result);
    });
    connect(job, &GitJob::finished, this, &GitRunner::jobFinished);

    if (job->writes()) {
        QList<GitJob *> &queue = m_writeQueues[queueKey(repositoryRoot)];
        queue.append(job);
        if (queue.size() > 1) {
            return job; // starts when the jobs before it finish
        }
    }
    QMetaObject::invokeMethod(job, &GitJob::start, Qt::QueuedConnection);
    return job;
}

int GitRunner::writeJobCount(const QString &repositoryRoot) const
{
    return static_cast<int>(m_writeQueues.value(queueKey(repositoryRoot)).size());
}

void GitRunner::jobFinished(GitJob *job)
{
    if (!job->writes()) {
        return;
    }
    const auto it = m_writeQueues.find(queueKey(job->repositoryRoot()));
    if (it == m_writeQueues.end()) {
        return;
    }
    const bool wasRunning = !it->isEmpty() && it->constFirst() == job;
    it->removeOne(job);
    if (it->isEmpty()) {
        m_writeQueues.erase(it);
        return;
    }
    if (wasRunning) {
        QMetaObject::invokeMethod(it->constFirst(), &GitJob::start, Qt::QueuedConnection);
    }
}

void GitRunner::setTrustedFilterRoots(const QStringList &roots)
{
    m_trustedFilterRoots.clear();
    for (const QString &root : roots) {
        if (!root.isEmpty()) {
            m_trustedFilterRoots.insert(queueKey(root));
        }
    }
}

bool GitRunner::filtersTrusted(const QString &repositoryRoot) const
{
    return !repositoryRoot.isEmpty() && m_trustedFilterRoots.contains(queueKey(repositoryRoot));
}

QString GitRunner::queueKey(const QString &repositoryRoot)
{
    if (repositoryRoot.isEmpty()) {
        return {};
    }
    const QString canonical = QFileInfo(repositoryRoot).canonicalFilePath();
    return canonical.isEmpty() ? QDir::cleanPath(QDir(repositoryRoot).absolutePath()) : canonical;
}

} // namespace Waypoint

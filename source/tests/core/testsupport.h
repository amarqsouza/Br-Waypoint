#pragma once

// Helpers shared by the core tests: real repositories in temporary folders,
// isolated from the user's own Git configuration.

#include "repo/repocontext.h"
#include "runner/gitrunner.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <memory>

namespace TestSupport
{

/**
 * Points HOME at @p home and turns off the system configuration, so the
 * tests never read or write the user's ~/.gitconfig.
 */
inline void isolateGit(const QTemporaryDir &home)
{
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", (home.path() + QStringLiteral("/.config")).toUtf8());
    qputenv("GIT_CONFIG_NOSYSTEM", "1");
    qputenv("GIT_AUTHOR_NAME", "Teste");
    qputenv("GIT_AUTHOR_EMAIL", "teste@example.invalid");
    qputenv("GIT_COMMITTER_NAME", "Teste");
    qputenv("GIT_COMMITTER_EMAIL", "teste@example.invalid");
    qunsetenv("GIT_DIR");
    qunsetenv("GIT_WORK_TREE");
}

struct Run {
    int exitCode = -1;
    QByteArray out;
    QByteArray err;
};

/// Runs the real git synchronously, for setting up a test (never in the app).
inline Run git(const QString &directory, const QStringList &arguments, const QByteArray &input = QByteArray())
{
    QProcess process;
    process.setWorkingDirectory(directory);
    process.start(QStringLiteral("git"), arguments);
    process.write(input);
    process.closeWriteChannel();
    process.waitForFinished(30000);
    return {process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1, process.readAllStandardOutput(), process.readAllStandardError()};
}

/// Like git(), but fails the test when git fails.
#define GIT_OK(directory, ...)                                                                                                                                 \
    do {                                                                                                                                                       \
        const TestSupport::Run run_ = TestSupport::git((directory), __VA_ARGS__);                                                                              \
        QVERIFY2(run_.exitCode == 0, run_.err.constData());                                                                                                    \
    } while (false)

inline bool writeFile(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(content) == content.size();
}

inline QString fixture(const QString &name)
{
    return QStringLiteral(FIXTURES_DIR) + QLatin1Char('/') + name;
}

/// Runs a script of tests/fixtures with bash.
inline Run runFixture(const QString &name, const QStringList &arguments)
{
    QProcess process;
    process.start(QStringLiteral("bash"), QStringList{fixture(name)} + arguments);
    process.waitForFinished(60000);
    return {process.exitCode(), process.readAllStandardOutput(), process.readAllStandardError()};
}

struct JobOutcome {
    bool finished = false;
    bool succeeded = false;
    bool canceled = false;
    QList<Waypoint::GitResult> results;

    Waypoint::GitResult last() const
    {
        return results.isEmpty() ? Waypoint::GitResult() : results.constLast();
    }
};

using TrackedJob = std::shared_ptr<JobOutcome>;

/**
 * Keeps what @p job produces. Call it right after GitRunner::run(), before
 * waiting for anything: a job deletes itself as soon as it finishes.
 */
inline TrackedJob track(Waypoint::GitJob *job)
{
    auto outcome = std::make_shared<JobOutcome>();
    QObject::connect(job, &Waypoint::GitJob::finished, job, [outcome](Waypoint::GitJob *finished) {
        outcome->finished = true;
        outcome->succeeded = finished->succeeded();
        outcome->canceled = finished->isCanceled();
        outcome->results = finished->results();
    });
    return outcome;
}

/// Waits until every tracked job has finished.
inline bool waitAll(const QList<TrackedJob> &jobs, int timeoutMs = 30000)
{
    return QTest::qWaitFor(
        [&jobs] {
            return std::all_of(jobs.cbegin(), jobs.cend(), [](const TrackedJob &job) {
                return job->finished;
            });
        },
        timeoutMs);
}

/// Waits for @p job, which must have been created just before.
inline JobOutcome waitFor(Waypoint::GitJob *job, int timeoutMs = 30000)
{
    const TrackedJob tracked = track(job);
    (void)waitAll({tracked}, timeoutMs);
    return *tracked;
}

inline Waypoint::RepoContext detect(Waypoint::GitRunner &runner, const QString &folder)
{
    Waypoint::RepoContext context;
    bool done = false;
    auto *job = Waypoint::RepoContextJob::detect(&runner, folder);
    QObject::connect(job, &Waypoint::RepoContextJob::finished, &runner, [&](const Waypoint::RepoContext &result) {
        context = result;
        done = true;
    });
    (void)QTest::qWaitFor(
        [&done] {
            return done;
        },
        30000);
    return context;
}

} // namespace TestSupport

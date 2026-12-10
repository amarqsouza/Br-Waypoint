#include "runner/gitenvironment.h"
#include "runner/gitrunner.h"
#include "runner/gitversion.h"
#include "testsupport.h"

#include <QElapsedTimer>
#include <QMap>
#include <QSignalSpy>

using namespace Waypoint;
using namespace TestSupport;

namespace
{
/// The argument lists recorded by fake-git.sh, one per call.
QList<QStringList> readCalls(const QString &logPath)
{
    QFile file(logPath);
    QList<QStringList> calls;
    if (!file.open(QIODevice::ReadOnly)) {
        return calls;
    }
    // Each call is its arguments, each ending with NUL, then a line break.
    // An argument may hold a line break itself, so records end at NUL + LF.
    const QByteArray content = file.readAll();
    qsizetype start = 0;
    while (start < content.size()) {
        const qsizetype end = content.indexOf(QByteArrayView("\0\n", 2), start);
        if (end < 0) {
            break;
        }
        QStringList arguments;
        const QList<QByteArray> parts = content.mid(start, end - start + 1).split('\0');
        for (qsizetype i = 0; i + 1 < parts.size(); ++i) {
            arguments.append(QString::fromUtf8(parts.at(i)));
        }
        calls.append(arguments);
        start = end + 2;
    }
    return calls;
}

struct Interval {
    qint64 start = 0;
    qint64 end = 0;
};

/// "<id> start <ns>" / "<id> end <ns>" lines written by fake-git.sh interval.
QMap<QString, Interval> readIntervals(const QString &path)
{
    QMap<QString, Interval> intervals;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return intervals;
    }
    for (const QByteArray &line : file.readAll().split('\n')) {
        const QList<QByteArray> parts = line.split(' ');
        if (parts.size() != 3) {
            continue;
        }
        Interval &interval = intervals[QString::fromUtf8(parts.at(0))];
        (parts.at(1) == "start" ? interval.start : interval.end) = parts.at(2).toLongLong();
    }
    return intervals;
}

bool overlap(const Interval &a, const Interval &b)
{
    return a.start < b.end && b.start < a.end;
}

QStringList nulFields(const QByteArray &output)
{
    QStringList fields;
    const QList<QByteArray> parts = output.split('\0');
    for (qsizetype i = 0; i + 1 < parts.size(); ++i) {
        fields.append(QString::fromUtf8(parts.at(i)));
    }
    return fields;
}
} // namespace

/** GitRunner (specs.md, seção 5.2), with fake-git.sh standing in for git. */
class TestGitRunner : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void argumentsGoAsAList();
    void automaticCommandsTurnOffFsmonitor();
    void environment();
    void standardInput();
    void exitCodes();
    void stopsAtFirstFailure();
    void writesAreSerializedPerRepository();
    void differentRepositoriesRunTogether();
    void cancelRunningJob();
    void cancelQueuedJob();
    void progress();
    void missingGit();
    void repositoryFiltersAreNeutralized();
    void unusualFilterNameIsRefused();
    void everyProcessIsReported();

    void filterNamesFromConfig();
    void displayStringQuotesAndMasks();

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<GitRunner> m_runner;
    QString m_log;
};

void TestGitRunner::initTestCase()
{
    QVERIFY(QFileInfo(fixture(QStringLiteral("fake-git.sh"))).isFile());
}

void TestGitRunner::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    m_log = m_dir->filePath(QStringLiteral("calls.log"));
    qputenv("FAKE_GIT_LOG", m_log.toUtf8());
    qunsetenv("FAKE_GIT_FILTERS");

    // fake-git.sh is run through a tiny wrapper so it needs no executable bit in the source tree.
    const QString wrapper = m_dir->filePath(QStringLiteral("git"));
    QVERIFY(writeFile(wrapper, "#!/bin/sh\nexec bash '" + fixture(QStringLiteral("fake-git.sh")).toUtf8() + "' \"$@\"\n"));
    QVERIFY(QFile::setPermissions(wrapper, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    m_runner = std::make_unique<GitRunner>();
    m_runner->setGitProgram(wrapper);
}

void TestGitRunner::cleanup()
{
    m_runner.reset();
    qunsetenv("FAKE_GIT_LOG");
    qunsetenv("FAKE_GIT_FILTERS");
}

void TestGitRunner::argumentsGoAsAList()
{
    const QStringList tricky{QStringLiteral("-começa com traço"), QStringLiteral("com espaço"), QStringLiteral("quebra\nde linha"), QStringLiteral("$(rm -rf ~)")};
    const JobOutcome outcome = waitFor(m_runner->run(m_dir->path(), GitCommand::user(QStringList{QStringLiteral("echo-args")} + tricky)));
    QVERIFY(outcome.succeeded);
    QCOMPARE(nulFields(outcome.last().standardOutput), tricky);

    const QList<QStringList> calls = readCalls(m_log);
    QCOMPARE(calls.size(), 1);
    QCOMPARE(calls.constFirst().mid(0, 3), (QStringList{QStringLiteral("-C"), m_dir->path(), QStringLiteral("echo-args")}));
}

void TestGitRunner::automaticCommandsTurnOffFsmonitor()
{
    waitFor(m_runner->run(m_dir->path(), GitCommand::automatic({QStringLiteral("echo-args")})));
    const QList<QStringList> calls = readCalls(m_log);
    QCOMPARE(calls.size(), 1);
    QCOMPARE(calls.constFirst().mid(0, 5),
             (QStringList{QStringLiteral("-C"), m_dir->path(), QStringLiteral("-c"), QStringLiteral("core.fsmonitor=false"), QStringLiteral("echo-args")}));
}

void TestGitRunner::environment()
{
    qputenv("LANGUAGE", "pt_BR");
    qputenv("GIT_DIR", "/somewhere/else");
    qputenv("GIT_CONFIG_PARAMETERS", "'core.fsmonitor=/tmp/x'");

    const JobOutcome automatic = waitFor(m_runner->run(m_dir->path(), GitCommand::automatic({QStringLiteral("env")})));
    const JobOutcome user = waitFor(m_runner->run(m_dir->path(), GitCommand::user({QStringLiteral("env")})));
    qunsetenv("LANGUAGE");
    qunsetenv("GIT_DIR");
    qunsetenv("GIT_CONFIG_PARAMETERS");

    const QString automaticEnv = QString::fromUtf8(automatic.last().standardOutput);
    const QString userEnv = QString::fromUtf8(user.last().standardOutput);
    for (const QString &env : {automaticEnv, userEnv}) {
        QVERIFY(env.contains(QStringLiteral("LC_ALL=C.UTF-8\n")));
        QVERIFY(env.contains(QStringLiteral("LANGUAGE unset\n")));
        QVERIFY(env.contains(QStringLiteral("GIT_TERMINAL_PROMPT=0\n")));
        QVERIFY(env.contains(QStringLiteral("SSH_ASKPASS_REQUIRE=prefer\n")));
        QVERIFY(env.contains(QRegularExpression(QStringLiteral("GIT_ASKPASS=\\S*ksshaskpass\n"))));
        QVERIFY(env.contains(QRegularExpression(QStringLiteral("SSH_ASKPASS=\\S*ksshaskpass\n"))));
        QVERIFY(env.contains(QStringLiteral("GIT_EDITOR=:\n")));
        QVERIFY(env.contains(QStringLiteral("GIT_MERGE_AUTOEDIT=no\n")));
        QVERIFY(env.contains(QStringLiteral("GIT_DIR unset\n")));
        QVERIFY(env.contains(QStringLiteral("GIT_CONFIG_PARAMETERS unset\n")));
    }
    QVERIFY(automaticEnv.contains(QStringLiteral("GIT_OPTIONAL_LOCKS=0\n")));
    QVERIFY(userEnv.contains(QStringLiteral("GIT_OPTIONAL_LOCKS unset\n")));
}

void TestGitRunner::standardInput()
{
    QByteArray input("linha 1\nlinha 2");
    input += '\0';
    input += "com NUL";
    const JobOutcome outcome = waitFor(m_runner->run(m_dir->path(), GitCommand::user({QStringLiteral("cat")}).withInput(input)));
    QVERIFY(outcome.succeeded);
    QCOMPARE(outcome.last().standardOutput, input);

    // Without input the channel is closed at once: cat ends instead of waiting.
    const JobOutcome empty = waitFor(m_runner->run(m_dir->path(), GitCommand::user({QStringLiteral("cat")})), 5000);
    QVERIFY(empty.finished);
    QVERIFY(empty.last().standardOutput.isEmpty());
}

void TestGitRunner::exitCodes()
{
    const JobOutcome failed = waitFor(m_runner->run(m_dir->path(), GitCommand::user({QStringLiteral("exit"), QStringLiteral("1")})));
    QVERIFY(!failed.succeeded);
    QCOMPARE(failed.last().exitCode, 1);
    QVERIFY(!failed.last().ok);

    const JobOutcome accepted = waitFor(m_runner->run(m_dir->path(), GitCommand::user({QStringLiteral("exit"), QStringLiteral("1")}).accepting({0, 1})));
    QVERIFY(accepted.succeeded);
    QVERIFY(accepted.last().ok);
}

void TestGitRunner::stopsAtFirstFailure()
{
    const JobOutcome outcome = waitFor(m_runner->run(m_dir->path(),
                                                     {GitCommand::user({QStringLiteral("exit"), QStringLiteral("0")}),
                                                      GitCommand::user({QStringLiteral("exit"), QStringLiteral("2")}),
                                                      GitCommand::user({QStringLiteral("echo-args"), QStringLiteral("never")})}));
    QVERIFY(!outcome.succeeded);
    QCOMPARE(outcome.results.size(), 2);
    QCOMPARE(readCalls(m_log).size(), 2);
}

void TestGitRunner::writesAreSerializedPerRepository()
{
    const QString intervals = m_dir->filePath(QStringLiteral("intervals"));
    auto interval = [&intervals](const QString &id) {
        return QStringList{QStringLiteral("interval"), intervals, QStringLiteral("0.4"), id};
    };
    const TrackedJob first = track(m_runner->run(m_dir->path(), GitCommand::user(interval(QStringLiteral("A"))).writing()));
    const TrackedJob second = track(m_runner->run(m_dir->path(), GitCommand::user(interval(QStringLiteral("B"))).writing()));
    const TrackedJob reader = track(m_runner->run(m_dir->path(), GitCommand::automatic(interval(QStringLiteral("R")))));
    QCOMPARE(m_runner->writeJobCount(m_dir->path()), 2);

    QVERIFY(waitAll({first, second, reader}));
    QCOMPARE(m_runner->writeJobCount(m_dir->path()), 0);

    const QMap<QString, Interval> times = readIntervals(intervals);
    QCOMPARE(times.size(), 3);
    QVERIFY2(!overlap(times[QStringLiteral("A")], times[QStringLiteral("B")]), "two writing jobs ran at the same time in one repository");
    QVERIFY2(times[QStringLiteral("A")].end <= times[QStringLiteral("B")].start, "writing jobs did not keep their order");
    QVERIFY2(overlap(times[QStringLiteral("R")], times[QStringLiteral("A")]), "a reading job waited for a writing one");
}

void TestGitRunner::differentRepositoriesRunTogether()
{
    QTemporaryDir other;
    QVERIFY(other.isValid());
    const QString intervals = m_dir->filePath(QStringLiteral("intervals"));
    const TrackedJob a = track(m_runner->run(m_dir->path(), GitCommand::user({QStringLiteral("interval"), intervals, QStringLiteral("0.4"), QStringLiteral("A")}).writing()));
    const TrackedJob b = track(m_runner->run(other.path(), GitCommand::user({QStringLiteral("interval"), intervals, QStringLiteral("0.4"), QStringLiteral("B")}).writing()));
    QVERIFY(waitAll({a, b}));
    const QMap<QString, Interval> times = readIntervals(intervals);
    QVERIFY(overlap(times[QStringLiteral("A")], times[QStringLiteral("B")]));
}

void TestGitRunner::cancelRunningJob()
{
    GitJob *job = m_runner->run(m_dir->path(), GitCommand::user({QStringLiteral("sleep"), QStringLiteral("30")}).writing());
    QSignalSpy started(job, &GitJob::started);
    QVERIFY(started.wait(5000));
    QTest::qWait(200);

    QElapsedTimer timer;
    timer.start();
    job->cancel();
    const JobOutcome outcome = waitFor(job, 10000);
    QVERIFY(outcome.finished);
    QVERIFY(outcome.canceled);
    QVERIFY(!outcome.succeeded);
    QVERIFY(outcome.last().canceled);
    QVERIFY(timer.elapsed() < 5000);
    QCOMPARE(m_runner->writeJobCount(m_dir->path()), 0);
}

void TestGitRunner::cancelQueuedJob()
{
    const TrackedJob running = track(m_runner->run(m_dir->path(), GitCommand::user({QStringLiteral("sleep"), QStringLiteral("0.5")}).writing()));
    GitJob *queuedJob = m_runner->run(m_dir->path(), GitCommand::user({QStringLiteral("echo-args"), QStringLiteral("queued")}).writing());
    const TrackedJob queued = track(queuedJob);
    queuedJob->cancel();
    QVERIFY(waitAll({running, queued}));
    QVERIFY(queued->canceled);
    QVERIFY(queued->results.isEmpty());
    QVERIFY(running->succeeded);

    // Only the first job reached git.
    const QList<QStringList> calls = readCalls(m_log);
    QCOMPARE(calls.size(), 1);
    QVERIFY(calls.constFirst().contains(QStringLiteral("sleep")));
}

void TestGitRunner::progress()
{
    GitJob *job = m_runner->run(m_dir->path(), GitCommand::user({QStringLiteral("progress")}).withProgress());
    QList<QPair<int, QString>> reports;
    connect(job, &GitJob::progress, this, [&reports](int percent, const QString &phase) {
        reports.append({percent, phase});
    });
    QVERIFY(waitFor(job).succeeded);
    QVERIFY(reports.contains(qMakePair(100, QStringLiteral("Counting objects"))));
    QVERIFY(reports.contains(qMakePair(45, QStringLiteral("Receiving objects"))));
    QVERIFY(reports.contains(qMakePair(100, QStringLiteral("Receiving objects"))));
}

void TestGitRunner::missingGit()
{
    m_runner->setGitProgram(m_dir->filePath(QStringLiteral("does-not-exist/git")));
    const JobOutcome outcome = waitFor(m_runner->run(QString(), GitCommand::automatic(gitVersionArguments())));
    QVERIFY(!outcome.succeeded);
    QVERIFY(!outcome.last().started);
}

void TestGitRunner::repositoryFiltersAreNeutralized()
{
    // One filter from the repository (local), one from the user (global).
    qputenv("FAKE_GIT_FILTERS", "local\\0filter.evil.clean\\nsh -c x\\0global\\0filter.lfs.clean\\ngit-lfs clean\\0");
    const JobOutcome outcome = waitFor(m_runner->run(m_dir->path(), GitCommand::automatic({QStringLiteral("echo-args")}).readingFileContents()));
    QVERIFY(outcome.succeeded);
    QCOMPARE(outcome.results.size(), 1); // the internal query is not one of the job's results

    const QList<QStringList> calls = readCalls(m_log);
    QCOMPARE(calls.size(), 2);
    QVERIFY(calls.at(0).contains(QStringLiteral("--show-scope")));
    const QStringList arguments = calls.at(1);
    QVERIFY(arguments.contains(QStringLiteral("filter.evil.clean=")));
    QVERIFY(arguments.contains(QStringLiteral("filter.evil.process=")));
    QVERIFY(arguments.contains(QStringLiteral("filter.evil.required=false")));
    QVERIFY(!arguments.join(QLatin1Char(' ')).contains(QStringLiteral("lfs")));

    // A user command reads the filters normally: no query, no neutralization.
    QFile::remove(m_log);
    waitFor(m_runner->run(m_dir->path(), GitCommand::user({QStringLiteral("echo-args")}).readingFileContents()));
    QCOMPARE(readCalls(m_log).size(), 1);
    QVERIFY(!readCalls(m_log).constFirst().contains(QStringLiteral("filter.evil.clean=")));
}

void TestGitRunner::unusualFilterNameIsRefused()
{
    qputenv("FAKE_GIT_FILTERS", "local\\0filter.a=b.clean\\nsh -c x\\0");
    const JobOutcome outcome = waitFor(m_runner->run(m_dir->path(), GitCommand::automatic({QStringLiteral("echo-args")}).readingFileContents()));
    QVERIFY(!outcome.succeeded);
    QVERIFY(outcome.last().standardError.contains("unusual name"));
    QCOMPARE(readCalls(m_log).size(), 1); // only the query ran
}

void TestGitRunner::everyProcessIsReported()
{
    qputenv("FAKE_GIT_FILTERS", "local\\0filter.evil.clean\\nx\\0");
    QSignalSpy spy(m_runner.get(), &GitRunner::commandFinished);
    waitFor(m_runner->run(m_dir->path(), GitCommand::automatic({QStringLiteral("echo-args")}).readingFileContents()));
    QCOMPARE(spy.size(), 2);
    QCOMPARE(spy.at(0).at(0).toString(), m_dir->path());
}

void TestGitRunner::filterNamesFromConfig()
{
    QByteArray output;
    auto add = [&output](const char *scope, const char *keyAndValue) {
        output += scope;
        output += '\0';
        output += keyAndValue;
        output += '\0';
    };
    add("global", "filter.lfs.clean\ngit-lfs clean -- %f");
    add("local", "filter.evil.clean\ncat");
    add("local", "filter.evil.smudge\ncat");
    add("worktree", "filter.with.dots.clean\ncat");
    add("system", "filter.sys.clean\ncat");
    QCOMPARE(repositoryFilterNames(output), (QStringList{QStringLiteral("evil"), QStringLiteral("with.dots")}));
    QVERIFY(repositoryFilterNames(QByteArray()).isEmpty());
}

void TestGitRunner::displayStringQuotesAndMasks()
{
    const GitCommand command = GitCommand::user({QStringLiteral("push"), QStringLiteral("https://user:token@github.com/a/b.git"), QStringLiteral("it's main")});
    QCOMPARE(command.displayString(QStringLiteral("/home/ana/meu projeto")),
             // "***" is a shell wildcard, so the masked URL is quoted too.
             QStringLiteral("git -C '/home/ana/meu projeto' push 'https://***@github.com/a/b.git' 'it'\\''s main'"));
    QCOMPARE(maskCredentials(QStringLiteral("ssh://git@github.com/a/b")), QStringLiteral("ssh://git@github.com/a/b"));
    QCOMPARE(maskCredentials(QStringLiteral("https://ghp_abc@github.com/a")), QStringLiteral("https://***@github.com/a"));
    QCOMPARE(shellQuote(QStringLiteral("--porcelain=v2")), QStringLiteral("--porcelain=v2"));
    QCOMPARE(shellQuote(QString()), QStringLiteral("''"));
}

QTEST_GUILESS_MAIN(TestGitRunner)

#include "tst_gitrunner.moc"

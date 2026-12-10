#include "operations/commitoperation.h"
#include "operations/conflicts.h"
#include "operations/receiveflow.h"
#include "operations/staging.h"
#include "operations/statusoperation.h"
#include "runner/commandlog.h"
#include "runner/commandreview.h"
#include "runner/externalprocess.h"
#include "testsupport.h"

#include <QSignalSpy>

using namespace Waypoint;
using namespace TestSupport;

namespace
{
/// A "Ver comando" that answers by itself and remembers what it was shown.
class FakeReview : public CommandReview
{
public:
    bool answer = true;
    QList<QStringList> shown;

    void review(const QStringList &commandLines, const QString &, const Decision &decide) override
    {
        shown << commandLines;
        decide(answer);
    }
};

ReceiveResult receive(GitRunner &runner, const QString &root, ReceiveFlow::Strategy strategy)
{
    ReceiveFlow flow(&runner, root);
    ReceiveResult result;
    bool done = false;
    QObject::connect(&flow, &ReceiveFlow::finished, &flow, [&](const ReceiveResult &finished) {
        result = finished;
        done = true;
    });
    flow.start(false, strategy);
    (void)QTest::qWaitFor(
        [&done] {
            return done;
        },
        60000);
    return result;
}

QByteArray out(const QString &root, const QStringList &arguments)
{
    return git(root, arguments).out.trimmed();
}
} // namespace

/** "Ver comando", the command log and the advanced mode in the core (specs.md, P7, seções 6.4, 7.4 e 7.9). */
class TestTransparency : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void whatNeedsReview();
    void reviewDeclinedRunsNothing();
    void reviewAcceptedRuns();
    void automaticCommandsNeverWait();
    void cancelWhileReviewing();
    void externalProgramsAreReviewed();
    void logMasksCredentials();
    void logKeepsTheLastEntries();
    void stagingWithOddNames();
    void advancedCommitTakesTheStagingArea();
    void rebaseWithoutConflicts();
    void rebaseWithConflicts();
    void rebaseRefusesUnrecordedChanges();

private:
    QString makeRepository(const QString &name);
    void commitFile(const QString &root, const QString &file, const QByteArray &content);

    QTemporaryDir m_home;
    std::unique_ptr<QTemporaryDir> m_dir;
    GitRunner m_runner;
    FakeReview m_review;
};

void TestTransparency::initTestCase()
{
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
}

void TestTransparency::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    m_review.answer = true;
    m_review.shown.clear();
}

void TestTransparency::cleanup()
{
    CommandReview::setCurrent(nullptr);
}

QString TestTransparency::makeRepository(const QString &name)
{
    const QString root = m_dir->filePath(name);
    QDir().mkpath(root);
    git(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    return root;
}

void TestTransparency::commitFile(const QString &root, const QString &file, const QByteArray &content)
{
    writeFile(root + QLatin1Char('/') + file, content);
    git(root, {QStringLiteral("add"), QStringLiteral("-A")});
    git(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), file});
}

void TestTransparency::whatNeedsReview()
{
    // Writing, or talking to a server: shown first. Reading: not.
    QVERIFY(GitCommand::user({QStringLiteral("commit"), QStringLiteral("-F"), QStringLiteral("-")}).writing().needsReview());
    QVERIFY(GitCommand::user({QStringLiteral("fetch"), QStringLiteral("origin")}).needsReview());
    QVERIFY(GitCommand::user({QStringLiteral("ls-remote"), QStringLiteral("--heads"), QStringLiteral("--"), QStringLiteral("x")}).needsReview());
    QVERIFY(GitCommand::user({QStringLiteral("-c"), QStringLiteral("rebase.autoStash=false"), QStringLiteral("rebase"), QStringLiteral("x")}).writing().needsReview());
    QVERIFY(!GitCommand::user({QStringLiteral("status")}).needsReview());
    QVERIFY(!GitCommand::automatic({QStringLiteral("fetch")}).needsReview());
    QVERIFY(!GitCommand::user({QStringLiteral("reset")}).writing().approved().needsReview());
    QCOMPARE(GitCommand::user({QStringLiteral("--literal-pathspecs"), QStringLiteral("-C"), QStringLiteral("/x"), QStringLiteral("add")}).subcommand(), QStringLiteral("add"));
}

void TestTransparency::reviewDeclinedRunsNothing()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    writeFile(root + QStringLiteral("/a.txt"), "a\n");
    CommandReview::setCurrent(&m_review);
    m_review.answer = false;

    CommitOperation::Input input;
    input.paths = {"a.txt"};
    input.message = QStringLiteral("primeiro");
    input.initial = true;
    GitJob *job = m_runner.run(root, CommitOperation::commands(input));
    bool declined = false;
    connect(job, &GitJob::finished, this, [&declined](GitJob *finished) {
        declined = finished->wasDeclined() && finished->isCanceled() && !finished->succeeded();
    });
    const JobOutcome outcome = waitFor(job);
    QVERIFY(outcome.finished);
    QVERIFY(declined);
    QVERIFY(outcome.last().canceled);
    // The user saw every command of the action, ready to copy.
    QCOMPARE(m_review.shown.size(), 1);
    QCOMPARE(m_review.shown.constFirst().size(), 3);
    QVERIFY(m_review.shown.constFirst().last().startsWith(QStringLiteral("git -C ")));
    QVERIFY(m_review.shown.constFirst().last().endsWith(QStringLiteral("commit -q -F -")));
    QCOMPARE(git(root, {QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("-q"), QStringLiteral("HEAD")}).exitCode, 1);
    QVERIFY(out(root, {QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--name-only")}).isEmpty());
}

void TestTransparency::reviewAcceptedRuns()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    writeFile(root + QStringLiteral("/a.txt"), "a\n");
    CommandReview::setCurrent(&m_review);
    CommitOperation::Input input;
    input.paths = {"a.txt"};
    input.message = QStringLiteral("primeiro");
    input.initial = true;
    QVERIFY(waitFor(m_runner.run(root, CommitOperation::commands(input))).succeeded);
    QCOMPARE(m_review.shown.size(), 1);
    QCOMPARE(out(root, {QStringLiteral("log"), QStringLiteral("--format=%s")}), QByteArray("primeiro"));
}

void TestTransparency::automaticCommandsNeverWait()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    CommandReview::setCurrent(&m_review);
    m_review.answer = false;
    QVERIFY(waitFor(m_runner.run(root, StatusOperation::command())).succeeded);
    // A user's reading command does not wait either.
    QVERIFY(waitFor(m_runner.run(root, GitCommand::user({QStringLiteral("status"), QStringLiteral("--porcelain")}))).succeeded);
    QVERIFY(m_review.shown.isEmpty());
}

void TestTransparency::cancelWhileReviewing()
{
    // A review that never answers: canceling the job must still finish it.
    class Silent : public CommandReview
    {
    public:
        Decision pending;
        void review(const QStringList &, const QString &, const Decision &decide) override
        {
            pending = decide;
        }
    } silent;
    const QString root = makeRepository(QStringLiteral("repo"));
    CommandReview::setCurrent(&silent);
    GitJob *job = m_runner.run(root, GitCommand::user({QStringLiteral("commit"), QStringLiteral("--allow-empty"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("x")}).writing());
    const TrackedJob tracked = track(job);
    QVERIFY(QTest::qWaitFor([&silent] {
        return bool(silent.pending);
    }));
    job->cancel();
    QVERIFY(waitAll({tracked}));
    QVERIFY(tracked->canceled);
    silent.pending(true); // too late: nothing runs
    QTest::qWait(100);
    QCOMPARE(git(root, {QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("-q"), QStringLiteral("HEAD")}).exitCode, 1);
}

void TestTransparency::externalProgramsAreReviewed()
{
    CommandReview::setCurrent(&m_review);
    m_review.answer = false;
    GitResult result;
    bool done = false;
    QObject context;
    ExternalProcess *process = ExternalProcess::start(QStringLiteral("touch"), {m_dir->filePath(QStringLiteral("marcador"))}, &context);
    connect(process, &ExternalProcess::finished, &context, [&](const GitResult &finished) {
        result = finished;
        done = true;
    });
    QVERIFY(QTest::qWaitFor([&done] {
        return done;
    }));
    QVERIFY(result.canceled);
    QVERIFY(!QFile::exists(m_dir->filePath(QStringLiteral("marcador"))));
    QCOMPARE(m_review.shown.size(), 1);
    QVERIFY(m_review.shown.constFirst().constFirst().startsWith(QStringLiteral("touch ")));
}

void TestTransparency::logMasksCredentials()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    CommandLog *log = CommandLog::instance();
    log->clear();
    QSignalSpy added(log, &CommandLog::entryAdded);
    // Configured outside the app, with a token in the address (seção 7.2.3).
    QVERIFY(waitFor(m_runner.run(root,
                                 GitCommand::user({QStringLiteral("remote"),
                                                   QStringLiteral("add"),
                                                   QStringLiteral("origin"),
                                                   QStringLiteral("https://ana:token-secreto@example.invalid/ana/repo.git")})
                                     .writing()))
                .succeeded);
    QVERIFY(waitFor(m_runner.run(root, GitCommand::automatic({QStringLiteral("remote"), QStringLiteral("-v")}))).succeeded);
    QCOMPARE(added.count(), 2);
    for (int i = 0; i < log->count(); ++i) {
        const CommandLogEntry entry = log->entry(i);
        QVERIFY2(!entry.commandLine.contains(QStringLiteral("token-secreto")), qPrintable(entry.commandLine));
        QVERIFY2(!entry.executedLine.contains(QStringLiteral("token-secreto")), qPrintable(entry.executedLine));
        QVERIFY2(!entry.output.contains(QStringLiteral("token-secreto")), qPrintable(entry.output));
    }
    const CommandLogEntry user = log->entry(0);
    QVERIFY(!user.automatic);
    QVERIFY(user.ok);
    QCOMPARE(user.exitCode, 0);
    QVERIFY(user.commandLine.contains(QStringLiteral("https://***@example.invalid/ana/repo.git")));
    const CommandLogEntry automatic = log->entry(1);
    QVERIFY(automatic.automatic);
    // The really executed command shows the safety option of P9.
    QVERIFY(automatic.executedLine.contains(QStringLiteral("core.fsmonitor=false")));
    QVERIFY(automatic.output.contains(QStringLiteral("https://***@example.invalid")));
}

void TestTransparency::logKeepsTheLastEntries()
{
    CommandLog *log = CommandLog::instance();
    log->clear();
    QSignalSpy removed(log, &CommandLog::entriesRemoved);
    GitResult result;
    result.started = true;
    result.exitCode = 0;
    result.ok = true;
    for (int i = 0; i < CommandLog::maximumEntries + 5; ++i) {
        log->recordProgram(QString(), QStringLiteral("echo"), {QString::number(i)}, result);
    }
    QCOMPARE(log->count(), CommandLog::maximumEntries);
    QCOMPARE(removed.count(), 5);
    QCOMPARE(log->entry(0).commandLine, QStringLiteral("echo 5"));
    // Long outputs are shortened.
    const QString shortened = CommandLog::displayOutput(QByteArray(CommandLog::maximumOutputBytes + 10, 'x'), QByteArray());
    QVERIFY(shortened.endsWith(QStringLiteral("…")));
    QCOMPARE(CommandLog::displayOutput(QByteArray("a\0b", 3), "erro"), QStringLiteral("a\nb\nerro"));
    log->clear();
    QCOMPARE(log->count(), 0);
}

void TestTransparency::stagingWithOddNames()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    const QList<QByteArray> names{"-começa com traço.txt", "com espaço.txt", "*.txt", "quebra\nde linha.txt"};
    for (const QByteArray &name : names) {
        QVERIFY(writeFile(root + QLatin1Char('/') + QFile::decodeName(name), "x\n"));
    }
    QVERIFY(writeFile(root + QStringLiteral("/outro.txt"), "y\n"));
    // Before the first commit (no HEAD) too.
    QVERIFY(waitFor(m_runner.run(root, StagingOperation::stage(names))).succeeded);
    QByteArray staged = git(root, {QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--name-only"), QStringLiteral("-z")}).out;
    QCOMPARE(staged.count('\0'), 4); // "*.txt" is that file only, not a pattern
    QVERIFY(!staged.contains("outro.txt"));
    QVERIFY(waitFor(m_runner.run(root, StagingOperation::unstage({"-começa com traço.txt", "quebra\nde linha.txt"}))).succeeded);
    staged = git(root, {QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--name-only"), QStringLiteral("-z")}).out;
    QCOMPARE(staged.count('\0'), 2);
    // Unstaging a file that was never staged is harmless.
    QVERIFY(waitFor(m_runner.run(root, StagingOperation::unstage({"outro.txt"}))).succeeded);
}

void TestTransparency::advancedCommitTakesTheStagingArea()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    commitFile(root, QStringLiteral("a.txt"), "1\n");
    writeFile(root + QStringLiteral("/a.txt"), "2\n");
    writeFile(root + QStringLiteral("/b.txt"), "b\n");
    QVERIFY(waitFor(m_runner.run(root, StagingOperation::stage({"a.txt"}))).succeeded);
    writeFile(root + QStringLiteral("/a.txt"), "3\n"); // a change after staging stays out

    CommitOperation::Input input;
    input.mode = CommitOperation::Mode::Advanced;
    input.message = QStringLiteral("só o preparado");
    QVERIFY(waitFor(m_runner.run(root, CommitOperation::commands(input))).succeeded);
    QCOMPARE(out(root, {QStringLiteral("show"), QStringLiteral("HEAD:a.txt")}), QByteArray("2"));
    QCOMPARE(out(root, {QStringLiteral("show"), QStringLiteral("--name-only"), QStringLiteral("--format=")}), QByteArray("a.txt"));
    QCOMPARE(out(root, {QStringLiteral("status"), QStringLiteral("--porcelain")}), QByteArray("M a.txt\n?? b.txt"));
}

void TestTransparency::rebaseWithoutConflicts()
{
    const QString server = m_dir->filePath(QStringLiteral("servidor.git"));
    GIT_OK(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), server});
    const QString local = m_dir->filePath(QStringLiteral("local"));
    const QString other = m_dir->filePath(QStringLiteral("outro"));
    GIT_OK(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, local});
    commitFile(local, QStringLiteral("base.txt"), "base\n");
    GIT_OK(local, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
    GIT_OK(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, other});
    commitFile(other, QStringLiteral("servidor.txt"), "s\n");
    GIT_OK(other, {QStringLiteral("push"), QStringLiteral("-q")});
    commitFile(local, QStringLiteral("meu.txt"), "m\n");

    const ReceiveResult result = receive(m_runner, local, ReceiveFlow::Strategy::Rebase);
    QCOMPARE(result.outcome, ReceiveResult::Outcome::Received);
    // A straight line: the local commit on top of the server's, no merge commit.
    QVERIFY(out(local, {QStringLiteral("rev-list"), QStringLiteral("--merges"), QStringLiteral("HEAD")}).isEmpty());
    QCOMPARE(out(local, {QStringLiteral("log"), QStringLiteral("--format=%s")}), QByteArray("meu.txt\nservidor.txt\nbase.txt"));
}

void TestTransparency::rebaseWithConflicts()
{
    const QString server = m_dir->filePath(QStringLiteral("servidor.git"));
    GIT_OK(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), server});
    const QString local = m_dir->filePath(QStringLiteral("local"));
    const QString other = m_dir->filePath(QStringLiteral("outro"));
    GIT_OK(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, local});
    commitFile(local, QStringLiteral("f.txt"), "base\n");
    GIT_OK(local, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
    GIT_OK(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, other});
    commitFile(other, QStringLiteral("f.txt"), "do servidor\n");
    GIT_OK(other, {QStringLiteral("push"), QStringLiteral("-q")});
    commitFile(local, QStringLiteral("f.txt"), "meu\n");
    const QByteArray before = out(local, {QStringLiteral("rev-parse"), QStringLiteral("HEAD")});

    ReceiveResult result = receive(m_runner, local, ReceiveFlow::Strategy::Rebase);
    QCOMPARE(result.outcome, ReceiveResult::Outcome::Conflicts);
    const QString gitDir = QString::fromUtf8(out(local, {QStringLiteral("rev-parse"), QStringLiteral("--absolute-git-dir")}));
    QCOMPARE(pendingOperation(gitDir), PendingOperation::Rebase);

    // Cancel: back to the commit as it was.
    QVERIFY(waitFor(m_runner.run(local, ConflictOperations::abortRebase())).succeeded);
    QCOMPARE(pendingOperation(gitDir), PendingOperation::None);
    QCOMPARE(out(local, {QStringLiteral("rev-parse"), QStringLiteral("HEAD")}), before);

    // Again, resolved and continued, with no editor.
    result = receive(m_runner, local, ReceiveFlow::Strategy::Rebase);
    QCOMPARE(result.outcome, ReceiveResult::Outcome::Conflicts);
    writeFile(local + QStringLiteral("/f.txt"), "juntos\n");
    QVERIFY(waitFor(m_runner.run(local, ConflictOperations::markResolved("f.txt"))).succeeded);
    const JobOutcome continued = waitFor(m_runner.run(local, ConflictOperations::continueRebase()));
    QVERIFY2(continued.succeeded, continued.last().standardError.constData());
    QCOMPARE(pendingOperation(gitDir), PendingOperation::None);
    QCOMPARE(out(local, {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")}), QByteArray("f.txt"));
    QCOMPARE(out(local, {QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("HEAD")}), QByteArray("3"));
    QVERIFY(out(local, {QStringLiteral("rev-list"), QStringLiteral("--merges"), QStringLiteral("HEAD")}).isEmpty());
}

void TestTransparency::rebaseRefusesUnrecordedChanges()
{
    const QString server = m_dir->filePath(QStringLiteral("servidor.git"));
    GIT_OK(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), server});
    const QString local = m_dir->filePath(QStringLiteral("local"));
    const QString other = m_dir->filePath(QStringLiteral("outro"));
    GIT_OK(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, local});
    commitFile(local, QStringLiteral("f.txt"), "base\n");
    GIT_OK(local, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
    GIT_OK(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, other});
    commitFile(other, QStringLiteral("s.txt"), "s\n");
    GIT_OK(other, {QStringLiteral("push"), QStringLiteral("-q")});
    commitFile(local, QStringLiteral("m.txt"), "m\n");
    writeFile(local + QStringLiteral("/f.txt"), "não registrado\n");

    const ReceiveResult result = receive(m_runner, local, ReceiveFlow::Strategy::Rebase);
    QCOMPARE(result.outcome, ReceiveResult::Outcome::LocalChangesInTheWay);
    // Nothing stashed behind the user's back.
    QVERIFY(out(local, {QStringLiteral("stash"), QStringLiteral("list")}).isEmpty());
    QCOMPARE(out(local, {QStringLiteral("status"), QStringLiteral("--porcelain")}), QByteArray("M f.txt"));
}

QTEST_GUILESS_MAIN(TestTransparency)

#include "tst_transparency.moc"

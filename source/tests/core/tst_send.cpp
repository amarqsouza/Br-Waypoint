#include "operations/sendflow.h"
#include "testsupport.h"

using namespace Waypoint;
using namespace TestSupport;

namespace
{
struct Prepared {
    bool ready = false;
    SendTarget target;
    QList<SendWarning> warnings;
    bool finished = false;
    SendResult result;
};

Prepared prepare(SendFlow &flow)
{
    Prepared outcome;
    QObject::connect(&flow, &SendFlow::prepared, &flow, [&outcome](const SendTarget &target, const QList<SendWarning> &warnings) {
        outcome.ready = true;
        outcome.target = target;
        outcome.warnings = warnings;
    });
    QObject::connect(&flow, &SendFlow::finished, &flow, [&outcome](const SendResult &result) {
        outcome.finished = true;
        outcome.result = result;
    });
    flow.prepare();
    (void)QTest::qWaitFor(
        [&outcome] {
            return outcome.ready || outcome.finished;
        },
        60000);
    QObject::disconnect(&flow, nullptr, &flow, nullptr);
    return outcome;
}

SendResult send(SendFlow &flow)
{
    SendResult result;
    bool done = false;
    QObject::connect(&flow, &SendFlow::finished, &flow, [&](const SendResult &finished) {
        result = finished;
        done = true;
    });
    flow.send();
    (void)QTest::qWaitFor(
        [&done] {
            return done;
        },
        60000);
    QObject::disconnect(&flow, nullptr, &flow, nullptr);
    return result;
}

void writeHook(const QString &server, const QByteArray &script)
{
    const QString hook = server + QStringLiteral("/hooks/pre-receive");
    writeFile(hook, "#!/bin/sh\n" + script);
    QFile::setPermissions(hook, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}
} // namespace

/** Step 2 of "Enviar" and the send errors of specs.md, seção 9. */
class TestSend : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void withoutServerCommitsOrBranch();
    void firstSendCreatesBranchAndUpstream();
    void warnsAboutHistoryBeingSent();
    void serverAheadIsDetected();
    void serverCreatedWithItsOwnFiles();
    void rejectionAfterPreparing();
    void serverRefusal();
    void largeFileRefusal();
    void repositoryNotFound();
    void credentialsNeverShow();
    void cancelWhilePreparing();

private:
    QString makeServer(const QString &name);
    QString makeClone(const QString &server, const QString &name);
    void commitFile(const QString &root, const QString &file, const QByteArray &content);

    QTemporaryDir m_home;
    std::unique_ptr<QTemporaryDir> m_dir;
    GitRunner m_runner;
};

void TestSend::initTestCase()
{
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
}

void TestSend::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
}

QString TestSend::makeServer(const QString &name)
{
    const QString server = m_dir->filePath(name);
    git(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), server});
    return server;
}

QString TestSend::makeClone(const QString &server, const QString &name)
{
    const QString clone = m_dir->filePath(name);
    git(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, clone});
    return clone;
}

void TestSend::commitFile(const QString &root, const QString &file, const QByteArray &content)
{
    writeFile(root + QLatin1Char('/') + file, content);
    git(root, {QStringLiteral("add"), QStringLiteral("-A")});
    git(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), file});
}

void TestSend::withoutServerCommitsOrBranch()
{
    const QString root = m_dir->filePath(QStringLiteral("local"));
    QDir().mkpath(root);
    GIT_OK(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    SendFlow flow(&m_runner, root);

    QCOMPARE(prepare(flow).result.outcome, SendResult::Outcome::NoCommits);

    commitFile(root, QStringLiteral("a.txt"), "a\n");
    QCOMPARE(prepare(flow).result.outcome, SendResult::Outcome::NoServer);

    GIT_OK(root, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("--detach")});
    QCOMPARE(prepare(flow).result.outcome, SendResult::Outcome::NoBranch);
}

void TestSend::firstSendCreatesBranchAndUpstream()
{
    const QString server = makeServer(QStringLiteral("servidor.git"));
    const QString root = m_dir->filePath(QStringLiteral("meu"));
    QDir().mkpath(root);
    GIT_OK(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    commitFile(root, QStringLiteral("a.txt"), "a\n");
    commitFile(root, QStringLiteral("b.txt"), "b\n");
    GIT_OK(root, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), server});

    SendFlow flow(&m_runner, root);
    const Prepared prepared = prepare(flow);
    QVERIFY(prepared.ready);
    QCOMPARE(prepared.target.remote, QStringLiteral("origin"));
    QCOMPARE(prepared.target.branch, QStringLiteral("main"));
    QCOMPARE(prepared.target.remoteRef, QStringLiteral("refs/heads/main"));
    QCOMPARE(prepared.target.remoteUrl, server);
    QVERIFY(prepared.target.setsUpstream);
    QVERIFY(prepared.target.newBranchOnServer);
    QCOMPARE(prepared.target.commitsToSend, 2);
    QVERIFY(prepared.warnings.isEmpty());
    QVERIFY(SendFlow::pushArguments(prepared.target).contains(QStringLiteral("-u")));

    const SendResult result = send(flow);
    QCOMPARE(result.outcome, SendResult::Outcome::Sent);
    QCOMPARE(result.push.refs.constFirst().outcome, PushRefStatus::Outcome::NewRef);

    // The branch now has its counterpart on the server: nothing more to send.
    const Prepared again = prepare(flow);
    QCOMPARE(again.result.outcome, SendResult::Outcome::NothingToSend);
    QCOMPARE(QString::fromUtf8(git(root, {QStringLiteral("rev-parse"), QStringLiteral("--abbrev-ref"), QStringLiteral("@{u}")}).out).trimmed(),
             QStringLiteral("origin/main"));
}

void TestSend::warnsAboutHistoryBeingSent()
{
    const QString server = makeServer(QStringLiteral("servidor.git"));
    const QString root = makeClone(server, QStringLiteral("meu"));
    commitFile(root, QStringLiteral("leia-me.txt"), "oi\n");
    GIT_OK(root, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("main")});

    // A secret and two big files, committed and then removed: still in the history being sent.
    commitFile(root, QStringLiteral(".env"), "SENHA=123\n");
    QFile big(root + QStringLiteral("/grande.bin"));
    QVERIFY(big.open(QIODevice::WriteOnly) && big.resize(60LL * 1024 * 1024));
    big.close();
    QFile huge(root + QStringLiteral("/enorme.bin"));
    QVERIFY(huge.open(QIODevice::WriteOnly) && huge.resize(110LL * 1024 * 1024));
    huge.close();
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("grandes")});
    GIT_OK(root, {QStringLiteral("rm"), QStringLiteral("-q"), QStringLiteral(".env"), QStringLiteral("grande.bin"), QStringLiteral("enorme.bin")});
    GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("removidos")});

    SendFlow flow(&m_runner, root);
    const Prepared prepared = prepare(flow);
    QVERIFY(prepared.ready);
    QVERIFY(!prepared.target.setsUpstream);
    QCOMPARE(prepared.target.commitsToSend, 3);
    QCOMPARE(prepared.warnings.size(), 3);
    for (const SendWarning &warning : prepared.warnings) {
        if (warning.path == QLatin1String(".env")) {
            QVERIFY(warning.secretName);
        } else if (warning.path == QLatin1String("grande.bin")) {
            QVERIFY(warning.isLarge() && !warning.isRefused());
        } else {
            QCOMPARE(warning.path, QStringLiteral("enorme.bin"));
            QVERIFY(warning.isRefused());
        }
    }
}

void TestSend::serverAheadIsDetected()
{
    const QString server = makeServer(QStringLiteral("servidor.git"));
    const QString mine = makeClone(server, QStringLiteral("meu"));
    commitFile(mine, QStringLiteral("a.txt"), "a\n");
    GIT_OK(mine, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
    const QString theirs = makeClone(server, QStringLiteral("outro"));
    commitFile(theirs, QStringLiteral("b.txt"), "b\n");
    GIT_OK(theirs, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("main")});
    commitFile(mine, QStringLiteral("c.txt"), "c\n");

    SendFlow flow(&m_runner, mine);
    const Prepared prepared = prepare(flow);
    QVERIFY(prepared.finished);
    QCOMPARE(prepared.result.outcome, SendResult::Outcome::BehindServer);
}

void TestSend::serverCreatedWithItsOwnFiles()
{
    // As on GitHub with "Add a README file" checked (specs.md, seção 7.2.4).
    const QString server = makeServer(QStringLiteral("servidor.git"));
    const QString theirs = makeClone(server, QStringLiteral("criado-no-site"));
    commitFile(theirs, QStringLiteral("README.md"), "# remoto\n");
    GIT_OK(theirs, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("main")});

    const QString mine = m_dir->filePath(QStringLiteral("meu"));
    QDir().mkpath(mine);
    GIT_OK(mine, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    commitFile(mine, QStringLiteral("notas.txt"), "local\n");
    GIT_OK(mine, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), server});

    SendFlow flow(&m_runner, mine);
    QCOMPARE(prepare(flow).result.outcome, SendResult::Outcome::UnrelatedHistories);
}

void TestSend::rejectionAfterPreparing()
{
    const QString server = makeServer(QStringLiteral("servidor.git"));
    const QString mine = makeClone(server, QStringLiteral("meu"));
    commitFile(mine, QStringLiteral("a.txt"), "a\n");
    GIT_OK(mine, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
    commitFile(mine, QStringLiteral("b.txt"), "b\n");

    SendFlow flow(&m_runner, mine);
    QVERIFY(prepare(flow).ready);

    // Someone sends between preparing and sending.
    const QString theirs = makeClone(server, QStringLiteral("outro"));
    commitFile(theirs, QStringLiteral("c.txt"), "c\n");
    GIT_OK(theirs, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("main")});

    const SendResult result = send(flow);
    QCOMPARE(result.outcome, SendResult::Outcome::BehindServer);
    QVERIFY(result.push.hasRejection(PushRefStatus::Rejection::FetchFirst) || result.push.hasRejection(PushRefStatus::Rejection::NonFastForward));
}

void TestSend::serverRefusal()
{
    const QString server = makeServer(QStringLiteral("servidor.git"));
    const QString mine = makeClone(server, QStringLiteral("meu"));
    commitFile(mine, QStringLiteral("a.txt"), "a\n");
    writeHook(server, "echo 'A ramificação main é protegida.' >&2\nexit 1\n");

    SendFlow flow(&m_runner, mine);
    QVERIFY(prepare(flow).ready);
    const SendResult result = send(flow);
    QCOMPARE(result.outcome, SendResult::Outcome::ServerRejected);
    QVERIFY2(result.serverMessage.contains(QStringLiteral("A ramificação main é protegida.")), qPrintable(result.serverMessage));
}

void TestSend::largeFileRefusal()
{
    const QString server = makeServer(QStringLiteral("servidor.git"));
    const QString mine = makeClone(server, QStringLiteral("meu"));
    commitFile(mine, QStringLiteral("a.txt"), "a\n");
    // What GitHub answers to a file over 100 MB.
    writeHook(server,
              "echo 'error: File videos/aula.mp4 is 120.50 MB; this exceeds GitHub'\"'\"'s file size limit of 100.00 MB' >&2\n"
              "echo 'error: GH001: Large files detected.' >&2\nexit 1\n");

    SendFlow flow(&m_runner, mine);
    QVERIFY(prepare(flow).ready);
    const SendResult result = send(flow);
    QCOMPARE(result.outcome, SendResult::Outcome::LargeFileRefused);
    QCOMPARE(result.refusedFile, QStringLiteral("videos/aula.mp4"));
}

void TestSend::repositoryNotFound()
{
    const QString mine = m_dir->filePath(QStringLiteral("meu"));
    QDir().mkpath(mine);
    GIT_OK(mine, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    commitFile(mine, QStringLiteral("a.txt"), "a\n");
    GIT_OK(mine, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), m_dir->filePath(QStringLiteral("nao-existe.git"))});

    SendFlow flow(&m_runner, mine);
    const Prepared prepared = prepare(flow);
    QCOMPARE(prepared.result.outcome, SendResult::Outcome::Failed);
    QCOMPARE(prepared.result.failure, GitFailure::RepositoryNotFound);
    QVERIFY(!prepared.result.details.isEmpty());
}

void TestSend::credentialsNeverShow()
{
    // specs.md, P3 and seção 17.1: no credential in arguments, messages or display.
    const QString mine = m_dir->filePath(QStringLiteral("meu"));
    QDir().mkpath(mine);
    GIT_OK(mine, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    commitFile(mine, QStringLiteral("a.txt"), "a\n");
    // Port 9 on this computer: refused at once, no network involved.
    GIT_OK(mine, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), QStringLiteral("https://ana:segredo123@127.0.0.1:9/repo.git")});

    QStringList executed;
    connect(&m_runner, &GitRunner::commandFinished, this, [&executed](const QString &, const GitCommand &, const GitResult &result) {
        executed << result.executedArguments.join(QLatin1Char(' '));
    });
    SendFlow flow(&m_runner, mine);
    const Prepared prepared = prepare(flow);
    disconnect(&m_runner, &GitRunner::commandFinished, this, nullptr);

    QCOMPARE(prepared.result.outcome, SendResult::Outcome::Failed);
    QCOMPARE(prepared.result.failure, GitFailure::NetworkUnreachable);
    QCOMPARE(prepared.result.target.remoteUrl, QStringLiteral("https://***@127.0.0.1:9/repo.git"));
    QVERIFY(!prepared.result.details.contains(QStringLiteral("segredo123")));
    QVERIFY(!executed.isEmpty());
    for (const QString &arguments : std::as_const(executed)) {
        QVERIFY2(!arguments.contains(QStringLiteral("segredo123")), qPrintable(arguments));
    }
    SendTarget target;
    target.remote = QStringLiteral("origin");
    target.branch = QStringLiteral("main");
    target.remoteRef = QStringLiteral("refs/heads/main");
    QVERIFY(!SendFlow::pushArguments(target).join(QLatin1Char(' ')).contains(QStringLiteral("://")));
}

void TestSend::cancelWhilePreparing()
{
    const QString server = makeServer(QStringLiteral("servidor.git"));
    const QString mine = makeClone(server, QStringLiteral("meu"));
    commitFile(mine, QStringLiteral("a.txt"), "a\n");

    SendFlow flow(&m_runner, mine);
    SendResult result;
    bool done = false;
    connect(&flow, &SendFlow::finished, this, [&](const SendResult &finished) {
        result = finished;
        done = true;
    });
    flow.prepare();
    flow.cancel();
    QVERIFY(QTest::qWaitFor([&done] {
        return done;
    }));
    QCOMPARE(result.outcome, SendResult::Outcome::Canceled);
    QVERIFY(!flow.isBusy());
}

QTEST_GUILESS_MAIN(TestSend)

#include "tst_send.moc"

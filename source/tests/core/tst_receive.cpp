#include "operations/conflicts.h"
#include "operations/receiveflow.h"
#include "operations/statusoperation.h"
#include "testsupport.h"

using namespace Waypoint;
using namespace TestSupport;

namespace
{
ReceiveResult receive(GitRunner &runner, const QString &root, bool joinUnrelated = false)
{
    ReceiveFlow flow(&runner, root);
    ReceiveResult result;
    bool done = false;
    QObject::connect(&flow, &ReceiveFlow::finished, &flow, [&](const ReceiveResult &finished) {
        result = finished;
        done = true;
    });
    flow.start(joinUnrelated);
    (void)QTest::qWaitFor(
        [&done] {
            return done;
        },
        60000);
    return result;
}
} // namespace

/** "Receber" (specs.md, seções 7.4 e 9). */
class TestReceive : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void withoutServerOrBranch();
    void nothingOnServerAndUpToDate();
    void fastForward();
    void mergeOfDivergedWork();
    void conflictsStopTheMerge();
    void localChangesInTheWay();
    void untrackedFileInTheWay();
    void unrelatedHistoriesNeedAYes();
    void emptyRepositoryReceives();

private:
    QString clone(const QString &name);
    void commitFile(const QString &root, const QString &file, const QByteArray &content, bool push = false);

    QTemporaryDir m_home;
    std::unique_ptr<QTemporaryDir> m_dir;
    GitRunner m_runner;
    QString m_server;
};

void TestReceive::initTestCase()
{
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
}

void TestReceive::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    m_server = m_dir->filePath(QStringLiteral("servidor.git"));
    GIT_OK(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), m_server});
}

QString TestReceive::clone(const QString &name)
{
    const QString path = m_dir->filePath(name);
    git(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), m_server, path});
    return path;
}

void TestReceive::commitFile(const QString &root, const QString &file, const QByteArray &content, bool push)
{
    writeFile(root + QLatin1Char('/') + file, content);
    git(root, {QStringLiteral("add"), QStringLiteral("-A")});
    git(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), file});
    if (push) {
        git(root, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
    }
}

void TestReceive::withoutServerOrBranch()
{
    const QString root = m_dir->filePath(QStringLiteral("local"));
    QDir().mkpath(root);
    GIT_OK(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    commitFile(root, QStringLiteral("a.txt"), "a\n");
    QCOMPARE(receive(m_runner, root).outcome, ReceiveResult::Outcome::NoServer);
    GIT_OK(root, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("--detach")});
    QCOMPARE(receive(m_runner, root).outcome, ReceiveResult::Outcome::NoBranch);
}

void TestReceive::nothingOnServerAndUpToDate()
{
    const QString mine = clone(QStringLiteral("meu"));
    commitFile(mine, QStringLiteral("a.txt"), "a\n");
    QCOMPARE(receive(m_runner, mine).outcome, ReceiveResult::Outcome::NothingOnServer);
    GIT_OK(mine, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
    QCOMPARE(receive(m_runner, mine).outcome, ReceiveResult::Outcome::AlreadyUpToDate);
}

void TestReceive::fastForward()
{
    const QString mine = clone(QStringLiteral("meu"));
    commitFile(mine, QStringLiteral("a.txt"), "a\n", true);
    const QString theirs = clone(QStringLiteral("outro"));
    commitFile(theirs, QStringLiteral("b.txt"), "b\n", true);
    commitFile(theirs, QStringLiteral("c.txt"), "c\n", true);

    const ReceiveResult result = receive(m_runner, mine);
    QCOMPARE(result.outcome, ReceiveResult::Outcome::Received);
    QCOMPARE(result.received, 2);
    QCOMPARE(result.remote, QStringLiteral("origin"));
    QVERIFY(QFile::exists(mine + QStringLiteral("/c.txt")));
}

void TestReceive::mergeOfDivergedWork()
{
    const QString mine = clone(QStringLiteral("meu"));
    commitFile(mine, QStringLiteral("a.txt"), "a\n", true);
    const QString theirs = clone(QStringLiteral("outro"));
    commitFile(theirs, QStringLiteral("b.txt"), "b\n", true);
    commitFile(mine, QStringLiteral("c.txt"), "c\n");

    QCOMPARE(receive(m_runner, mine).outcome, ReceiveResult::Outcome::Received);
    // A merge commit, with git's own message and no editor.
    const QByteArray parents = git(mine, {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%P")}).out.trimmed();
    QCOMPARE(parents.split(' ').size(), 2);
    QVERIFY(QFile::exists(mine + QStringLiteral("/b.txt")));
}

void TestReceive::conflictsStopTheMerge()
{
    const QString mine = clone(QStringLiteral("meu"));
    commitFile(mine, QStringLiteral("a.txt"), "base\n", true);
    const QString theirs = clone(QStringLiteral("outro"));
    commitFile(theirs, QStringLiteral("a.txt"), "deles\n", true);
    commitFile(mine, QStringLiteral("a.txt"), "meu\n");

    QCOMPARE(receive(m_runner, mine).outcome, ReceiveResult::Outcome::Conflicts);
    QVERIFY(QFile::exists(mine + QStringLiteral("/.git/MERGE_HEAD")));
    const QList<ConflictEntry> conflicts =
        conflictsFrom(StatusOperation::parse(waitFor(m_runner.run(mine, StatusOperation::command())).last()));
    QCOMPARE(conflicts.size(), 1);
    QCOMPARE(conflicts.constFirst().path, QStringLiteral("a.txt"));
    QCOMPARE(conflicts.constFirst().kind, ConflictEntry::Kind::BothModified);
}

void TestReceive::localChangesInTheWay()
{
    const QString mine = clone(QStringLiteral("meu"));
    commitFile(mine, QStringLiteral("a.txt"), "base\n", true);
    const QString theirs = clone(QStringLiteral("outro"));
    commitFile(theirs, QStringLiteral("a.txt"), "deles\n", true);
    QVERIFY(writeFile(mine + QStringLiteral("/a.txt"), "não registrado\n"));

    const ReceiveResult result = receive(m_runner, mine);
    QCOMPARE(result.outcome, ReceiveResult::Outcome::LocalChangesInTheWay);
    QCOMPARE(result.files, QStringList{QStringLiteral("a.txt")});
    // Nothing was touched.
    QVERIFY(!QFile::exists(mine + QStringLiteral("/.git/MERGE_HEAD")));
    QFile file(mine + QStringLiteral("/a.txt"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("não registrado\n"));
}

void TestReceive::untrackedFileInTheWay()
{
    const QString mine = clone(QStringLiteral("meu"));
    commitFile(mine, QStringLiteral("a.txt"), "a\n", true);
    const QString theirs = clone(QStringLiteral("outro"));
    commitFile(theirs, QStringLiteral("novo.txt"), "deles\n", true);
    QVERIFY(writeFile(mine + QStringLiteral("/novo.txt"), "meu, não registrado\n"));

    const ReceiveResult result = receive(m_runner, mine);
    QCOMPARE(result.outcome, ReceiveResult::Outcome::UntrackedInTheWay);
    QCOMPARE(result.files, QStringList{QStringLiteral("novo.txt")});
}

void TestReceive::unrelatedHistoriesNeedAYes()
{
    // The server was created with a README (as on GitHub with "Add a README file").
    const QString theirs = clone(QStringLiteral("criado-no-site"));
    commitFile(theirs, QStringLiteral("README.md"), "# remoto\n", true);

    const QString mine = m_dir->filePath(QStringLiteral("meu"));
    QDir().mkpath(mine);
    GIT_OK(mine, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    commitFile(mine, QStringLiteral("notas.txt"), "local\n");
    GIT_OK(mine, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), m_server});

    QCOMPARE(receive(m_runner, mine).outcome, ReceiveResult::Outcome::UnrelatedHistories);
    QVERIFY(!QFile::exists(mine + QStringLiteral("/README.md")));

    // "Juntar com o conteúdo do servidor".
    QCOMPARE(receive(m_runner, mine, true).outcome, ReceiveResult::Outcome::Received);
    QVERIFY(QFile::exists(mine + QStringLiteral("/README.md")));
    QVERIFY(QFile::exists(mine + QStringLiteral("/notas.txt")));
    QCOMPARE(git(mine, {QStringLiteral("rev-parse"), QStringLiteral("--abbrev-ref"), QStringLiteral("@{u}")}).out.trimmed(), QByteArray("origin/main"));
}

void TestReceive::emptyRepositoryReceives()
{
    const QString theirs = clone(QStringLiteral("outro"));
    commitFile(theirs, QStringLiteral("a.txt"), "a\n", true);

    const QString mine = m_dir->filePath(QStringLiteral("vazio"));
    QDir().mkpath(mine);
    GIT_OK(mine, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    GIT_OK(mine, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), m_server});

    const ReceiveResult result = receive(m_runner, mine);
    QCOMPARE(result.outcome, ReceiveResult::Outcome::Received);
    QCOMPARE(result.received, 1);
    QVERIFY(QFile::exists(mine + QStringLiteral("/a.txt")));
}

QTEST_GUILESS_MAIN(TestReceive)

#include "tst_receive.moc"

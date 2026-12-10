#include "operations/statusoperation.h"
#include "parsers/logparser.h"
#include "parsers/pushparser.h"
#include "parsers/statusparser.h"
#include "testsupport.h"

using namespace Waypoint;
using namespace TestSupport;

namespace
{
QByteArray nul(std::initializer_list<QByteArray> records)
{
    QByteArray output;
    for (const QByteArray &record : records) {
        output += record;
        output += '\0';
    }
    return output;
}

const StatusEntry *find(const RepositoryStatus &status, const QString &path)
{
    for (const StatusEntry &entry : status.entries) {
        if (entry.path == path) {
            return &entry;
        }
    }
    return nullptr;
}
} // namespace

/** Parsers of the core (specs.md, seções 5.2 e 17.1). */
class TestParsers : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();

    void statusSynthetic();
    void statusUnknownRecordsAreIgnored();
    void statusOfRealRepositoryWithDifficultNames();
    void statusOfRepositoryWithoutCommits();
    void statusAheadBehindAndDetached();

    void logOfRealRepository();
    void logPagesAndFollow();

    void pushSynthetic();
    void pushAgainstRealServer();

private:
    RepositoryStatus status(const QString &root);

    QTemporaryDir m_home;
    GitRunner m_runner;
};

void TestParsers::initTestCase()
{
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
}

RepositoryStatus TestParsers::status(const QString &root)
{
    const JobOutcome outcome = waitFor(m_runner.run(root, StatusOperation::command()));
    return StatusOperation::parse(outcome.last());
}

void TestParsers::statusSynthetic()
{
    const QByteArray output = nul({
        "# branch.oid 1234567890abcdef1234567890abcdef12345678",
        "# branch.head feature/ção",
        "# branch.upstream origin/feature/ção",
        "# branch.ab +3 -1",
        "1 .M N... 100644 100644 100644 aaaa bbbb com espaço.txt",
        "1 A. N... 000000 100644 100644 0000 cccc -traço",
        "2 R. N... 100644 100644 100644 dddd dddd R100 novo nome.txt",
        "velho nome.txt",
        "u UU N... 100644 100644 100644 100644 e1 e2 e3 conflito.txt",
        "1 .M SC.. 160000 160000 160000 ffff ffff sub",
        "? quebra\nde linha.txt",
        "! build/",
    });

    const RepositoryStatus status = parseStatusPorcelainV2(output);
    QVERIFY(status.valid);
    QCOMPARE(status.branch.oid, QStringLiteral("1234567890abcdef1234567890abcdef12345678"));
    QCOMPARE(status.branch.head, QStringLiteral("feature/ção"));
    QCOMPARE(status.branch.upstream, QStringLiteral("origin/feature/ção"));
    QVERIFY(status.branch.hasAheadBehind);
    QCOMPARE(status.branch.ahead, 3);
    QCOMPARE(status.branch.behind, 1);
    QCOMPARE(status.entries.size(), 7);

    const StatusEntry &modified = status.entries.at(0);
    QCOMPARE(modified.path, QStringLiteral("com espaço.txt"));
    QCOMPARE(modified.index, '.');
    QCOMPARE(modified.workTree, 'M');
    QVERIFY(modified.hasWorkTreeChange());
    QVERIFY(!modified.isStaged());

    QCOMPARE(status.entries.at(1).path, QStringLiteral("-traço"));
    QVERIFY(status.entries.at(1).isNew());

    const StatusEntry &renamed = status.entries.at(2);
    QCOMPARE(renamed.kind, StatusEntry::Kind::Renamed);
    QCOMPARE(renamed.path, QStringLiteral("novo nome.txt"));
    QCOMPARE(renamed.originalPath, QStringLiteral("velho nome.txt"));
    QCOMPARE(renamed.score, 100);

    QVERIFY(status.entries.at(3).isConflicted());
    QCOMPARE(status.entries.at(3).path, QStringLiteral("conflito.txt"));

    QVERIFY(status.entries.at(4).submodule);
    QVERIFY(status.entries.at(4).submoduleCommitChanged);
    QVERIFY(!status.entries.at(4).submoduleModified);

    QCOMPARE(status.entries.at(5).path, QStringLiteral("quebra\nde linha.txt"));
    QVERIFY(status.entries.at(5).isUntracked());
    QCOMPARE(status.entries.at(6).path, QStringLiteral("build/"));
    QVERIFY(status.entries.at(6).isIgnored());
}

void TestParsers::statusUnknownRecordsAreIgnored()
{
    const RepositoryStatus status = parseStatusPorcelainV2(nul({"# stash 2", "x something new", "1 short", "? ok.txt"}));
    QCOMPARE(status.entries.size(), 1);
    QCOMPARE(status.entries.constFirst().path, QStringLiteral("ok.txt"));
}

void TestParsers::statusOfRealRepositoryWithDifficultNames()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString root = dir.path();
    GIT_OK(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});

    // A conflict first, while the work tree is clean.
    QVERIFY(writeFile(root + QStringLiteral("/conflito.txt"), "base\n"));
    for (const char *name : {"modificado.txt", "apagado.txt", "velho.txt"}) {
        QVERIFY(writeFile(root + QLatin1Char('/') + QLatin1String(name), QByteArray("conteúdo de ") + name + '\n'));
    }
    QVERIFY(writeFile(root + QStringLiteral("/.gitignore"), "build/\n"));
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("base")});
    GIT_OK(root, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("outro")});
    QVERIFY(writeFile(root + QStringLiteral("/conflito.txt"), "do outro lado\n"));
    GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-am"), QStringLiteral("outro")});
    GIT_OK(root, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("main")});
    QVERIFY(writeFile(root + QStringLiteral("/conflito.txt"), "deste lado\n"));
    GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-am"), QStringLiteral("main")});
    QCOMPARE(git(root, {QStringLiteral("merge"), QStringLiteral("-q"), QStringLiteral("--no-edit"), QStringLiteral("outro")}).exitCode, 1);

    // Every kind of change, with names that break naive parsers (specs.md, P5).
    QVERIFY(writeFile(root + QStringLiteral("/modificado.txt"), "mudou\n"));
    QVERIFY(QFile::remove(root + QStringLiteral("/apagado.txt")));
    GIT_OK(root, {QStringLiteral("mv"), QStringLiteral("--"), QStringLiteral("velho.txt"), QStringLiteral("novo nome.txt")});
    QVERIFY(writeFile(root + QStringLiteral("/preparado.txt"), "novo\n"));
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("--"), QStringLiteral("preparado.txt")});
    const QStringList untracked{QStringLiteral("a b.txt"), QStringLiteral("-traço.txt"), QStringLiteral("ção ü 日本.txt"), QStringLiteral("quebra\nlinha.txt")};
    for (const QString &name : untracked) {
        QVERIFY(writeFile(root + QLatin1Char('/') + name, "x\n"));
    }
    QVERIFY(writeFile(root + QStringLiteral("/build/saida.o"), "binário\n"));

    const RepositoryStatus result = status(root);
    QVERIFY(result.valid);
    QCOMPARE(result.branch.head, QStringLiteral("main"));

    for (const QString &name : untracked) {
        const StatusEntry *entry = find(result, name);
        QVERIFY2(entry, qPrintable(name));
        QVERIFY(entry->isUntracked());
        QVERIFY(entry->isNew());
    }
    QVERIFY(find(result, QStringLiteral("modificado.txt"))->hasWorkTreeChange());
    QVERIFY(find(result, QStringLiteral("apagado.txt"))->isDeleted());
    const StatusEntry *renamed = find(result, QStringLiteral("novo nome.txt"));
    QVERIFY(renamed);
    QCOMPARE(renamed->kind, StatusEntry::Kind::Renamed);
    QCOMPARE(renamed->originalPath, QStringLiteral("velho.txt"));
    QVERIFY(find(result, QStringLiteral("preparado.txt"))->isStaged());
    QVERIFY(find(result, QStringLiteral("conflito.txt"))->isConflicted());
    QVERIFY(find(result, QStringLiteral("build/"))->isIgnored());
    QVERIFY(!find(result, QStringLiteral("build/saida.o")));
}

void TestParsers::statusOfRepositoryWithoutCommits()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    GIT_OK(dir.path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    QVERIFY(writeFile(dir.filePath(QStringLiteral("primeiro.txt")), "a\n"));

    const RepositoryStatus result = status(dir.path());
    QVERIFY(result.valid);
    QVERIFY(result.branch.initial);
    QVERIFY(result.branch.oid.isEmpty());
    QCOMPARE(result.branch.head, QStringLiteral("main"));
    QVERIFY(result.branch.upstream.isEmpty());
    QCOMPARE(result.entries.size(), 1);
}

void TestParsers::statusAheadBehindAndDetached()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString server = dir.filePath(QStringLiteral("servidor.git"));
    const QString clone = dir.filePath(QStringLiteral("clone"));
    GIT_OK(dir.path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), server});
    GIT_OK(dir.path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, clone});
    QVERIFY(writeFile(clone + QStringLiteral("/a.txt"), "a\n"));
    GIT_OK(clone, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(clone, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("um")});
    GIT_OK(clone, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
    QVERIFY(writeFile(clone + QStringLiteral("/b.txt"), "b\n"));
    GIT_OK(clone, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(clone, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("dois")});

    RepositoryStatus result = status(clone);
    QCOMPARE(result.branch.upstream, QStringLiteral("origin/main"));
    QVERIFY(result.branch.hasAheadBehind);
    QCOMPARE(result.branch.ahead, 1);
    QCOMPARE(result.branch.behind, 0);

    GIT_OK(clone, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("--detach")});
    result = status(clone);
    QVERIFY(result.branch.detached);
    QVERIFY(result.branch.head.isEmpty());
}

void TestParsers::logOfRealRepository()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString root = dir.path();
    GIT_OK(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "1\n"));
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("Primeiro registro")});
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "2\n"));
    GIT_OK(root,
           {QStringLiteral("commit"),
            QStringLiteral("-q"),
            QStringLiteral("-a"),
            QStringLiteral("--author=Ana Ção <ana@example.invalid>"),
            QStringLiteral("-F"),
            QStringLiteral("-")},
           "Título com acentuação\n\nDetalhe na linha 1\nDetalhe na linha 2\n\n\n");

    const JobOutcome outcome = waitFor(m_runner.run(root, GitCommand::user(logArguments(0, 50))));
    QVERIFY(outcome.succeeded);
    const QList<CommitInfo> commits = parseLog(outcome.last().standardOutput);
    QCOMPARE(commits.size(), 2);

    const CommitInfo &newest = commits.at(0);
    QCOMPARE(newest.subject, QStringLiteral("Título com acentuação"));
    QCOMPARE(newest.body, QStringLiteral("Detalhe na linha 1\nDetalhe na linha 2"));
    QCOMPARE(newest.authorName, QStringLiteral("Ana Ção"));
    QCOMPARE(newest.authorEmail, QStringLiteral("ana@example.invalid"));
    QCOMPARE(newest.parents.size(), 1);
    QCOMPARE(newest.parents.constFirst(), commits.at(1).hash);
    QVERIFY(qAbs(newest.authorDate.secsTo(QDateTime::currentDateTime())) < 300);

    const CommitInfo &root_ = commits.at(1);
    QCOMPARE(root_.subject, QStringLiteral("Primeiro registro"));
    QVERIFY(root_.body.isEmpty());
    QVERIFY(root_.parents.isEmpty());
    QCOMPARE(root_.hash.size(), 40);

    QVERIFY(parseLog(QByteArray()).isEmpty());
}

void TestParsers::logPagesAndFollow()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString root = dir.path();
    GIT_OK(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    for (int i = 1; i <= 5; ++i) {
        QVERIFY(writeFile(root + QStringLiteral("/-arquivo antigo.txt"), QByteArray::number(i) + "\nlinha fixa para a renomeação ser detectada\n"));
        GIT_OK(root, {QStringLiteral("add"), QStringLiteral("-A")});
        GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("registro %1").arg(i)});
    }
    GIT_OK(root, {QStringLiteral("mv"), QStringLiteral("--"), QStringLiteral("-arquivo antigo.txt"), QStringLiteral("novo nome.txt")});
    GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("renomeado")});

    const QList<CommitInfo> page = parseLog(waitFor(m_runner.run(root, GitCommand::user(logArguments(2, 2)))).last().standardOutput);
    QCOMPARE(page.size(), 2);
    QCOMPARE(page.at(0).subject, QStringLiteral("registro 4"));
    QCOMPARE(page.at(1).subject, QStringLiteral("registro 3"));

    const QList<CommitInfo> followed =
        parseLog(waitFor(m_runner.run(root, GitCommand::user(logArguments(0, 50, QStringLiteral("novo nome.txt"), true)))).last().standardOutput);
    QCOMPARE(followed.size(), 6);
    const QList<CommitInfo> unfollowed =
        parseLog(waitFor(m_runner.run(root, GitCommand::user(logArguments(0, 50, QStringLiteral("novo nome.txt"), false)))).last().standardOutput);
    QCOMPARE(unfollowed.size(), 1);
}

void TestParsers::pushSynthetic()
{
    const QByteArray output("To https://user:secret@example.invalid/repo.git\n"
                            " \trefs/heads/a:refs/heads/a\t1111111..2222222\n"
                            "+\trefs/heads/b:refs/heads/b\t3333333...4444444 (forced update)\n"
                            "*\trefs/heads/c:refs/heads/c\t[new branch]\n"
                            "=\trefs/heads/d:refs/heads/d\t[up to date]\n"
                            "!\trefs/heads/e:refs/heads/e\t[rejected] (fetch first)\n"
                            "!\trefs/heads/f:refs/heads/f\t[rejected] (non-fast-forward)\n"
                            "!\trefs/heads/g:refs/heads/g\t[remote rejected] (protected branch hook declined)\n"
                            "-\t:refs/heads/h\t[deleted]\n"
                            "Done\n");
    const PushResult result = parsePushPorcelain(output);
    QVERIFY(result.complete);
    QCOMPARE(maskCredentials(result.destination), QStringLiteral("https://***@example.invalid/repo.git"));
    QCOMPARE(result.refs.size(), 8);
    QCOMPARE(result.refs.at(0).outcome, PushRefStatus::Outcome::FastForward);
    QCOMPARE(result.refs.at(1).outcome, PushRefStatus::Outcome::Forced);
    QCOMPARE(result.refs.at(1).reason, QStringLiteral("forced update"));
    QCOMPARE(result.refs.at(2).outcome, PushRefStatus::Outcome::NewRef);
    QCOMPARE(result.refs.at(2).destination, QStringLiteral("refs/heads/c"));
    QCOMPARE(result.refs.at(3).outcome, PushRefStatus::Outcome::UpToDate);
    QCOMPARE(result.refs.at(4).rejection, PushRefStatus::Rejection::FetchFirst);
    QCOMPARE(result.refs.at(5).rejection, PushRefStatus::Rejection::NonFastForward);
    QCOMPARE(result.refs.at(6).rejection, PushRefStatus::Rejection::RemoteRejected);
    QCOMPARE(result.refs.at(6).reason, QStringLiteral("protected branch hook declined"));
    QCOMPARE(result.refs.at(7).outcome, PushRefStatus::Outcome::Deleted);
    QVERIFY(result.anyRejected());
    QVERIFY(result.hasRejection(PushRefStatus::Rejection::FetchFirst));
}

void TestParsers::pushAgainstRealServer()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString server = dir.filePath(QStringLiteral("servidor.git"));
    const QString mine = dir.filePath(QStringLiteral("meu"));
    const QString theirs = dir.filePath(QStringLiteral("outro"));
    GIT_OK(dir.path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), server});
    for (const QString &clone : {mine, theirs}) {
        GIT_OK(dir.path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, clone});
    }
    QVERIFY(writeFile(mine + QStringLiteral("/a.txt"), "a\n"));
    GIT_OK(mine, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(mine, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("a")});

    auto push = [this, &mine](const QStringList &refs) {
        const GitCommand command =
            GitCommand::user(QStringList{QStringLiteral("push"), QStringLiteral("--porcelain"), QStringLiteral("origin")} + refs).writing().accepting({0, 1});
        return parsePushPorcelain(waitFor(m_runner.run(mine, command)).last().standardOutput);
    };

    // A new branch on an empty server.
    PushResult result = push({QStringLiteral("main")});
    QCOMPARE(result.refs.size(), 1);
    QCOMPARE(result.refs.constFirst().outcome, PushRefStatus::Outcome::NewRef);

    // Nothing new.
    result = push({QStringLiteral("main")});
    QCOMPARE(result.refs.constFirst().outcome, PushRefStatus::Outcome::UpToDate);

    // Another clone sends first: this one never saw that commit.
    GIT_OK(theirs, {QStringLiteral("pull"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("main")});
    QVERIFY(writeFile(theirs + QStringLiteral("/b.txt"), "b\n"));
    GIT_OK(theirs, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(theirs, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("b")});
    GIT_OK(theirs, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("main")});
    QVERIFY(writeFile(mine + QStringLiteral("/c.txt"), "c\n"));
    GIT_OK(mine, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(mine, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("c")});
    result = push({QStringLiteral("main")});
    QCOMPARE(result.refs.constFirst().rejection, PushRefStatus::Rejection::FetchFirst);

    // Fetched but not merged.
    GIT_OK(mine, {QStringLiteral("fetch"), QStringLiteral("-q")});
    result = push({QStringLiteral("main")});
    QCOMPARE(result.refs.constFirst().rejection, PushRefStatus::Rejection::NonFastForward);
    QVERIFY(result.complete);
}

QTEST_GUILESS_MAIN(TestParsers)

#include "tst_parsers.moc"

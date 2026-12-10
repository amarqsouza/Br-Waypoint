#include "operations/commitoperation.h"
#include "operations/gitfailure.h"
#include "operations/identity.h"
#include "testsupport.h"

using namespace Waypoint;
using namespace TestSupport;

namespace
{
QStringList lines(const QByteArray &output)
{
    QStringList result;
    for (const QByteArray &line : output.split('\n')) {
        if (!line.isEmpty()) {
            result << QString::fromUtf8(line);
        }
    }
    return result;
}

/// "<status>\t<path>" of each file in the last commit; NUL-separated, so odd names survive.
QStringList committedFiles(const QString &root)
{
    const QByteArray output =
        git(root, {QStringLiteral("show"), QStringLiteral("-z"), QStringLiteral("--name-status"), QStringLiteral("--format="), QStringLiteral("HEAD")}).out;
    QStringList files;
    const QList<QByteArray> parts = output.split('\0');
    for (qsizetype i = 0; i + 1 < parts.size();) {
        const QByteArray status = parts.at(i).trimmed();
        if (status.isEmpty()) {
            ++i;
            continue;
        }
        if (status.startsWith('R') || status.startsWith('C')) {
            files << QStringLiteral("%1\t%2 -> %3").arg(QString::fromUtf8(status.left(1)), QString::fromUtf8(parts.at(i + 1)), QString::fromUtf8(parts.at(i + 2)));
            i += 3;
        } else {
            files << QStringLiteral("%1\t%2").arg(QString::fromUtf8(status), QString::fromUtf8(parts.at(i + 1)));
            i += 2;
        }
    }
    files.sort();
    return files;
}
} // namespace

/** Recording a commit, step 1 of "Enviar" (specs.md, seções 7.3 e 7.7). */
class TestCommit : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void exactSelectionInStandardMode();
    void renameNeedsBothPaths();
    void namesThatLookLikePatterns();
    void firstCommitOfRepository();
    void advancedModeUsesTheStagingArea();
    void descriptionGoesThroughStandardInput();
    void correctDescriptionKeepsStagedOut();
    void undoLastCommit();
    void undoFirstCommit();
    void sentCheck();
    void identity();
    void failures();
    void failureMarkers();

private:
    QString makeRepository(const QString &name, bool withCommit = true);
    JobOutcome commit(const QString &root, const QList<QByteArray> &paths, const QString &message,
                      CommitOperation::Mode mode = CommitOperation::Mode::Standard, bool initial = false);

    QTemporaryDir m_home;
    std::unique_ptr<QTemporaryDir> m_dir;
    GitRunner m_runner;
};

void TestCommit::initTestCase()
{
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
}

void TestCommit::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
}

QString TestCommit::makeRepository(const QString &name, bool withCommit)
{
    const QString root = m_dir->filePath(name);
    QDir().mkpath(root);
    git(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    if (withCommit) {
        for (const char *file : {"a.txt", "b.txt", "c.txt"}) {
            writeFile(root + QLatin1Char('/') + QLatin1String(file), "1\n");
        }
        git(root, {QStringLiteral("add"), QStringLiteral("-A")});
        git(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("inicial")});
    }
    return root;
}

JobOutcome TestCommit::commit(const QString &root, const QList<QByteArray> &paths, const QString &message, CommitOperation::Mode mode, bool initial)
{
    CommitOperation::Input input;
    input.paths = paths;
    input.message = message;
    input.mode = mode;
    input.initial = initial;
    return waitFor(m_runner.run(root, CommitOperation::commands(input)));
}

void TestCommit::exactSelectionInStandardMode()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "2\n"));
    QVERIFY(QFile::remove(root + QStringLiteral("/b.txt")));
    QVERIFY(writeFile(root + QStringLiteral("/c.txt"), "2\n"));
    QVERIFY(writeFile(root + QStringLiteral("/d.txt"), "novo\n"));
    QVERIFY(writeFile(root + QStringLiteral("/e.txt"), "fora\n"));
    // Another program staged c.txt: outside the selection, it must stay out.
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("c.txt")});

    QVERIFY(commit(root, {"a.txt", "b.txt", "d.txt"}, QStringLiteral("seleção")).succeeded);
    QCOMPARE(committedFiles(root), (QStringList{QStringLiteral("A\td.txt"), QStringLiteral("D\tb.txt"), QStringLiteral("M\ta.txt")}));

    // c.txt is still changed, now unstaged; e.txt still untracked.
    const QStringList status = lines(git(root, {QStringLiteral("status"), QStringLiteral("--porcelain")}).out);
    QCOMPARE(status, (QStringList{QStringLiteral(" M c.txt"), QStringLiteral("?? e.txt")}));
}

void TestCommit::renameNeedsBothPaths()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    GIT_OK(root, {QStringLiteral("mv"), QStringLiteral("a.txt"), QStringLiteral("novo nome.txt")});
    QVERIFY(commit(root, {"novo nome.txt", "a.txt"}, QStringLiteral("renomeado")).succeeded);
    QCOMPARE(committedFiles(root), QStringList{QStringLiteral("R\ta.txt -> novo nome.txt")});
}

void TestCommit::namesThatLookLikePatterns()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    const QStringList names{QStringLiteral("*.txt"), QStringLiteral(":(top)x"), QStringLiteral("-traço"), QStringLiteral("quebra\nlinha"), QStringLiteral("ção 日本")};
    for (const QString &name : names) {
        QVERIFY(writeFile(root + QLatin1Char('/') + name, "x\n"));
    }
    QVERIFY(writeFile(root + QStringLiteral("/fora.txt"), "não deve entrar\n"));

    QList<QByteArray> paths;
    for (const QString &name : names) {
        paths << name.toUtf8();
    }
    QVERIFY(commit(root, paths, QStringLiteral("nomes difíceis")).succeeded);
    QStringList expected;
    for (const QString &name : names) {
        expected << QStringLiteral("A\t") + name;
    }
    expected.sort();
    // "*.txt" is that file, not a pattern: fora.txt stays out.
    QCOMPARE(committedFiles(root), expected);
}

void TestCommit::firstCommitOfRepository()
{
    const QString root = makeRepository(QStringLiteral("novo"), false);
    QVERIFY(writeFile(root + QStringLiteral("/primeiro.txt"), "1\n"));
    QVERIFY(writeFile(root + QStringLiteral("/outro.txt"), "2\n"));
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("outro.txt")});

    QVERIFY(commit(root, {"primeiro.txt"}, QStringLiteral("primeiro registro"), CommitOperation::Mode::Standard, true).succeeded);
    QCOMPARE(committedFiles(root), QStringList{QStringLiteral("A\tprimeiro.txt")});
    QCOMPARE(lines(git(root, {QStringLiteral("status"), QStringLiteral("--porcelain")}).out), QStringList{QStringLiteral("?? outro.txt")});
}

void TestCommit::advancedModeUsesTheStagingArea()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "2\n"));
    QVERIFY(writeFile(root + QStringLiteral("/b.txt"), "2\n"));
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("a.txt")});

    QVERIFY(commit(root, {}, QStringLiteral("como preparado"), CommitOperation::Mode::Advanced).succeeded);
    QCOMPARE(committedFiles(root), QStringList{QStringLiteral("M\ta.txt")});
    QCOMPARE(lines(git(root, {QStringLiteral("status"), QStringLiteral("--porcelain")}).out), QStringList{QStringLiteral(" M b.txt")});
}

void TestCommit::descriptionGoesThroughStandardInput()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "2\n"));
    const QString message = QStringLiteral("Título com \"aspas\" e $(nada)\n\nDetalhe\n#não é comentário   \n\n\n");
    QVERIFY(commit(root, {"a.txt"}, message).succeeded);
    const QString stored = QString::fromUtf8(git(root, {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%B")}).out).trimmed();
    QCOMPARE(stored, QStringLiteral("Título com \"aspas\" e $(nada)\n\nDetalhe\n#não é comentário"));
    QCOMPARE(CommitOperation::title(message), QStringLiteral("Título com \"aspas\" e $(nada)"));
}

void TestCommit::correctDescriptionKeepsStagedOut()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "2\n"));
    QVERIFY(commit(root, {"a.txt"}, QStringLiteral("errado")).succeeded);
    QVERIFY(writeFile(root + QStringLiteral("/b.txt"), "2\n"));
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("b.txt")});

    QVERIFY(waitFor(m_runner.run(root, AmendMessageOperation::command(QStringLiteral("certo")))).succeeded);
    QCOMPARE(QString::fromUtf8(git(root, {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")}).out).trimmed(), QStringLiteral("certo"));
    QCOMPARE(committedFiles(root), QStringList{QStringLiteral("M\ta.txt")});
    QCOMPARE(lines(git(root, {QStringLiteral("status"), QStringLiteral("--porcelain")}).out), QStringList{QStringLiteral("M  b.txt")});
}

void TestCommit::undoLastCommit()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "2\n"));
    QVERIFY(commit(root, {"a.txt"}, QStringLiteral("desfazer")).succeeded);

    const JobOutcome parent = waitFor(m_runner.run(root, UndoLastCommitOperation::parentCheckCommand()));
    QCOMPARE(parent.last().exitCode, 0);
    QVERIFY(waitFor(m_runner.run(root, UndoLastCommitOperation::command(true))).succeeded);
    QCOMPARE(QString::fromUtf8(git(root, {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")}).out).trimmed(), QStringLiteral("inicial"));
    // The change is pending again.
    QCOMPARE(lines(git(root, {QStringLiteral("status"), QStringLiteral("--porcelain")}).out), QStringList{QStringLiteral("M  a.txt")});
}

void TestCommit::undoFirstCommit()
{
    const QString root = makeRepository(QStringLiteral("novo"), false);
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "1\n"));
    QVERIFY(commit(root, {"a.txt"}, QStringLiteral("único"), CommitOperation::Mode::Standard, true).succeeded);

    const JobOutcome parent = waitFor(m_runner.run(root, UndoLastCommitOperation::parentCheckCommand()));
    QCOMPARE(parent.last().exitCode, 1);
    QVERIFY(waitFor(m_runner.run(root, UndoLastCommitOperation::command(false))).succeeded);
    QCOMPARE(git(root, {QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("-q"), QStringLiteral("HEAD")}).exitCode, 1);
    QVERIFY(QFile::exists(root + QStringLiteral("/a.txt")));
    QCOMPARE(lines(git(root, {QStringLiteral("status"), QStringLiteral("--porcelain")}).out), QStringList{QStringLiteral("A  a.txt")});
}

void TestCommit::sentCheck()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    const QString server = m_dir->filePath(QStringLiteral("servidor.git"));
    GIT_OK(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), server});
    GIT_OK(root, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), server});

    QVERIFY(!SentCheck::isOnServer(waitFor(m_runner.run(root, SentCheck::command())).last()));
    GIT_OK(root, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("main")});
    QVERIFY(SentCheck::isOnServer(waitFor(m_runner.run(root, SentCheck::command())).last()));
}

void TestCommit::identity()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    const QProcessEnvironment noEnvironment;
    QVERIFY(!IdentityOperation::parse(waitFor(m_runner.run(root, IdentityOperation::readCommand())).last(), noEnvironment).isComplete());

    const Identity identity{QStringLiteral("-Ana Ção"), QStringLiteral("ana@example.invalid")};
    const JobOutcome written = waitFor(m_runner.run(QString(), IdentityOperation::writeGlobalCommands(identity)));
    QVERIFY(written.succeeded);
    const Identity read = IdentityOperation::parse(waitFor(m_runner.run(root, IdentityOperation::readCommand())).last(), noEnvironment);
    QCOMPARE(read.name, identity.name);
    QCOMPARE(read.email, identity.email);
    QVERIFY(QFileInfo(m_home.filePath(QStringLiteral(".gitconfig"))).isFile()); // global, not in the repository

    QVERIFY(IdentityOperation::isValidEmail(QStringLiteral("a@b.c")));
    QVERIFY(!IdentityOperation::isValidEmail(QStringLiteral("sem arroba")));
    QVERIFY(!IdentityOperation::isValidEmail(QStringLiteral("a@b <x>")));
    QVERIFY(!IdentityOperation::isValidName(QStringLiteral("  ")));
    QVERIFY(!IdentityOperation::isValidName(QStringLiteral("Ana <ana@x>")));

    GIT_OK(m_dir->path(), {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--unset"), QStringLiteral("user.name")});
    GIT_OK(m_dir->path(), {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--unset"), QStringLiteral("user.email")});
}

void TestCommit::failures()
{
    const QString root = makeRepository(QStringLiteral("repo"));

    // Another program holds the index: never delete the lock (specs.md, seção 9).
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "2\n"));
    QVERIFY(writeFile(root + QStringLiteral("/.git/index.lock"), ""));
    JobOutcome outcome = commit(root, {"a.txt"}, QStringLiteral("travado"));
    QVERIFY(!outcome.succeeded);
    QCOMPARE(classifyFailure(outcome.last()), GitFailure::IndexLocked);
    QVERIFY(QFile::exists(root + QStringLiteral("/.git/index.lock")));
    QVERIFY(QFile::remove(root + QStringLiteral("/.git/index.lock")));

    // The selection has nothing to record any more.
    GIT_OK(root, {QStringLiteral("checkout"), QStringLiteral("--"), QStringLiteral("a.txt")});
    outcome = commit(root, {"a.txt"}, QStringLiteral("vazio"));
    QVERIFY(!outcome.succeeded);
    QCOMPARE(classifyFailure(outcome.last()), GitFailure::NothingToCommit);
}

void TestCommit::failureMarkers()
{
    auto failed = [](const QByteArray &standardError) {
        GitResult result;
        result.started = true;
        result.exitCode = 128;
        result.standardError = standardError;
        return classifyFailure(result);
    };
    QCOMPARE(failed("fatal: Authentication failed for 'https://github.com/a/b.git/'"), GitFailure::AuthenticationFailed);
    QCOMPARE(failed("git@github.com: Permission denied (publickey).\nfatal: Could not read from remote repository."), GitFailure::AuthenticationFailed);
    QCOMPARE(failed("fatal: could not read Username for 'https://github.com': terminal prompts disabled"), GitFailure::AuthenticationFailed);
    QCOMPARE(failed("ERROR: Repository not found.\nfatal: Could not read from remote repository."), GitFailure::RepositoryNotFound);
    QCOMPARE(failed("remote: Repository not found.\nfatal: repository 'https://github.com/a/b.git/' not found"), GitFailure::RepositoryNotFound);
    QCOMPARE(failed("ERROR: Permission to a/b.git denied to outra-conta."), GitFailure::RepositoryNotFound);
    QCOMPARE(failed("ssh: Could not resolve hostname github.com: Temporary failure in name resolution"), GitFailure::NetworkUnreachable);
    QCOMPARE(failed("fatal: unable to access 'https://github.com/a/b.git/': Could not resolve host: github.com"), GitFailure::NetworkUnreachable);
    QCOMPARE(failed("fatal: unable to access 'https://x/': Failed to connect to x port 443 after 3 ms: Connection refused"), GitFailure::NetworkUnreachable);
    QCOMPARE(failed("fatal: detected dubious ownership in repository at '/media/x'"), GitFailure::DubiousOwnership);
    QCOMPARE(failed("fatal: something new and strange"), GitFailure::Other);

    const QByteArray large = "remote: error: Trace: abc\n"
                             "remote: error: See https://gh.io/lfs for more information.\n"
                             "remote: error: File videos/aula 1.mp4 is 120.50 MB; this exceeds GitHub's file size limit of 100.00 MB\n"
                             "remote: error: GH001: Large files detected. You may want to try Git Large File Storage - https://git-lfs.github.com.\n";
    QCOMPARE(failed(large), GitFailure::LargeFileRefused);
    QCOMPARE(refusedFilePath(large), QStringLiteral("videos/aula 1.mp4"));
    QVERIFY(serverMessage(large).startsWith(QStringLiteral("error: Trace: abc\nerror: See")));

    GitResult ok;
    ok.ok = true;
    QCOMPARE(classifyFailure(ok), GitFailure::None);
}

QTEST_GUILESS_MAIN(TestCommit)

#include "tst_commit.moc"

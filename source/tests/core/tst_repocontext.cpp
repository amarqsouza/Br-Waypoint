#include "repo/repocontext.h"
#include "testsupport.h"

using namespace Waypoint;
using namespace TestSupport;

/** RepoContext and the edge cases of specs.md, seção 7.1. */
class TestRepoContext : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void outside();
    void workTreeRootAndSubfolder();
    void difficultFolderNames_data();
    void difficultFolderNames();
    void ignoredFolder();
    void nestedRepository();
    void submodule();
    void linkedWorktree();
    void bare();
    void insideGitDir();
    void dubiousOwnership();
    void gitMissing();
    void missingFolder();

private:
    QString makeRepository(const QString &path);

    QTemporaryDir m_home;
    std::unique_ptr<QTemporaryDir> m_dir;
    GitRunner m_runner;
};

void TestRepoContext::initTestCase()
{
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
}

void TestRepoContext::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    m_runner.setGitProgram(QStringLiteral("git"));
}

QString TestRepoContext::makeRepository(const QString &path)
{
    QDir().mkpath(path);
    const Run init = git(path, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    writeFile(path + QStringLiteral("/leia-me.txt"), "oi\n");
    git(path, {QStringLiteral("add"), QStringLiteral("-A")});
    git(path, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("inicial")});
    return init.exitCode == 0 ? QFileInfo(path).canonicalFilePath() : QString();
}

void TestRepoContext::outside()
{
    const RepoContext context = detect(m_runner, m_dir->path());
    QCOMPARE(context.kind, RepoContext::Kind::Outside);
    QVERIFY(!context.isRepository());
}

void TestRepoContext::workTreeRootAndSubfolder()
{
    const QString root = makeRepository(m_dir->filePath(QStringLiteral("projeto")));
    QVERIFY(!root.isEmpty());
    QDir().mkpath(root + QStringLiteral("/docs/imagens"));

    RepoContext context = detect(m_runner, root);
    QCOMPARE(context.kind, RepoContext::Kind::WorkTree);
    QCOMPARE(context.root, root);
    QCOMPARE(context.gitDir, root + QStringLiteral("/.git"));
    QVERIFY(!context.nested && !context.submodule && !context.linkedWorktree && !context.folderIgnored);

    context = detect(m_runner, root + QStringLiteral("/docs/imagens"));
    QCOMPARE(context.kind, RepoContext::Kind::WorkTree);
    QCOMPARE(context.root, root);
    QVERIFY(!context.folderIgnored);
}

void TestRepoContext::difficultFolderNames_data()
{
    QTest::addColumn<QString>("name");
    QTest::newRow("espaços") << QStringLiteral("meu projeto");
    QTest::newRow("unicode") << QStringLiteral("projeto ção 日本");
    QTest::newRow("quebra de linha") << QStringLiteral("projeto\ncom quebra");
    QTest::newRow("traço") << QStringLiteral("-projeto");
}

void TestRepoContext::difficultFolderNames()
{
    QFETCH(QString, name);
    const QString root = makeRepository(m_dir->filePath(name));
    QVERIFY(!root.isEmpty());
    const RepoContext context = detect(m_runner, root);
    QCOMPARE(context.kind, RepoContext::Kind::WorkTree);
    QCOMPARE(context.root, root);
}

void TestRepoContext::ignoredFolder()
{
    const QString root = makeRepository(m_dir->filePath(QStringLiteral("projeto")));
    QVERIFY(writeFile(root + QStringLiteral("/.gitignore"), "build/\n"));
    QDir().mkpath(root + QStringLiteral("/build/saida"));
    QDir().mkpath(root + QStringLiteral("/src"));

    QVERIFY(detect(m_runner, root + QStringLiteral("/build")).folderIgnored);
    QVERIFY(detect(m_runner, root + QStringLiteral("/build/saida")).folderIgnored);
    QVERIFY(!detect(m_runner, root + QStringLiteral("/src")).folderIgnored);
    QVERIFY(!detect(m_runner, root).folderIgnored);
}

void TestRepoContext::nestedRepository()
{
    const QString outer = makeRepository(m_dir->filePath(QStringLiteral("fora")));
    const QString inner = makeRepository(outer + QStringLiteral("/vendor/dentro"));
    QDir().mkpath(inner + QStringLiteral("/sub"));

    const RepoContext context = detect(m_runner, inner + QStringLiteral("/sub"));
    QCOMPARE(context.kind, RepoContext::Kind::WorkTree);
    QCOMPARE(context.root, inner); // the innermost repository wins
    QVERIFY(context.nested);
    QVERIFY(!context.submodule);
    QCOMPARE(context.superproject, outer);
}

void TestRepoContext::submodule()
{
    const QString source = makeRepository(m_dir->filePath(QStringLiteral("origem")));
    const QString super = makeRepository(m_dir->filePath(QStringLiteral("super")));
    GIT_OK(super, {QStringLiteral("-c"), QStringLiteral("protocol.file.allow=always"), QStringLiteral("submodule"), QStringLiteral("add"), QStringLiteral("-q"), source, QStringLiteral("modulo")});

    const RepoContext context = detect(m_runner, super + QStringLiteral("/modulo"));
    QCOMPARE(context.kind, RepoContext::Kind::WorkTree);
    QCOMPARE(context.root, super + QStringLiteral("/modulo"));
    QVERIFY(context.submodule);
    QVERIFY(context.nested);
    QCOMPARE(context.superproject, super);
    QVERIFY(!context.linkedWorktree);
    QVERIFY(context.gitDir.startsWith(super + QStringLiteral("/.git/modules/")));
}

void TestRepoContext::linkedWorktree()
{
    const QString main = makeRepository(m_dir->filePath(QStringLiteral("principal")));
    const QString worktree = m_dir->filePath(QStringLiteral("outra-arvore"));
    GIT_OK(main, {QStringLiteral("worktree"), QStringLiteral("add"), QStringLiteral("-q"), worktree});

    const RepoContext context = detect(m_runner, worktree);
    QCOMPARE(context.kind, RepoContext::Kind::WorkTree);
    QCOMPARE(context.root, QFileInfo(worktree).canonicalFilePath());
    QVERIFY(context.linkedWorktree);
    QVERIFY(!context.submodule);
}

void TestRepoContext::bare()
{
    const QString bare = m_dir->filePath(QStringLiteral("servidor.git"));
    GIT_OK(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), bare});
    QCOMPARE(detect(m_runner, bare).kind, RepoContext::Kind::Bare);
    QCOMPARE(detect(m_runner, bare + QStringLiteral("/refs")).kind, RepoContext::Kind::Bare);
}

void TestRepoContext::insideGitDir()
{
    const QString root = makeRepository(m_dir->filePath(QStringLiteral("projeto")));
    QCOMPARE(detect(m_runner, root + QStringLiteral("/.git")).kind, RepoContext::Kind::InsideGitDir);
    QCOMPARE(detect(m_runner, root + QStringLiteral("/.git/refs")).kind, RepoContext::Kind::InsideGitDir);
}

void TestRepoContext::dubiousOwnership()
{
    const QString root = makeRepository(m_dir->filePath(QStringLiteral("pendrive")));
    // Git's own switch for its test suite: as if another user owned the repository.
    qputenv("GIT_TEST_ASSUME_DIFFERENT_OWNER", "1");
    const RepoContext context = detect(m_runner, root);
    qunsetenv("GIT_TEST_ASSUME_DIFFERENT_OWNER");

    QCOMPARE(context.kind, RepoContext::Kind::DubiousOwnership);
    QCOMPARE(context.dubiousPath, root);
    QVERIFY(context.errorDetail.contains(QStringLiteral("safe.directory")));
}

void TestRepoContext::gitMissing()
{
    m_runner.setGitProgram(m_dir->filePath(QStringLiteral("nao-existe/git")));
    QCOMPARE(detect(m_runner, m_dir->path()).kind, RepoContext::Kind::GitMissing);
}

void TestRepoContext::missingFolder()
{
    const RepoContext context = detect(m_runner, m_dir->filePath(QStringLiteral("apagada")));
    QCOMPARE(context.kind, RepoContext::Kind::Error);
    QVERIFY(!context.errorDetail.isEmpty());
}

QTEST_GUILESS_MAIN(TestRepoContext)

#include "tst_repocontext.moc"

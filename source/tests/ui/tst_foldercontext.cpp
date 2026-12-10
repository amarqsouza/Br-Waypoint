#include "testsupport.h"
#include "views/foldercontext.h"

#include <QStandardPaths>

using namespace Waypoint;
using namespace TestSupport;

namespace
{
bool waitForState(FolderContext &context)
{
    return QTest::qWaitFor(
        [&context] {
            return context.hasContext() && (!context.context().isRepository() || context.hasStatus() || context.statusFailed());
        },
        30000);
}

std::optional<FileState> stateOf(const FolderContext &context, const QString &path, bool isDirectory = false)
{
    const std::optional<FileMark> mark = context.markFor(path, isDirectory);
    if (!mark || mark->containsChanges) {
        return std::nullopt;
    }
    return mark->state;
}
} // namespace

/** The Git state of a tab's folder (specs.md, seções 6.1 e 7.1). */
class TestFolderContext : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void marksEveryKindOfChange();
    void outsideHasNoMarks();
    void folderReachedThroughSymbolicLink();
    void scheduledStatusSeesNewFiles();
    void movingIntoNestedRepository();
    void dubiousOwnershipHasNoStatus();

private:
    QString makeRepository(const QString &path);

    QTemporaryDir m_home;
    std::unique_ptr<QTemporaryDir> m_dir;
    GitRunner m_runner;
};

void TestFolderContext::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
}

void TestFolderContext::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
}

QString TestFolderContext::makeRepository(const QString &path)
{
    QDir().mkpath(path);
    git(path, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    writeFile(path + QStringLiteral("/leia-me.txt"), "oi\n");
    git(path, {QStringLiteral("add"), QStringLiteral("-A")});
    git(path, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("inicial")});
    return QFileInfo(path).canonicalFilePath();
}

void TestFolderContext::marksEveryKindOfChange()
{
    const QString root = makeRepository(m_dir->filePath(QStringLiteral("projeto")));
    for (const char *name : {"a.txt", "apagado.txt", "pasta/arquivo.txt", "limpa/ok.txt"}) {
        QVERIFY(writeFile(root + QLatin1Char('/') + QLatin1String(name), "1\n"));
    }
    QVERIFY(writeFile(root + QStringLiteral("/.gitignore"), "build/\n"));
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("arquivos")});

    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "2\n"));
    QVERIFY(writeFile(root + QStringLiteral("/pasta/arquivo.txt"), "2\n"));
    QVERIFY(QFile::remove(root + QStringLiteral("/apagado.txt")));
    QVERIFY(writeFile(root + QStringLiteral("/novo.txt"), "n\n"));
    QVERIFY(writeFile(root + QStringLiteral("/nova pasta/sub/x.txt"), "n\n"));
    QVERIFY(writeFile(root + QStringLiteral("/build/saida.o"), "b\n"));

    FolderContext context(&m_runner);
    context.setFolder(QUrl::fromLocalFile(root));
    QVERIFY(waitForState(context));
    QVERIFY(context.context().isRepository());
    QVERIFY(context.hasStatus());

    QVERIFY(stateOf(context, root + QStringLiteral("/a.txt")) == FileState::Modified);
    QVERIFY(stateOf(context, root + QStringLiteral("/novo.txt")) == FileState::New);
    QVERIFY(stateOf(context, root + QStringLiteral("/apagado.txt")) == FileState::Removed);
    QVERIFY(stateOf(context, root + QStringLiteral("/nova pasta"), true) == FileState::New);
    QVERIFY(stateOf(context, root + QStringLiteral("/nova pasta/sub/x.txt")) == FileState::New);
    QVERIFY(stateOf(context, root + QStringLiteral("/build"), true) == FileState::Ignored);
    QVERIFY(stateOf(context, root + QStringLiteral("/build/saida.o")) == FileState::Ignored);
    QVERIFY(!context.markFor(root + QStringLiteral("/leia-me.txt"), false));
    QVERIFY(!context.markFor(root + QStringLiteral("/limpa"), true));

    const std::optional<FileMark> folder = context.markFor(root + QStringLiteral("/pasta"), true);
    QVERIFY(folder);
    QVERIFY(folder->containsChanges);

    // a.txt, pasta/arquivo.txt, apagado.txt, novo.txt, nova pasta/ — not build/
    QCOMPARE(context.pendingChangeCount(), 5);
}

void TestFolderContext::outsideHasNoMarks()
{
    QVERIFY(writeFile(m_dir->filePath(QStringLiteral("solto.txt")), "x\n"));
    FolderContext context(&m_runner);
    context.setFolder(QUrl::fromLocalFile(m_dir->path()));
    QVERIFY(waitForState(context));
    QCOMPARE(context.context().kind, RepoContext::Kind::Outside);
    QVERIFY(!context.markFor(m_dir->filePath(QStringLiteral("solto.txt")), false));
}

void TestFolderContext::folderReachedThroughSymbolicLink()
{
    const QString root = makeRepository(m_dir->filePath(QStringLiteral("real")));
    QVERIFY(writeFile(root + QStringLiteral("/novo.txt"), "n\n"));
    const QString link = m_dir->filePath(QStringLiteral("atalho"));
    QVERIFY(QFile::link(root, link));

    FolderContext context(&m_runner);
    context.setFolder(QUrl::fromLocalFile(link));
    QVERIFY(waitForState(context));
    QVERIFY(stateOf(context, link + QStringLiteral("/novo.txt")) == FileState::New);
}

void TestFolderContext::scheduledStatusSeesNewFiles()
{
    const QString root = makeRepository(m_dir->filePath(QStringLiteral("projeto")));
    FolderContext context(&m_runner);
    context.setFolder(QUrl::fromLocalFile(root));
    QVERIFY(waitForState(context));
    QCOMPARE(context.pendingChangeCount(), 0);

    QVERIFY(writeFile(root + QStringLiteral("/depois.txt"), "d\n"));
    QSignalSpy changed(&context, &FolderContext::statusChanged);
    context.scheduleStatus();
    QVERIFY(changed.wait(10000));
    QVERIFY(stateOf(context, root + QStringLiteral("/depois.txt")) == FileState::New);
    QCOMPARE(context.pendingChangeCount(), 1);
}

void TestFolderContext::movingIntoNestedRepository()
{
    const QString outer = makeRepository(m_dir->filePath(QStringLiteral("fora")));
    const QString inner = makeRepository(outer + QStringLiteral("/dentro"));
    QVERIFY(writeFile(outer + QStringLiteral("/de-fora.txt"), "x\n"));
    QVERIFY(writeFile(inner + QStringLiteral("/de-dentro.txt"), "x\n"));

    FolderContext context(&m_runner);
    context.setFolder(QUrl::fromLocalFile(outer));
    QVERIFY(waitForState(context));
    QCOMPARE(context.context().root, outer);
    QVERIFY(stateOf(context, outer + QStringLiteral("/de-fora.txt")) == FileState::New);

    context.setFolder(QUrl::fromLocalFile(inner));
    QVERIFY(QTest::qWaitFor(
        [&] {
            return context.context().root == inner && context.hasStatus();
        },
        30000));
    QVERIFY(context.context().nested);
    QVERIFY(stateOf(context, inner + QStringLiteral("/de-dentro.txt")) == FileState::New);
    QVERIFY(!context.markFor(outer + QStringLiteral("/de-fora.txt"), false));
}

void TestFolderContext::dubiousOwnershipHasNoStatus()
{
    const QString root = makeRepository(m_dir->filePath(QStringLiteral("pendrive")));
    qputenv("GIT_TEST_ASSUME_DIFFERENT_OWNER", "1");
    FolderContext context(&m_runner);
    context.setFolder(QUrl::fromLocalFile(root));
    QVERIFY(waitForState(context));
    qunsetenv("GIT_TEST_ASSUME_DIFFERENT_OWNER");
    QCOMPARE(context.context().kind, RepoContext::Kind::DubiousOwnership);
    QVERIFY(!context.hasStatus());
}

QTEST_MAIN(TestFolderContext)

#include "tst_foldercontext.moc"

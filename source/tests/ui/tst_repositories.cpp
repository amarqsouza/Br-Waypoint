#include "sidebar/repositorylist.h"
#include "sidebar/repositorypanel.h"
#include "sidebar/repositoryscanner.h"
#include "testsupport.h"

#include <KSharedConfig>

#include <QStandardPaths>

using namespace Waypoint;
using namespace TestSupport;

/** The repositories of the side panel (specs.md, seção 6.1). */
class TestRepositories : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void recentAreCappedAndOrdered();
    void pinUnpinAndRemove();
    void listIsKeptInSettings();

    void scannerFindsRepositoriesDownToDepth();
    void scannerStopsWhenCanceled();

    void panelShowsChangesOnRequest();

private:
    QString makeRepository(const QString &path);

    QTemporaryDir m_home;
    std::unique_ptr<QTemporaryDir> m_dir;
};

void TestRepositories::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
}

void TestRepositories::init()
{
    KSharedConfig::openConfig()->deleteGroup(QStringLiteral("Repositories"));
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
}

QString TestRepositories::makeRepository(const QString &path)
{
    QDir().mkpath(path);
    git(path, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    writeFile(path + QStringLiteral("/a.txt"), "a\n");
    git(path, {QStringLiteral("add"), QStringLiteral("-A")});
    git(path, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("inicial")});
    return QFileInfo(path).canonicalFilePath();
}

void TestRepositories::recentAreCappedAndOrdered()
{
    RepositoryList list;
    for (int i = 0; i < RepositoryList::maxRecent + 2; ++i) {
        list.addRecent(QStringLiteral("/repo/%1").arg(i));
    }
    QCOMPARE(list.recent().size(), RepositoryList::maxRecent);
    QCOMPARE(list.recent().constFirst(), QStringLiteral("/repo/11"));
    QVERIFY(!list.contains(QStringLiteral("/repo/0")));

    list.addRecent(QStringLiteral("/repo/5"));
    QCOMPARE(list.recent().constFirst(), QStringLiteral("/repo/5"));
    QCOMPARE(list.recent().count(QStringLiteral("/repo/5")), 1);
}

void TestRepositories::pinUnpinAndRemove()
{
    RepositoryList list;
    list.addRecent(QStringLiteral("/repo/a"));
    list.addRecent(QStringLiteral("/repo/b"));

    list.pin(QStringLiteral("/repo/a"));
    QVERIFY(list.isPinned(QStringLiteral("/repo/a")));
    QVERIFY(!list.recent().contains(QStringLiteral("/repo/a")));

    // A pinned repository does not go back to the recent ones when entered.
    list.addRecent(QStringLiteral("/repo/a"));
    QVERIFY(!list.recent().contains(QStringLiteral("/repo/a")));

    list.unpin(QStringLiteral("/repo/a"));
    QVERIFY(!list.isPinned(QStringLiteral("/repo/a")));
    QCOMPARE(list.recent().constFirst(), QStringLiteral("/repo/a"));

    list.remove(QStringLiteral("/repo/a"));
    QVERIFY(!list.contains(QStringLiteral("/repo/a")));
}

void TestRepositories::listIsKeptInSettings()
{
    {
        RepositoryList list;
        list.pinAll({QStringLiteral("/repo/z"), QStringLiteral("/repo/b")});
        list.addRecent(QStringLiteral("/repo/r"));
    }
    RepositoryList reloaded;
    QCOMPARE(reloaded.pinned(), (QStringList{QStringLiteral("/repo/b"), QStringLiteral("/repo/z")}));
    QCOMPARE(reloaded.recent(), QStringList{QStringLiteral("/repo/r")});
}

void TestRepositories::scannerFindsRepositoriesDownToDepth()
{
    const QString base = m_dir->filePath(QStringLiteral("Projetos"));
    QVERIFY(QDir().mkpath(base + QStringLiteral("/um/.git")));
    QVERIFY(QDir().mkpath(base + QStringLiteral("/um/dentro/.git"))); // inside a repository: not searched
    QVERIFY(QDir().mkpath(base + QStringLiteral("/grupo/dois")));
    QVERIFY(writeFile(base + QStringLiteral("/grupo/dois/.git"), "gitdir: ../outro\n")); // .git as a file
    QVERIFY(QDir().mkpath(base + QStringLiteral("/a/b/c/fundo/.git")));
    QVERIFY(QDir().mkpath(base + QStringLiteral("/.escondida/tres/.git")));
    QVERIFY(QFile::link(base, base + QStringLiteral("/a/volta"))); // a loop through a symbolic link

    const QString canonical = QFileInfo(base).canonicalFilePath();
    QCOMPARE(findRepositories(base, 2), (QStringList{canonical + QStringLiteral("/grupo/dois"), canonical + QStringLiteral("/um")}));
    QCOMPARE(findRepositories(base, 4).size(), 3);
    QVERIFY(findRepositories(base, 4).contains(canonical + QStringLiteral("/a/b/c/fundo")));
    QVERIFY(findRepositories(m_dir->filePath(QStringLiteral("nao-existe")), 3).isEmpty());

    // The chosen folder may itself be a repository.
    QCOMPARE(findRepositories(base + QStringLiteral("/um"), 3), QStringList{canonical + QStringLiteral("/um")});
}

void TestRepositories::scannerStopsWhenCanceled()
{
    QVERIFY(QDir().mkpath(m_dir->filePath(QStringLiteral("x/repo/.git"))));
    const std::atomic<bool> canceled{true};
    QVERIFY(findRepositories(m_dir->filePath(QStringLiteral("x")), 3, &canceled).isEmpty());
}

void TestRepositories::panelShowsChangesOnRequest()
{
    const QString dirty = makeRepository(m_dir->filePath(QStringLiteral("sujo")));
    const QString clean = makeRepository(m_dir->filePath(QStringLiteral("limpo")));
    QVERIFY(writeFile(dirty + QStringLiteral("/novo.txt"), "n\n"));
    const QString missing = m_dir->filePath(QStringLiteral("apagado"));

    RepositoryList list;
    list.pinAll({dirty, clean});
    list.addRecent(missing);

    GitRunner runner;
    RepositoryPanel panel(&list, &runner);
    QCOMPARE(panel.shownRepositories().size(), 3);
    QVERIFY(!panel.hasChangesShown(dirty));

    // Nothing is read until the user asks (specs.md, seção 6.1).
    panel.checkForChanges();
    QVERIFY(QTest::qWaitFor(
        [&panel] {
            return !panel.isChecking();
        },
        30000));
    QVERIFY(panel.hasChangesShown(dirty));
    QVERIFY(!panel.hasChangesShown(clean));
    QVERIFY(!panel.hasChangesShown(missing));

    // What a tab learns also updates the panel.
    panel.setRepositoryState(clean, true);
    QVERIFY(panel.hasChangesShown(clean));
}

QTEST_MAIN(TestRepositories)

#include "tst_repositories.moc"

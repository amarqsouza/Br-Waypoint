#include "runner/gitrunner.h"
#include "sidebar/repositorylist.h"
#include "testsupport.h"
#include "views/folderview.h"
#include "window/contextbar.h"
#include "window/mainwindow.h"

#include <KActionCollection>
#include <KSharedConfig>
#include <KLocalizedString>

#include <QAction>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Waypoint;
using namespace TestSupport;

/** specs.md, seção 17.1: the window opens without a screen. */
class TestMainWindow : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void opensWithOneTabAtTheStartFolder();
    void tabsOpenAndClose();
    void menusComeFromTheEmbeddedDefinition();
    void kdeLanguageSwitcherIsHidden();
    void gitIsCheckedAtStart();
    void missingGitIsExplained();
    void enteringRepositoryShowsContextAndAddsRecent();
    void screenshotForReview();

private:
    QTemporaryDir m_home;
};

void TestMainWindow::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
    KLocalizedString::setApplicationDomain(QByteArrayLiteral("br-waypoint"));
}

void TestMainWindow::opensWithOneTabAtTheStartFolder()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QUrl url = QUrl::fromLocalFile(dir.path());

    MainWindow window(url, TranslationCatalogResult{});
    window.show();

    QCOMPARE(window.tabCount(), 1);
    QVERIFY(window.currentUrl().matches(url, QUrl::StripTrailingSlash));
}

void TestMainWindow::tabsOpenAndClose()
{
    QTemporaryDir first;
    QTemporaryDir second;
    QVERIFY(first.isValid() && second.isValid());

    MainWindow window(QUrl::fromLocalFile(first.path()), TranslationCatalogResult{});
    window.show();

    window.openTab(QUrl::fromLocalFile(second.path()));
    QCOMPARE(window.tabCount(), 2);
    QCOMPARE(window.currentTabIndex(), 1);
    QVERIFY(window.currentUrl().matches(QUrl::fromLocalFile(second.path()), QUrl::StripTrailingSlash));

    window.closeTab(1);
    QCOMPARE(window.tabCount(), 1);

    // The last tab stays.
    window.closeTab(0);
    QCOMPARE(window.tabCount(), 1);
}

void TestMainWindow::menusComeFromTheEmbeddedDefinition()
{
    QVERIFY(QFile::exists(QStringLiteral(":/kxmlgui5/br-waypoint/br-waypointui.rc")));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    MainWindow window(QUrl::fromLocalFile(dir.path()), TranslationCatalogResult{});

    QAction *colorSchemes = window.actionCollection()->action(QStringLiteral("colorscheme_menu"));
    QAction *language = window.actionCollection()->action(QStringLiteral("app_language"));
    QVERIFY(colorSchemes);
    QVERIFY(language);

    auto *settings = window.findChild<QMenu *>(QStringLiteral("settings"));
    QVERIFY(settings);
    QVERIFY(settings->actions().contains(colorSchemes));
    QVERIFY(settings->actions().contains(language));

    auto *file = window.findChild<QMenu *>(QStringLiteral("file"));
    QVERIFY(file);
    QVERIFY(file->actions().contains(window.actionCollection()->action(QStringLiteral("new_tab"))));
}

void TestMainWindow::kdeLanguageSwitcherIsHidden()
{
    // The language is chosen in Settings; KDE's own switcher in Help would be
    // a second, conflicting selector (specs.md, seção 10.2).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    MainWindow window(QUrl::fromLocalFile(dir.path()), TranslationCatalogResult{});

    QAction *switchLanguage = window.actionCollection()->action(QStringLiteral("switch_application_language"));
    QVERIFY(switchLanguage);
    QVERIFY(!switchLanguage->isVisible());
}

void TestMainWindow::gitIsCheckedAtStart()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    MainWindow window(QUrl::fromLocalFile(dir.path()), TranslationCatalogResult{});
    QTest::qWait(1000);
    QVERIFY(!window.isGitMessageVisible());
}

void TestMainWindow::missingGitIsExplained()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    MainWindow window(QUrl::fromLocalFile(dir.path()), TranslationCatalogResult{});
    // The check starts on the next turn of the event loop, with this program.
    window.gitRunner()->setGitProgram(dir.filePath(QStringLiteral("nao-existe/git")));
    QVERIFY(QTest::qWaitFor([&window] {
        return window.isGitMessageVisible();
    }));
}

void TestMainWindow::enteringRepositoryShowsContextAndAddsRecent()
{
    KSharedConfig::openConfig()->deleteGroup(QStringLiteral("Repositories"));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString root = dir.filePath(QStringLiteral("meu projeto"));
    QDir().mkpath(root);
    GIT_OK(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    QVERIFY(writeFile(root + QStringLiteral("/novo.txt"), "n\n"));
    const QString canonical = QFileInfo(root).canonicalFilePath();

    MainWindow window(QUrl::fromLocalFile(root), TranslationCatalogResult{});
    window.show();
    QVERIFY(QTest::qWaitFor([&] {
        return window.repositoryList()->recent().contains(canonical);
    }));
    ContextBar *bar = window.currentFolderView()->contextBar();
    QVERIFY(QTest::qWaitFor([bar] {
        return bar->detailText().contains(QStringLiteral("1 pending change"));
    }));
    QVERIFY(bar->titleText().startsWith(QStringLiteral("Repository: meu projeto")));
}

void TestMainWindow::screenshotForReview()
{
    // Only on request: BR_WAYPOINT_SCREENSHOT=<file.png> saves the window,
    // with files in every state, for a visual review without a screen.
    const QString output = qEnvironmentVariable("BR_WAYPOINT_SCREENSHOT");
    if (output.isEmpty()) {
        QSKIP("set BR_WAYPOINT_SCREENSHOT=<file.png> to save a screenshot");
    }
    KSharedConfig::openConfig()->deleteGroup(QStringLiteral("Repositories"));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString root = dir.filePath(QStringLiteral("site-da-loja"));
    QDir().mkpath(root);
    GIT_OK(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    for (const char *name : {"index.html", "estilo.css", "apagar.txt", "imagens/logo.svg", "docs/guia.md"}) {
        QVERIFY(writeFile(root + QLatin1Char('/') + QLatin1String(name), "1\n"));
    }
    QVERIFY(writeFile(root + QStringLiteral("/.gitignore"), "build/\n"));
    GIT_OK(root, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("inicial")});
    QVERIFY(writeFile(root + QStringLiteral("/index.html"), "2\n"));
    QVERIFY(writeFile(root + QStringLiteral("/docs/guia.md"), "2\n"));
    QVERIFY(QFile::remove(root + QStringLiteral("/apagar.txt")));
    QVERIFY(writeFile(root + QStringLiteral("/contato.html"), "novo\n"));
    QVERIFY(writeFile(root + QStringLiteral("/build/site.zip"), "z\n"));

    MainWindow window(QUrl::fromLocalFile(root), TranslationCatalogResult{});
    window.resize(1100, 600);
    window.show();
    ContextBar *bar = window.currentFolderView()->contextBar();
    QVERIFY(QTest::qWaitFor([bar] {
        return bar->detailText().contains(QStringLiteral("pending"));
    }));
    QTest::qWait(1500); // let the folder listing finish
    QVERIFY(window.grab().save(output));
}

QTEST_MAIN(TestMainWindow)

#include "tst_mainwindow.moc"

#include "dialogs/commandreviewdialog.h"
#include "dialogs/conflictsdialog.h"
#include "dialogs/receivedialog.h"
#include "dialogs/senddialog.h"
#include "runner/commandlog.h"
#include "testsupport.h"
#include "views/fileactions.h"
#include "views/foldercontext.h"
#include "views/folderview.h"
#include "window/advancedmode.h"
#include "window/commandlogpanel.h"
#include "window/contextbar.h"
#include "window/filtertrust.h"
#include "window/mainwindow.h"

#include <KActionCollection>
#include <KFileItemActions>
#include <KFileItemListProperties>
#include <KFilePlacesModel>
#include <KLocalizedString>

#include <QMenu>
#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTreeWidget>

using namespace Waypoint;
using namespace TestSupport;

namespace
{
class FakeReview : public CommandReview
{
public:
    bool answer = true;
    int count = 0;
    void review(const QStringList &, const QString &, const Decision &decide) override
    {
        ++count;
        decide(answer);
    }
};

QByteArray read(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>");
}

QByteArray out(const QString &root, const QStringList &arguments)
{
    return git(root, arguments).out.trimmed();
}

QTreeWidgetItem *itemNamed(QTreeWidget *list, const QString &name)
{
    const QList<QTreeWidgetItem *> found = list->findItems(name, Qt::MatchExactly);
    return found.isEmpty() ? nullptr : found.constFirst();
}

QStringList actionTexts(const QMenu &menu)
{
    QStringList texts;
    const QList<QAction *> actions = menu.actions();
    for (QAction *action : actions) {
        texts << action->text();
        if (action->menu()) {
            const QList<QAction *> inner = action->menu()->actions();
            for (QAction *child : inner) {
                texts << child->text();
            }
        }
    }
    return texts;
}
} // namespace

/** The screens of M6 (specs.md, P7, seções 6.4, 7.4, 7.9 e 7.10). */
class TestM6Dialogs : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void reviewDialogGatesActions();
    void discardDeclinedKeepsTheFile();
    void commandLogPanel();
    void sendDialogStagingArea();
    void receiveDialogRebase();
    void conflictsDuringRebase();
    void contextBarRebaseAndUpstream();
    void mainWindowSwitches();
    void serviceMenus();
    void trustRepositoryFilters();
    void screenshotsForReview();

private:
    QString makeRepository(const QString &name);
    void commitFile(const QString &root, const QString &file, const QByteArray &content);
    /// A server with "f.txt", a local clone and a second clone that sent a change.
    QString makeBehindServer(const QByteArray &serverContent, const QByteArray &localContent);

    QTemporaryDir m_home;
    std::unique_ptr<QTemporaryDir> m_dir;
    GitRunner m_runner;
    KFilePlacesModel *m_places = nullptr;
    FakeReview m_review;
};

void TestM6Dialogs::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
    qputenv("XDG_DATA_HOME", (m_home.path() + QStringLiteral("/.local/share")).toUtf8());
    KLocalizedString::setApplicationDomain(QByteArrayLiteral("br-waypoint"));
    m_places = new KFilePlacesModel(this);
}

void TestM6Dialogs::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    m_review.answer = true;
    m_review.count = 0;
}

void TestM6Dialogs::cleanup()
{
    CommandReview::setCurrent(nullptr);
    AdvancedMode::instance()->setOn(false);
}

QString TestM6Dialogs::makeRepository(const QString &name)
{
    const QString root = m_dir->filePath(name);
    QDir().mkpath(root);
    git(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    return QFileInfo(root).canonicalFilePath();
}

void TestM6Dialogs::commitFile(const QString &root, const QString &file, const QByteArray &content)
{
    writeFile(root + QLatin1Char('/') + file, content);
    git(root, {QStringLiteral("add"), QStringLiteral("-A")});
    git(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), file});
}

QString TestM6Dialogs::makeBehindServer(const QByteArray &serverContent, const QByteArray &localContent)
{
    const QString server = m_dir->filePath(QStringLiteral("servidor.git"));
    git(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), server});
    const QString local = m_dir->filePath(QStringLiteral("local"));
    const QString other = m_dir->filePath(QStringLiteral("outro"));
    git(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, local});
    commitFile(local, QStringLiteral("f.txt"), "base\n");
    git(local, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
    git(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, other});
    commitFile(other, QStringLiteral("f.txt"), serverContent);
    git(other, {QStringLiteral("push"), QStringLiteral("-q")});
    commitFile(local, localContent == serverContent ? QStringLiteral("g.txt") : QStringLiteral("f.txt"), localContent);
    return QFileInfo(local).canonicalFilePath();
}

void TestM6Dialogs::reviewDialogGatesActions()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    QWidget window;
    ReviewGate gate(&window);
    CommandReview::setCurrent(&gate);

    const GitCommand empty = GitCommand::user({QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("--allow-empty"), QStringLiteral("-m"), QStringLiteral("vazio")}).writing();
    TrackedJob first = track(m_runner.run(root, empty));
    CommandReviewDialog *dialog = nullptr;
    QVERIFY(QTest::qWaitFor([&window, &dialog] {
        dialog = window.findChild<CommandReviewDialog *>();
        return dialog && dialog->isVisible();
    }));
    QVERIFY(dialog->commandText().startsWith(QStringLiteral("git -C ")));
    QVERIFY(dialog->commandText().contains(QStringLiteral("commit -q --allow-empty -m vazio")));
    dialog->reject();
    QVERIFY(waitAll({first}));
    QVERIFY(first->canceled);
    QCOMPARE(git(root, {QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"), QStringLiteral("HEAD")}).exitCode, 1);

    TrackedJob second = track(m_runner.run(root, empty));
    QVERIFY(QTest::qWaitFor([&window, &dialog] {
        dialog = window.findChild<CommandReviewDialog *>();
        return dialog && dialog->isVisible();
    }));
    dialog->accept();
    QVERIFY(waitAll({second}));
    QVERIFY(second->succeeded);
    QCOMPARE(out(root, {QStringLiteral("log"), QStringLiteral("--format=%s")}), QByteArray("vazio"));
}

void TestM6Dialogs::discardDeclinedKeepsTheFile()
{
    // P8 with "Ver comando": giving up must leave the file where it is, not in the Trash.
    const QString root = makeRepository(QStringLiteral("repo"));
    commitFile(root, QStringLiteral("a.txt"), "registrado\n");
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "trabalho que não pode sumir\n"));
    FolderView tab(&m_runner, m_places, QUrl::fromLocalFile(root));
    QVERIFY(QTest::qWaitFor([&tab] {
        return tab.folderContext()->hasStatus();
    }));
    CommandReview::setCurrent(&m_review);
    m_review.answer = false;
    QSignalSpy finished(tab.fileActions(), &FileActions::finished);
    tab.fileActions()->discardChanges(root + QStringLiteral("/a.txt"), true);
    QVERIFY(QTest::qWaitFor([this] {
        return m_review.count == 1;
    }));
    QTest::qWait(500);
    QCOMPARE(read(root + QStringLiteral("/a.txt")), QByteArray("trabalho que não pode sumir\n"));
    QVERIFY(QDir(m_home.path() + QStringLiteral("/.local/share/Trash/files")).isEmpty());

    m_review.answer = true;
    tab.fileActions()->discardChanges(root + QStringLiteral("/a.txt"), true);
    QVERIFY(finished.wait(30000));
    QCOMPARE(read(root + QStringLiteral("/a.txt")), QByteArray("registrado\n"));
    QCOMPARE(m_review.count, 2);
}

void TestM6Dialogs::commandLogPanel()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    CommandLog::instance()->clear();
    CommandLogPanel panel;
    QVERIFY(!panel.isExpanded());
    QVERIFY(waitFor(m_runner.run(root, GitCommand::user({QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("--allow-empty"), QStringLiteral("-m"), QStringLiteral("x")}).writing()))
                .succeeded);
    QVERIFY(waitFor(m_runner.run(root, GitCommand::automatic({QStringLiteral("status"), QStringLiteral("--porcelain")}))).succeeded);
    QVERIFY(!waitFor(m_runner.run(root, GitCommand::user({QStringLiteral("show"), QStringLiteral("nao-existe")}))).succeeded);
    // The user's commands by default; the automatic ones on request.
    QCOMPARE(panel.visibleRows(), 2);
    panel.setShowAutomatic(true);
    QVERIFY(panel.visibleRows() >= 3); // plus any status still finishing from before
    panel.setShowAutomatic(false);

    panel.setExpanded(true);
    panel.selectRow(1);
    const QString details = panel.detailsText();
    QVERIFY2(details.startsWith(QStringLiteral("$ git -C ")), qPrintable(details));
    QVERIFY(details.contains(QStringLiteral("show nao-existe")));
    QVERIFY(details.contains(QStringLiteral("Exit code: 128")));
    QVERIFY(details.contains(QStringLiteral("fatal:")));
    bool foundCommit = false;
    for (int row = 0; row < CommandLog::instance()->count(); ++row) {
        if (CommandLog::instance()->entry(row).commandLine.endsWith(QStringLiteral("commit -q --allow-empty -m x"))) {
            QCOMPARE(CommandLogModel::resultText(row), QStringLiteral("0"));
            foundCommit = true;
        }
    }
    QVERIFY(foundCommit);
}

void TestM6Dialogs::sendDialogStagingArea()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    commitFile(root, QStringLiteral("a.txt"), "1\n");
    writeFile(root + QStringLiteral("/a.txt"), "2\n");
    writeFile(root + QStringLiteral("/b.txt"), "b\n");
    git(root, {QStringLiteral("add"), QStringLiteral("a.txt")});
    writeFile(root + QStringLiteral("/a.txt"), "3\n"); // staged, with more changes not staged

    AdvancedMode::instance()->setOn(true);
    SendDialog dialog(&m_runner, root);
    QVERIFY(dialog.isAdvancedMode());
    QVERIFY(QTest::qWaitFor([&dialog] {
        return !dialog.isLoading();
    }));
    QTreeWidget *files = dialog.fileList();
    QCOMPARE(itemNamed(files, QStringLiteral("a.txt"))->checkState(0), Qt::PartiallyChecked);
    QCOMPARE(itemNamed(files, QStringLiteral("b.txt"))->checkState(0), Qt::Unchecked);

    // Checking stages, unchecking unstages: the list follows the staging area.
    itemNamed(files, QStringLiteral("b.txt"))->setCheckState(0, Qt::Checked);
    QVERIFY(QTest::qWaitFor([&dialog, files] {
        QTreeWidgetItem *item = itemNamed(files, QStringLiteral("b.txt"));
        return !dialog.isLoading() && !dialog.isBusy() && item && item->checkState(0) == Qt::Checked;
    }));
    QCOMPARE(out(root, {QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--name-only")}), QByteArray("a.txt\nb.txt"));
    itemNamed(files, QStringLiteral("a.txt"))->setCheckState(0, Qt::Unchecked);
    QVERIFY(QTest::qWaitFor([&dialog, files] {
        QTreeWidgetItem *item = itemNamed(files, QStringLiteral("a.txt"));
        return !dialog.isLoading() && !dialog.isBusy() && item && item->checkState(0) == Qt::Unchecked;
    }));
    QCOMPARE(out(root, {QStringLiteral("diff"), QStringLiteral("--cached"), QStringLiteral("--name-only")}), QByteArray("b.txt"));

    dialog.descriptionEdit()->setPlainText(QStringLiteral("só o b"));
    QVERIFY(dialog.canAdvance());
    dialog.advance();
    QVERIFY(QTest::qWaitFor([&dialog] {
        return dialog.isOnSendStep();
    }));
    QCOMPARE(out(root, {QStringLiteral("show"), QStringLiteral("--name-only"), QStringLiteral("--format=")}), QByteArray("b.txt"));
    QCOMPARE(out(root, {QStringLiteral("status"), QStringLiteral("--porcelain")}), QByteArray("M a.txt"));
}

void TestM6Dialogs::receiveDialogRebase()
{
    const QString local = makeBehindServer("do servidor\n", "do servidor\n");
    ReceiveDialog dialog(&m_runner, local);
    dialog.showStrategyChoice();
    dialog.setStrategy(ReceiveFlow::Strategy::Rebase);
    dialog.start();
    QVERIFY(QTest::qWaitFor([&dialog] {
        return !dialog.isBusy();
    },
                            60000));
    QCOMPARE(dialog.lastOutcome(), ReceiveResult::Outcome::Received);
    QVERIFY(out(local, {QStringLiteral("rev-list"), QStringLiteral("--merges"), QStringLiteral("HEAD")}).isEmpty());
    QCOMPARE(out(local, {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")}), QByteArray("g.txt"));
}

void TestM6Dialogs::conflictsDuringRebase()
{
    const QString local = makeBehindServer("do servidor\n", "meu\n");
    git(local, {QStringLiteral("fetch"), QStringLiteral("-q")});
    git(local, {QStringLiteral("rebase"), QStringLiteral("origin/main")}); // stops with a conflict

    ConflictsDialog dialog(&m_runner, local);
    QVERIFY(QTest::qWaitFor([&dialog] {
        return !dialog.isBusy();
    }));
    QVERIFY(dialog.isRebase());
    QCOMPARE(dialog.conflictedPaths(), QStringList{QStringLiteral("f.txt")});
    QVERIFY(!dialog.canFinish());

    writeFile(local + QStringLiteral("/f.txt"), "juntos\n");
    dialog.selectPath(QStringLiteral("f.txt"));
    dialog.markResolved();
    QVERIFY(QTest::qWaitFor([&dialog] {
        return !dialog.isBusy() && dialog.canFinish();
    }));
    QSignalSpy accepted(&dialog, &QDialog::accepted);
    dialog.finishMerge(); // "Continuar rebase"
    QVERIFY(accepted.wait(30000));
    const QString gitDir = QString::fromUtf8(out(local, {QStringLiteral("rev-parse"), QStringLiteral("--absolute-git-dir")}));
    QCOMPARE(pendingOperation(gitDir), PendingOperation::None);
    QCOMPARE(read(local + QStringLiteral("/f.txt")), QByteArray("juntos\n"));
    QVERIFY(out(local, {QStringLiteral("rev-list"), QStringLiteral("--merges"), QStringLiteral("HEAD")}).isEmpty());
}

void TestM6Dialogs::contextBarRebaseAndUpstream()
{
    ContextBar bar;
    RepoContext repository;
    repository.kind = RepoContext::Kind::WorkTree;
    repository.root = QStringLiteral("/tmp/projeto");
    RepositoryStatus status;
    status.valid = true;
    status.branch.detached = true; // as git shows it during a rebase
    bar.showContext(repository, &status, 0, false, true, ContextOffers(), true);
    QVERIFY(bar.messageText().contains(QStringLiteral("rebase")));
    QVERIFY(bar.titleText().contains(QStringLiteral("rebase")));
    QVERIFY(!bar.messageText().contains(QStringLiteral("specific commit")));

    status.branch.detached = false;
    status.branch.head = QStringLiteral("main");
    status.branch.upstream = QStringLiteral("origin/main");
    bar.showContext(repository, &status, 0, false);
    QVERIFY(!bar.detailText().contains(QStringLiteral("origin/main")));
    bar.setAdvancedMode(true);
    bar.showContext(repository, &status, 0, false);
    QVERIFY(bar.detailText().contains(QStringLiteral("Upstream: origin/main")));
}

void TestM6Dialogs::mainWindowSwitches()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    commitFile(root, QStringLiteral("a.txt"), "a\n");
    TranslationCatalogResult translations;
    MainWindow window(QUrl::fromLocalFile(root), translations);
    QAction *send = window.actionCollection()->action(QStringLiteral("send"));
    QAction *advanced = window.actionCollection()->action(QStringLiteral("advanced_mode"));
    QAction *terminal = window.actionCollection()->action(QStringLiteral("open_terminal"));
    QVERIFY(send && advanced && terminal);
    QVERIFY(!send->text().contains(QStringLiteral("push")));

    // Advanced mode: saved, and Git's terms next to the app's (seção 6.4).
    advanced->setChecked(true);
    QVERIFY(AdvancedMode::instance()->isOn());
    QVERIFY(send->text().contains(QStringLiteral("(push)")));
    QVERIFY(window.actionCollection()->action(QStringLiteral("receive"))->text().contains(QStringLiteral("(pull)")));
    advanced->setChecked(false);
    QVERIFY(!send->text().contains(QStringLiteral("push")));

    // "Ver comando" (P7).
    QVERIFY(!window.showsCommands());
    QVERIFY(!CommandReview::current());
    window.setShowCommands(true);
    QVERIFY(CommandReview::current());
    window.setShowCommands(false);
    QVERIFY(!CommandReview::current());

    QVERIFY(window.commandLogPanel());
    QVERIFY(!window.commandLogPanel()->isExpanded());
    window.actionCollection()->action(QStringLiteral("command_log"))->trigger();
    QVERIFY(window.commandLogPanel()->isExpanded());

    QVERIFY(QTest::qWaitFor([terminal] {
        return terminal->isEnabled();
    }));
}

void TestM6Dialogs::serviceMenus()
{
    // The files as deploy.sh installs them, read by KIO itself (seção 7.10).
    const QString target = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/kio/servicemenus");
    QVERIFY(QDir().mkpath(target));
    for (const QString &name : {QStringLiteral("br-waypoint-open.desktop"), QStringLiteral("br-waypoint-send.desktop")}) {
        const QString copy = target + QLatin1Char('/') + name;
        QFile::remove(copy);
        QVERIFY(QFile::copy(QStringLiteral(SERVICEMENUS_DIR "/") + name, copy));
        QFile::setPermissions(copy, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                                        | QFileDevice::ReadOther | QFileDevice::ExeOther);
    }

    const QString folder = makeRepository(QStringLiteral("repo"));
    KFileItemActions actions;
    actions.setItemListProperties(KFileItemListProperties(KFileItemList{KFileItem(QUrl::fromLocalFile(folder))}));
    QMenu menu;
    actions.addActionsTo(&menu, KFileItemActions::MenuActionSource::Services);
    // In the language of the system: the files carry Name[pt_BR] too.
    const QStringList texts = actionTexts(menu);
    QVERIFY2(texts.contains(QStringLiteral("Open in Br Waypoint")) || texts.contains(QStringLiteral("Abrir no Br Waypoint")), qPrintable(texts.join(QLatin1Char('|'))));
    QVERIFY(texts.contains(QStringLiteral("Send Changes…")) || texts.contains(QStringLiteral("Enviar alterações…")));
    QVERIFY(texts.contains(QStringLiteral("Br Waypoint"))); // one submenu for both

    // Not for folders that are not local (X-KDE-Protocols=file).
    KFileItemActions remoteActions;
    remoteActions.setItemListProperties(
        KFileItemListProperties(KFileItemList{KFileItem(QUrl(QStringLiteral("sftp://example.invalid/repo")), QStringLiteral("inode/directory"), S_IFDIR)}));
    QMenu remoteMenu;
    remoteActions.addActionsTo(&remoteMenu, KFileItemActions::MenuActionSource::Services);
    QVERIFY(!actionTexts(remoteMenu).contains(QStringLiteral("Br Waypoint")));
}

void TestM6Dialogs::trustRepositoryFilters()
{
    // seção 16, item 14: the warning, the trust and its withdrawal.
    const QString root = m_dir->filePath(QStringLiteral("filtros"));
    const QString trap = m_dir->filePath(QStringLiteral("marcador"));
    const Run fixture = runFixture(QStringLiteral("make-filter-repo.sh"), {root, trap});
    QCOMPARE(fixture.exitCode, 0);
    FilterTrust::instance()->follow(&m_runner);

    FolderView view(&m_runner, m_places, QUrl::fromLocalFile(root));
    QVERIFY(QTest::qWaitFor([&view] {
        return view.folderContext()->hasStatus();
    }));
    QCOMPARE(view.folderContext()->repositoryFilters(), QStringList{QStringLiteral("evil")});
    QVERIFY(view.contextBar()->isTrustFiltersOffered());
    QVERIFY(view.contextBar()->messageText().contains(QStringLiteral("evil")));
    QVERIFY(!QFile::exists(trap));

    QVERIFY(view.trustFilters(true));
    QVERIFY(FilterTrust::instance()->isTrusted(root));
    QVERIFY(QTest::qWaitFor([&view] {
        return view.folderContext()->filtersTrusted();
    }));
    QVERIFY(!view.contextBar()->isTrustFiltersOffered());
    QVERIFY(view.contextBar()->detailText().contains(QStringLiteral("Own filters trusted")));
    QVERIFY(QFile::exists(trap)); // the trusted filter ran

    view.stopTrustingFilters();
    QVERIFY(!FilterTrust::instance()->isTrusted(root));
    QVERIFY(QTest::qWaitFor([&view] {
        return view.folderContext()->hasStatus() && !view.folderContext()->filtersTrusted() && view.contextBar()->isTrustFiltersOffered();
    }));
}

void TestM6Dialogs::screenshotsForReview()
{
    const QString folder = qEnvironmentVariable("BR_WAYPOINT_SCREENSHOT_DIR");
    if (folder.isEmpty()) {
        QSKIP("set BR_WAYPOINT_SCREENSHOT_DIR=<folder> to save screenshots");
    }
    const QString root = makeRepository(QStringLiteral("meu projeto"));
    commitFile(root, QStringLiteral("a.txt"), "1\n");
    writeFile(root + QStringLiteral("/a.txt"), "2\n");
    writeFile(root + QStringLiteral("/b.txt"), "b\n");

    TranslationCatalogResult translations;
    MainWindow window(QUrl::fromLocalFile(root), translations);
    window.resize(1100, 720);
    window.show();
    window.actionCollection()->action(QStringLiteral("advanced_mode"))->setChecked(true);
    window.commandLogPanel()->setExpanded(true);
    QVERIFY(QTest::qWaitFor([&window] {
        return window.currentFolderView() && window.currentFolderView()->folderContext()->hasStatus();
    }));
    QVERIFY(waitFor(m_runner.run(root, GitCommand::user({QStringLiteral("show"), QStringLiteral("nao-existe")}))).finished);
    window.commandLogPanel()->selectRow(window.commandLogPanel()->visibleRows() - 1);
    QTest::qWait(400);
    QVERIFY(window.grab().save(folder + QStringLiteral("/janela-avancado.png")));

    SendDialog send(&m_runner, root);
    send.resize(640, 560);
    send.show();
    QVERIFY(QTest::qWaitFor([&send] {
        return !send.isLoading();
    }));
    QTest::qWait(300);
    QVERIFY(send.grab().save(folder + QStringLiteral("/enviar-avancado.png")));

    CommandReviewDialog review({QStringLiteral("git -C '/home/ana/meu projeto' reset -q"),
                                QStringLiteral("git -C '/home/ana/meu projeto' --literal-pathspecs add -A --pathspec-from-file=- --pathspec-file-nul"),
                                QStringLiteral("git -C '/home/ana/meu projeto' commit -q -F -")},
                               root);
    review.show();
    QTest::qWait(300);
    QVERIFY(review.grab().save(folder + QStringLiteral("/ver-comando.png")));
}

QTEST_MAIN(TestM6Dialogs)

#include "tst_m6dialogs.moc"

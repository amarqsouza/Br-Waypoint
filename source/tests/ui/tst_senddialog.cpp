#include "dialogs/senddialog.h"
#include "testsupport.h"
#include "views/foldercontext.h"
#include "views/folderview.h"
#include "window/mainwindow.h"

#include <KActionCollection>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QAction>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QStandardPaths>
#include <QToolButton>
#include <QTreeWidget>

using namespace Waypoint;
using namespace TestSupport;

namespace
{
bool waitLoaded(SendDialog &dialog)
{
    return QTest::qWaitFor(
        [&dialog] {
            return !dialog.isLoading();
        },
        30000);
}

bool waitIdle(SendDialog &dialog)
{
    QTest::qWait(50);
    return QTest::qWaitFor(
        [&dialog] {
            return !dialog.isBusy();
        },
        60000);
}

void type(SendDialog &dialog, const QString &text)
{
    dialog.descriptionEdit()->setPlainText(text);
}

QAction *uncheckAction(SendDialog &dialog, bool sizeWarning)
{
    // The "Uncheck These Files" actions: the first belongs to the size warning.
    QList<QAction *> found;
    const QList<QAction *> actions = dialog.findChildren<QAction *>();
    for (QAction *action : actions) {
        if (action->text() == QLatin1String("Uncheck These Files")) {
            found << action;
        }
    }
    return found.size() == 2 ? found.at(sizeWarning ? 0 : 1) : nullptr;
}
} // namespace

/** The "Enviar" dialog (specs.md, seções 7.3 e 17.1). */
class TestSendDialog : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void emptyDescriptionCannotAdvance();
    void sizeAndSecretWarnings();
    void recordsTheCheckedFilesAndSends();
    void sendRightAfterRecording();
    void asksForNameAndEmail();
    void repositoryWithoutServer();
    void windowActionsFollowTheRepository();
    void sendOptionOpensTheDialog();
    void screenshotsForReview();

private:
    QString makeRepository(const QString &name);
    QString makeServerFor(const QString &root);

    QTemporaryDir m_home;
    std::unique_ptr<QTemporaryDir> m_dir;
    GitRunner m_runner;
};

void TestSendDialog::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
    KLocalizedString::setApplicationDomain(QByteArrayLiteral("br-waypoint"));
}

void TestSendDialog::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
}

QString TestSendDialog::makeRepository(const QString &name)
{
    const QString root = m_dir->filePath(name);
    QDir().mkpath(root);
    git(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    writeFile(root + QStringLiteral("/a.txt"), "1\n");
    git(root, {QStringLiteral("add"), QStringLiteral("-A")});
    git(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("inicial")});
    return QFileInfo(root).canonicalFilePath();
}

QString TestSendDialog::makeServerFor(const QString &root)
{
    const QString server = m_dir->filePath(QStringLiteral("servidor.git"));
    git(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), server});
    git(root, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), server});
    return server;
}

void TestSendDialog::emptyDescriptionCannotAdvance()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "2\n"));

    SendDialog dialog(&m_runner, root);
    QVERIFY(waitLoaded(dialog));
    QCOMPARE(dialog.fileList()->topLevelItemCount(), 1);
    QCOMPARE(dialog.fileList()->topLevelItem(0)->checkState(0), Qt::Checked);
    QVERIFY(!dialog.canAdvance());

    type(dialog, QStringLiteral("   \n\ndetalhes sem título"));
    QVERIFY(!dialog.canAdvance());

    type(dialog, QStringLiteral("Título"));
    QVERIFY(dialog.canAdvance());

    // Nothing checked: nothing to record.
    dialog.fileList()->topLevelItem(0)->setCheckState(0, Qt::Unchecked);
    QVERIFY(!dialog.canAdvance());

    type(dialog, QString(80, QLatin1Char('x')));
    QVERIFY(dialog.titleCounterText().contains(QStringLiteral("80")));
}

void TestSendDialog::sizeAndSecretWarnings()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    QVERIFY(writeFile(root + QStringLiteral("/.env"), "SENHA=1\n"));
    QVERIFY(writeFile(root + QStringLiteral("/chave.pem"), "x\n"));
    QFile big(root + QStringLiteral("/video.mp4"));
    QVERIFY(big.open(QIODevice::WriteOnly) && big.resize(60LL * 1024 * 1024));
    big.close();
    QFile huge(root + QStringLiteral("/backup.zip"));
    QVERIFY(huge.open(QIODevice::WriteOnly) && huge.resize(110LL * 1024 * 1024));
    huge.close();

    SendDialog dialog(&m_runner, root);
    QVERIFY(waitLoaded(dialog));
    QCOMPARE(dialog.fileList()->topLevelItemCount(), 4);

    QVERIFY(dialog.isSizeWarningVisible());
    QVERIFY(dialog.sizeWarningText().contains(QStringLiteral("100 MB")));
    QVERIFY(dialog.sizeWarningText().contains(QStringLiteral("backup.zip")));
    QVERIFY(dialog.sizeWarningText().contains(QStringLiteral("video.mp4")));
    QVERIFY(dialog.isSecretWarningVisible());
    QVERIFY(dialog.secretWarningText().contains(QStringLiteral(".env")));
    QVERIFY(dialog.secretWarningText().contains(QStringLiteral("chave.pem")));

    QAction *uncheckLarge = uncheckAction(dialog, true);
    QVERIFY(uncheckLarge);
    uncheckLarge->trigger();
    QVERIFY(!dialog.isSizeWarningVisible());
    QAction *uncheckSecrets = uncheckAction(dialog, false);
    QVERIFY(uncheckSecrets);
    uncheckSecrets->trigger();
    QVERIFY(!dialog.isSecretWarningVisible());
}

void TestSendDialog::recordsTheCheckedFilesAndSends()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    const QString server = makeServerFor(root);
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "2\n"));
    QVERIFY(writeFile(root + QStringLiteral("/fica.txt"), "não\n"));

    SendDialog dialog(&m_runner, root);
    QSignalSpy changed(&dialog, &SendDialog::repositoryChanged);
    QVERIFY(waitLoaded(dialog));
    for (int i = 0; i < dialog.fileList()->topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = dialog.fileList()->topLevelItem(i);
        if (item->text(0) == QLatin1String("fica.txt")) {
            item->setCheckState(0, Qt::Unchecked);
        }
    }
    type(dialog, QStringLiteral("Primeiro envio\n\nPelo diálogo."));
    dialog.advance();
    QVERIFY(QTest::qWaitFor([&dialog] {
        return dialog.isOnSendStep();
    }));
    QVERIFY(!changed.isEmpty());
    QCOMPARE(QString::fromUtf8(git(root, {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")}).out).trimmed(), QStringLiteral("Primeiro envio"));
    QCOMPARE(QString::fromUtf8(git(root, {QStringLiteral("status"), QStringLiteral("--porcelain")}).out).trimmed(), QStringLiteral("?? fica.txt"));

    // First send: a new branch on the server, so the destination is shown first.
    dialog.startSending();
    QVERIFY(waitIdle(dialog));
    QVERIFY(!dialog.isSent());
    dialog.startSending();
    QVERIFY(waitIdle(dialog));
    QVERIFY2(dialog.isSent(), qPrintable(dialog.sendMessageText()));
    QCOMPARE(git(server, {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s"), QStringLiteral("main")}).out.trimmed(), QByteArray("Primeiro envio"));
}

void TestSendDialog::sendRightAfterRecording()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    makeServerFor(root);
    GIT_OK(root, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "3\n"));

    SendDialog dialog(&m_runner, root);
    QVERIFY(waitLoaded(dialog));
    type(dialog, QStringLiteral("Direto"));
    dialog.setSendRightAway(true);
    dialog.advance();
    QVERIFY(QTest::qWaitFor(
        [&dialog] {
            return dialog.isSent();
        },
        60000));
}

void TestSendDialog::asksForNameAndEmail()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "2\n"));
    for (const char *name : {"GIT_AUTHOR_NAME", "GIT_AUTHOR_EMAIL", "GIT_COMMITTER_NAME", "GIT_COMMITTER_EMAIL"}) {
        qunsetenv(name);
    }

    SendDialog dialog(&m_runner, root);
    QVERIFY(waitLoaded(dialog));
    QVERIFY(dialog.isIdentityAsked());
    type(dialog, QStringLiteral("Com identidade"));
    QVERIFY(!dialog.canAdvance());
    dialog.nameEdit()->setText(QStringLiteral("Ana Ção"));
    dialog.emailEdit()->setText(QStringLiteral("sem-arroba"));
    QVERIFY(!dialog.canAdvance());
    dialog.emailEdit()->setText(QStringLiteral("ana@example.invalid"));
    QVERIFY(dialog.canAdvance());

    dialog.advance();
    QVERIFY(QTest::qWaitFor([&dialog] {
        return dialog.isOnSendStep();
    }));
    // Saved in the global settings, so the next commits do not ask again.
    QCOMPARE(git(root, {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("user.name")}).out.trimmed(), QByteArray("Ana Ção"));
    QCOMPARE(git(root, {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%an <%ae>")}).out.trimmed(), QByteArray("Ana Ção <ana@example.invalid>"));

    isolateGit(m_home); // the environment of the other tests
    GIT_OK(root, {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--unset"), QStringLiteral("user.name")});
    GIT_OK(root, {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--unset"), QStringLiteral("user.email")});
}

void TestSendDialog::repositoryWithoutServer()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "2\n"));

    SendDialog dialog(&m_runner, root);
    QVERIFY(waitLoaded(dialog));
    type(dialog, QStringLiteral("Local"));
    dialog.advance();
    QVERIFY(QTest::qWaitFor([&dialog] {
        return dialog.isOnSendStep();
    }));
    dialog.startSending();
    QVERIFY(waitIdle(dialog));
    QVERIFY(dialog.sendMessageText().contains(QStringLiteral("not connected to a server")));
    QVERIFY(!dialog.isSent());
    QVERIFY(dialog.isConnectOffered()); // seção 9: "Conectar a um servidor"
    QVERIFY(!dialog.isIdentitiesOffered());
}

void TestSendDialog::windowActionsFollowTheRepository()
{
    KSharedConfig::openConfig()->deleteGroup(QStringLiteral("Repositories"));
    const QString root = makeRepository(QStringLiteral("repo"));
    MainWindow window(QUrl::fromLocalFile(m_dir->path()), TranslationCatalogResult{});
    QAction *send = window.actionCollection()->action(QStringLiteral("send"));
    QAction *undo = window.actionCollection()->action(QStringLiteral("undo_commit"));
    QVERIFY(send && undo);

    // Outside a repository.
    QVERIFY(QTest::qWaitFor([&window] {
        return window.currentFolderView()->folderContext()->hasContext();
    }));
    QVERIFY(!send->isEnabled());

    window.currentFolderView()->setUrl(QUrl::fromLocalFile(root));
    QVERIFY(QTest::qWaitFor([send] {
        return send->isEnabled();
    }));
    QVERIFY(undo->isEnabled());

    // Detached HEAD: sending is off (seção 9).
    GIT_OK(root, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("--detach")});
    window.currentFolderView()->reload();
    QVERIFY(QTest::qWaitFor([send] {
        return !send->isEnabled();
    }));
}

void TestSendDialog::sendOptionOpensTheDialog()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "2\n"));
    MainWindow window(QUrl::fromLocalFile(root), TranslationCatalogResult{});
    window.requestSendDialog();
    QVERIFY(QTest::qWaitFor([&window] {
        return window.findChild<SendDialog *>() != nullptr;
    }));
}

void TestSendDialog::screenshotsForReview()
{
    // Only on request: BR_WAYPOINT_SCREENSHOT_DIR=<folder> saves both steps.
    const QString folder = qEnvironmentVariable("BR_WAYPOINT_SCREENSHOT_DIR");
    if (folder.isEmpty()) {
        QSKIP("set BR_WAYPOINT_SCREENSHOT_DIR=<folder> to save screenshots");
    }
    const QString root = makeRepository(QStringLiteral("site-da-loja"));
    makeServerFor(root);
    QVERIFY(writeFile(root + QStringLiteral("/a.txt"), "2\n"));
    QVERIFY(writeFile(root + QStringLiteral("/contato.html"), "novo\n"));
    QVERIFY(writeFile(root + QStringLiteral("/.env"), "SENHA=1\n"));
    QFile big(root + QStringLiteral("/video da loja.mp4"));
    QVERIFY(big.open(QIODevice::WriteOnly) && big.resize(60LL * 1024 * 1024));
    big.close();

    SendDialog dialog(&m_runner, root);
    dialog.resize(680, 620);
    dialog.show();
    QVERIFY(waitLoaded(dialog));
    type(dialog, QStringLiteral("Página de contato e vídeo da loja\n\nInclui o formulário novo."));
    const QList<QToolButton *> toggles = dialog.findChildren<QToolButton *>();
    for (QToolButton *toggle : toggles) {
        if (toggle->isCheckable()) {
            toggle->setChecked(true);
        }
    }
    QTest::qWait(300);
    QVERIFY(dialog.grab().save(folder + QStringLiteral("/enviar-passo1.png")));

    uncheckAction(dialog, true)->trigger();
    uncheckAction(dialog, false)->trigger();
    dialog.advance();
    QVERIFY(QTest::qWaitFor([&dialog] {
        return dialog.isOnSendStep();
    }));
    dialog.startSending();
    QVERIFY(waitIdle(dialog));
    QTest::qWait(300);
    QVERIFY(dialog.grab().save(folder + QStringLiteral("/enviar-passo2.png")));
}

QTEST_MAIN(TestSendDialog)

#include "tst_senddialog.moc"

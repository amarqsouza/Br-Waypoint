#include "dialogs/conflictsdialog.h"
#include "dialogs/historydialog.h"
#include "dialogs/receivedialog.h"
#include "dialogs/senddialog.h"
#include "testsupport.h"
#include "views/fileactions.h"
#include "views/foldercontext.h"
#include "views/folderview.h"

#include <KFilePlacesModel>
#include <KLocalizedString>

#include <QPlainTextEdit>
#include <QPushButton>
#include <QStandardPaths>

using namespace Waypoint;
using namespace TestSupport;

namespace
{
QByteArray read(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>");
}

template<typename Dialog>
bool waitIdle(Dialog &dialog)
{
    QTest::qWait(50);
    return QTest::qWaitFor(
        [&dialog] {
            return !dialog.isBusy();
        },
        60000);
}
} // namespace

/** The screens of M4 (specs.md, seções 6.2, 6.3, 7.4 a 7.8). */
class TestM4Dialogs : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void conflictsScreen();
    void cancelMerge();
    void receiveDialog();
    void sendReceivesAndTriesAgain();
    void historyAndRestore();
    void discardGoesToTheTrash();
    void ignoreAndKeepEmptyFolder();
    void screenshotsForReview();

private:
    QString makeRepository(const QString &name);
    void commitFile(const QString &root, const QString &file, const QByteArray &content);
    QString makeConflicts();
    FolderView *openTab(const QString &root);

    QTemporaryDir m_home;
    std::unique_ptr<QTemporaryDir> m_dir;
    GitRunner m_runner;
    KFilePlacesModel *m_places = nullptr;
    std::unique_ptr<FolderView> m_tab;
};

void TestM4Dialogs::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
    // The KDE Trash of this test lives in its own temporary home.
    qputenv("XDG_DATA_HOME", (m_home.path() + QStringLiteral("/.local/share")).toUtf8());
    KLocalizedString::setApplicationDomain(QByteArrayLiteral("br-waypoint"));
    m_places = new KFilePlacesModel(this);
}

void TestM4Dialogs::init()
{
    m_tab.reset();
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
}

QString TestM4Dialogs::makeRepository(const QString &name)
{
    const QString root = m_dir->filePath(name);
    QDir().mkpath(root);
    git(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    return QFileInfo(root).canonicalFilePath();
}

void TestM4Dialogs::commitFile(const QString &root, const QString &file, const QByteArray &content)
{
    writeFile(root + QLatin1Char('/') + file, content);
    git(root, {QStringLiteral("add"), QStringLiteral("-A")});
    git(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("muda ") + file});
}

QString TestM4Dialogs::makeConflicts()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    commitFile(root, QStringLiteral("ambos.txt"), "base\n");
    commitFile(root, QStringLiteral("apagado-la.txt"), "base\n");
    commitFile(root, QStringLiteral("apagado-aqui.txt"), "base\n");
    git(root, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("servidor")});
    writeFile(root + QStringLiteral("/ambos.txt"), "do servidor\n");
    writeFile(root + QStringLiteral("/novo.txt"), "do servidor\n");
    QFile::remove(root + QStringLiteral("/apagado-la.txt"));
    writeFile(root + QStringLiteral("/apagado-aqui.txt"), "mudado no servidor\n");
    git(root, {QStringLiteral("add"), QStringLiteral("-A")});
    git(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("servidor")});
    git(root, {QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("main")});
    writeFile(root + QStringLiteral("/ambos.txt"), "daqui\n");
    writeFile(root + QStringLiteral("/novo.txt"), "daqui\n");
    writeFile(root + QStringLiteral("/apagado-la.txt"), "mudado aqui\n");
    QFile::remove(root + QStringLiteral("/apagado-aqui.txt"));
    git(root, {QStringLiteral("add"), QStringLiteral("-A")});
    git(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("aqui")});
    git(root, {QStringLiteral("merge"), QStringLiteral("--no-edit"), QStringLiteral("servidor")});
    // A stand-in for KDiff3 that takes the server's version.
    git(root, {QStringLiteral("config"), QStringLiteral("merge.tool"), QStringLiteral("deteste")});
    git(root, {QStringLiteral("config"), QStringLiteral("mergetool.deteste.cmd"), QStringLiteral("cp \"$REMOTE\" \"$MERGED\"")});
    git(root, {QStringLiteral("config"), QStringLiteral("mergetool.deteste.trustExitCode"), QStringLiteral("true")});
    return root;
}

FolderView *TestM4Dialogs::openTab(const QString &root)
{
    m_tab = std::make_unique<FolderView>(&m_runner, m_places, QUrl::fromLocalFile(root));
    FolderContext *context = m_tab->folderContext();
    (void)QTest::qWaitFor(
        [context] {
            return context->hasStatus();
        },
        30000);
    return m_tab.get();
}

void TestM4Dialogs::conflictsScreen()
{
    const QString root = makeConflicts();
    ConflictsDialog dialog(&m_runner, root);
    QVERIFY(waitIdle(dialog));
    QCOMPARE(dialog.conflictedPaths().size(), 4);
    QVERIFY(!dialog.canFinish());

    dialog.selectPath(QStringLiteral("ambos.txt"));
    dialog.openInMergeTool();
    QVERIFY(waitIdle(dialog));
    QVERIFY(!dialog.conflictedPaths().contains(QStringLiteral("ambos.txt")));
    QCOMPARE(read(root + QStringLiteral("/ambos.txt")), QByteArray("do servidor\n"));

    dialog.selectPath(QStringLiteral("apagado-la.txt"));
    dialog.keepFile();
    QVERIFY(waitIdle(dialog));
    dialog.selectPath(QStringLiteral("apagado-aqui.txt"));
    dialog.removeFile();
    QVERIFY(waitIdle(dialog));
    QVERIFY(writeFile(root + QStringLiteral("/novo.txt"), "juntado à mão\n"));
    dialog.selectPath(QStringLiteral("novo.txt"));
    dialog.markResolved();
    QVERIFY(waitIdle(dialog));

    QVERIFY(dialog.conflictedPaths().isEmpty());
    QVERIFY(dialog.canFinish());
    dialog.finishMerge();
    QVERIFY(QTest::qWaitFor([&dialog] {
        return dialog.result() == QDialog::Accepted;
    }));
    QCOMPARE(git(root, {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%P")}).out.trimmed().split(' ').size(), 2);
    QVERIFY(!QFile::exists(root + QStringLiteral("/.git/MERGE_HEAD")));
}

void TestM4Dialogs::cancelMerge()
{
    const QString root = makeConflicts();
    ConflictsDialog dialog(&m_runner, root);
    QVERIFY(waitIdle(dialog));
    dialog.abortMerge(true);
    QVERIFY(QTest::qWaitFor([&dialog] {
        return dialog.result() == QDialog::Accepted;
    }));
    QVERIFY(!QFile::exists(root + QStringLiteral("/.git/MERGE_HEAD")));
    QCOMPARE(read(root + QStringLiteral("/ambos.txt")), QByteArray("daqui\n"));
}

void TestM4Dialogs::receiveDialog()
{
    const QString server = m_dir->filePath(QStringLiteral("servidor.git"));
    GIT_OK(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), server});
    const QString mine = m_dir->filePath(QStringLiteral("meu"));
    const QString theirs = m_dir->filePath(QStringLiteral("outro"));
    GIT_OK(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, mine});
    commitFile(mine, QStringLiteral("a.txt"), "base\n");
    GIT_OK(mine, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
    GIT_OK(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, theirs});
    commitFile(theirs, QStringLiteral("b.txt"), "b\n");
    GIT_OK(theirs, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("main")});

    ReceiveDialog dialog(&m_runner, mine);
    QSignalSpy changed(&dialog, &ReceiveDialog::repositoryChanged);
    dialog.start();
    QVERIFY(waitIdle(dialog));
    QCOMPARE(dialog.lastOutcome(), ReceiveResult::Outcome::Received);
    QVERIFY(dialog.messageText().contains(QStringLiteral("Received 1 commit")));
    QCOMPARE(changed.size(), 1);

    // A conflict: the dialog sends the user to the conflicts screen.
    commitFile(theirs, QStringLiteral("a.txt"), "deles\n");
    GIT_OK(theirs, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("main")});
    commitFile(mine, QStringLiteral("a.txt"), "meu\n");
    ReceiveDialog second(&m_runner, mine);
    QSignalSpy conflicts(&second, &ReceiveDialog::conflictsRequested);
    second.start();
    QVERIFY(waitIdle(second));
    QCOMPARE(second.lastOutcome(), ReceiveResult::Outcome::Conflicts);
    const QList<QPushButton *> buttons = second.findChildren<QPushButton *>();
    for (QPushButton *button : buttons) {
        if (button->text() == QStringLiteral("Resolve Conflicts…") && !button->isHidden()) {
            button->click();
        }
    }
    QCOMPARE(conflicts.size(), 1);
}

void TestM4Dialogs::sendReceivesAndTriesAgain()
{
    const QString server = m_dir->filePath(QStringLiteral("servidor.git"));
    GIT_OK(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), server});
    const QString mine = m_dir->filePath(QStringLiteral("meu"));
    const QString theirs = m_dir->filePath(QStringLiteral("outro"));
    GIT_OK(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, mine});
    commitFile(mine, QStringLiteral("a.txt"), "a\n");
    GIT_OK(mine, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")});
    GIT_OK(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), server, theirs});
    commitFile(theirs, QStringLiteral("b.txt"), "b\n");
    GIT_OK(theirs, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("main")});
    QVERIFY(writeFile(mine + QStringLiteral("/c.txt"), "c\n"));

    SendDialog dialog(&m_runner, mine);
    QVERIFY(QTest::qWaitFor([&dialog] {
        return !dialog.isLoading();
    }));
    dialog.descriptionEdit()->setPlainText(QStringLiteral("Meu registro"));
    dialog.advance();
    QVERIFY(QTest::qWaitFor([&dialog] {
        return dialog.isOnSendStep();
    }));
    dialog.startSending();
    QVERIFY(waitIdle(dialog));
    QVERIFY(dialog.sendMessageText().contains(QStringLiteral("The server has changes")));

    // seção 9: "Receber e tentar de novo".
    QPushButton *receive = nullptr;
    for (QPushButton *button : dialog.findChildren<QPushButton *>()) {
        if (button->text() == QLatin1String("Receive and Try Again")) {
            receive = button;
        }
    }
    QVERIFY(receive && !receive->isHidden());
    receive->click();
    QVERIFY(QTest::qWaitFor(
        [&dialog] {
            return dialog.isSent();
        },
        60000));
    QVERIFY(QFile::exists(mine + QStringLiteral("/b.txt")));
}

void TestM4Dialogs::historyAndRestore()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    commitFile(root, QStringLiteral("texto.txt"), "versão 1\n");
    commitFile(root, QStringLiteral("texto.txt"), "versão 2\n");
    commitFile(root, QStringLiteral("outro.txt"), "x\n");
    QVERIFY(writeFile(root + QStringLiteral("/texto.txt"), "trabalho não registrado\n"));

    HistoryDialog repository(&m_runner, root);
    QVERIFY(waitIdle(repository));
    QCOMPARE(repository.commitCount(), 3);
    QVERIFY(!repository.canLoadMore());
    repository.selectCommit(0);
    QCOMPARE(repository.selectedCommitFiles(), QStringList{QStringLiteral("outro.txt")});

    HistoryDialog file(&m_runner, root, QStringLiteral("texto.txt"), true);
    QVERIFY(waitIdle(file));
    QCOMPARE(file.commitCount(), 2);
    file.selectCommit(1); // the oldest: "versão 1"
    file.restoreSelected(true);
    QVERIFY(QTest::qWaitFor([&file] {
        return file.messageText().contains(QStringLiteral("Version restored"));
    }));
    QCOMPARE(read(root + QStringLiteral("/texto.txt")), QByteArray("versão 1\n"));
    // The work that was there went to the Trash, not away.
    QCOMPARE(read(m_home.path() + QStringLiteral("/.local/share/Trash/files/texto.txt")), QByteArray("trabalho não registrado\n"));
}

void TestM4Dialogs::discardGoesToTheTrash()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    commitFile(root, QStringLiteral("doc/a.txt"), "registrado\n");
    QVERIFY(writeFile(root + QStringLiteral("/doc/a.txt"), "rascunho que some\n"));
    QVERIFY(writeFile(root + QStringLiteral("/doc/novo.txt"), "novo que some\n"));

    FolderView *tab = openTab(root);
    QSignalSpy finished(tab->fileActions(), &FileActions::finished);
    tab->fileActions()->discardChanges(root + QStringLiteral("/doc"), true);
    QVERIFY(finished.wait(30000));
    QVERIFY2(finished.constFirst().at(0).toBool(), qPrintable(finished.constFirst().at(1).toString()));

    QCOMPARE(read(root + QStringLiteral("/doc/a.txt")), QByteArray("registrado\n"));
    QVERIFY(!QFile::exists(root + QStringLiteral("/doc/novo.txt")));
    const QString trash = m_home.path() + QStringLiteral("/.local/share/Trash/files");
    QStringList contents;
    for (const QFileInfo &entry : QDir(trash).entryInfoList(QDir::Files)) {
        contents << QString::fromUtf8(read(entry.absoluteFilePath()).trimmed());
    }
    QVERIFY(contents.contains(QStringLiteral("rascunho que some")));
    QVERIFY(contents.contains(QStringLiteral("novo que some")));
}

void TestM4Dialogs::ignoreAndKeepEmptyFolder()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    commitFile(root, QStringLiteral("a.txt"), "a\n");
    QVERIFY(writeFile(root + QStringLiteral("/registro.log"), "x\n"));
    QVERIFY(writeFile(root + QStringLiteral("/rascunho*.md"), "x\n"));
    QVERIFY(QDir().mkpath(root + QStringLiteral("/imagens")));

    FolderView *tab = openTab(root);
    FolderContext *context = tab->folderContext();
    const std::optional<FileMark> empty = context->markFor(root + QStringLiteral("/imagens"), true);
    QVERIFY(empty && empty->emptyFolder);

    QSignalSpy finished(tab->fileActions(), &FileActions::finished);
    tab->fileActions()->ignore(root + QStringLiteral("/registro.log"), false, FileActions::IgnoreScope::Extension);
    tab->fileActions()->ignore(root + QStringLiteral("/rascunho*.md"), false, FileActions::IgnoreScope::ThisPath);
    tab->fileActions()->keepEmptyFolder(root + QStringLiteral("/imagens"));
    QCOMPARE(finished.size(), 3);
    QCOMPARE(read(root + QStringLiteral("/.gitignore")), QByteArray("*.log\n/rascunho\\*.md\n"));
    QVERIFY(QFile::exists(root + QStringLiteral("/imagens/.gitkeep")));

    QVERIFY(QTest::qWaitFor([context, root] {
        const std::optional<FileMark> mark = context->markFor(root + QStringLiteral("/registro.log"), false);
        return mark && mark->state == FileState::Ignored;
    }));
    const std::optional<FileMark> kept = context->markFor(root + QStringLiteral("/imagens"), true);
    QVERIFY(kept && !kept->emptyFolder && kept->state == FileState::New);
}

void TestM4Dialogs::screenshotsForReview()
{
    const QString folder = qEnvironmentVariable("BR_WAYPOINT_SCREENSHOT_DIR");
    if (folder.isEmpty()) {
        QSKIP("set BR_WAYPOINT_SCREENSHOT_DIR=<folder> to save screenshots");
    }
    const QString root = makeConflicts();
    ConflictsDialog conflicts(&m_runner, root);
    conflicts.resize(700, 420);
    conflicts.show();
    QVERIFY(waitIdle(conflicts));
    conflicts.selectPath(QStringLiteral("apagado-la.txt"));
    QTest::qWait(300);
    QVERIFY(conflicts.grab().save(folder + QStringLiteral("/conflitos.png")));
    conflicts.abortMerge(true);
    QTest::qWait(500);

    HistoryDialog history(&m_runner, root);
    history.resize(820, 560);
    history.show();
    QVERIFY(waitIdle(history));
    history.selectCommit(1);
    QTest::qWait(300);
    QVERIFY(history.grab().save(folder + QStringLiteral("/historico.png")));
}

QTEST_MAIN(TestM4Dialogs)

#include "tst_m4dialogs.moc"

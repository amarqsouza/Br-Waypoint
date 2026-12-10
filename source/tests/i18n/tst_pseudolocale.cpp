#include "dialogs/clonedialog.h"
#include "dialogs/commandreviewdialog.h"
#include "dialogs/conflictsdialog.h"
#include "dialogs/connectwizard.h"
#include "dialogs/firstusedialog.h"
#include "dialogs/historydialog.h"
#include "dialogs/identitiesdialog.h"
#include "dialogs/receivedialog.h"
#include "dialogs/senddialog.h"
#include "i18n/languagedialog.h"
#include "sidebar/repositorylist.h"
#include "sidebar/repositoryscandialog.h"
#include "views/foldercontext.h"
#include "views/folderview.h"
#include "window/contextbar.h"
#include "window/mainwindow.h"

#include "../core/testsupport.h"

#include <KActionCollection>
#include <KDirOperator>
#include <KFilePlacesView>
#include <KLocalizedString>
#include <KMessageWidget>
#include <KUrlNavigator>
#include <KUrlRequester>

#include <QAbstractButton>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QPlainTextEdit>
#include <QProcess>
#include <QStandardPaths>
#include <QTabBar>
#include <QTabWidget>
#include <QToolBar>
#include <QTreeView>
#include <QTreeWidget>
#include <QWizard>

using namespace Waypoint;
using namespace TestSupport;

namespace
{
const QChar openMark(0x27e6); // ⟦
}

/**
 * Pseudolocalization (specs.md, seções 10.3 e 17.1): a test language where
 * every translated text becomes ⟦text⟧. Any text on screen without the marks
 * did not go through the translation system. Data (paths, names of files and
 * repositories, addresses) is allowed as it is.
 */
class TestPseudoLocale : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void mainWindow();
    void dialogs();
    void connectWizard();
    void contextBarStates();

private:
    void check(QWidget *root, const QString &where);
    void checkText(const QString &text, const QString &where);
    bool isData(const QString &text) const;
    QString makeRepository();

    QTemporaryDir m_home;
    QTemporaryDir m_locales;
    std::unique_ptr<QTemporaryDir> m_dir;
    GitRunner m_runner;
    QStringList m_leaks;
    QStringList m_data;
};

void TestPseudoLocale::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_home.isValid());
    QVERIFY(m_locales.isValid());
    isolateGit(m_home);

    // The test language, made from the template by gettext's own tools.
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    const auto run = [&](const QString &program, const QStringList &arguments) {
        QProcess process;
        process.setProcessEnvironment(environment);
        process.setWorkingDirectory(m_locales.path());
        process.start(program, arguments);
        process.waitForFinished(60000);
        return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    };
    QVERIFY(run(QStringLiteral("msginit"),
                {QStringLiteral("--no-translator"),
                 QStringLiteral("--no-wrap"),
                 QStringLiteral("-l"),
                 QStringLiteral("en_US.UTF-8"),
                 QStringLiteral("-i"),
                 QStringLiteral(PO_SOURCE_DIR "/br-waypoint.pot"),
                 QStringLiteral("-o"),
                 QStringLiteral("en.po")}));
    QVERIFY(run(QStringLiteral("msgfilter"),
                {QStringLiteral("--keep-header"),
                 QStringLiteral("--no-wrap"),
                 QStringLiteral("-i"),
                 QStringLiteral("en.po"),
                 QStringLiteral("-o"),
                 QStringLiteral("pseudo.po"),
                 QStringLiteral("sed"),
                 QStringLiteral("-e"),
                 QStringLiteral("s/^/⟦/"),
                 QStringLiteral("-e"),
                 QStringLiteral("s/$/⟧/")}));
    QVERIFY(QDir().mkpath(m_locales.filePath(QStringLiteral("x-test/LC_MESSAGES"))));
    QVERIFY(run(QStringLiteral("msgfmt"), {QStringLiteral("-o"), QStringLiteral("x-test/LC_MESSAGES/br-waypoint.mo"), QStringLiteral("pseudo.po")}));

    // Before the first i18n call: KI18n keeps the catalogs it opened.
    KLocalizedString::setApplicationDomain(QByteArrayLiteral("br-waypoint"));
    KLocalizedString::addDomainLocaleDir(QByteArrayLiteral("br-waypoint"), m_locales.path());
    KLocalizedString::setLanguages({QStringLiteral("x-test")});
    QVERIFY(i18nc("@action push", "&Send…").startsWith(openMark));

    m_dir = std::make_unique<QTemporaryDir>();
    m_data = {QStringLiteral("Br Waypoint"), QStringLiteral("GitHub"), QStringLiteral("GitLab"), QStringLiteral("main"), QStringLiteral("a.txt"), QStringLiteral("b.txt"),
              QStringLiteral("repo")};
}

QString TestPseudoLocale::makeRepository()
{
    const QString root = m_dir->filePath(QStringLiteral("repo"));
    if (!QFileInfo::exists(root)) {
        QDir().mkpath(root);
        git(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
        writeFile(root + QStringLiteral("/a.txt"), "1\n");
        git(root, {QStringLiteral("add"), QStringLiteral("-A")});
        git(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("inicial")});
        writeFile(root + QStringLiteral("/a.txt"), "2\n");
        writeFile(root + QStringLiteral("/b.txt"), "b\n");
    }
    return QFileInfo(root).canonicalFilePath();
}

bool TestPseudoLocale::isData(const QString &text) const
{
    // KDE adds accelerators by itself, also to names such as "GitHub".
    const QString trimmed = QString(text).remove(QLatin1Char('&')).trimmed();
    if (trimmed.isEmpty() || m_data.contains(trimmed)) {
        return true;
    }
    bool letters = false;
    for (const QChar c : trimmed) {
        letters = letters || c.isLetter();
    }
    if (!letters) {
        return true; // numbers, "…", "•"
    }
    // Paths, addresses and e-mails come from the user or the repository.
    return trimmed.startsWith(QLatin1Char('/')) || trimmed.startsWith(QLatin1Char('~')) || trimmed.startsWith(QLatin1String("http")) || trimmed.startsWith(QLatin1String("git@"))
        || trimmed.startsWith(QLatin1String("git -C")) || trimmed.contains(QLatin1Char('@'));
}

void TestPseudoLocale::checkText(const QString &text, const QString &where)
{
    if (!text.contains(openMark) && !isData(text)) {
        m_leaks << QStringLiteral("%1: “%2”").arg(where, text);
    }
}

void TestPseudoLocale::check(QWidget *root, const QString &where)
{
    // Parts that come from KDE or Qt have their own translations (seção 10.4).
    if (qobject_cast<KDirOperator *>(root) || qobject_cast<KUrlNavigator *>(root) || qobject_cast<KFilePlacesView *>(root) || qobject_cast<QTabBar *>(root)
        || qobject_cast<QMenuBar *>(root) || qobject_cast<QToolBar *>(root) || qobject_cast<QHeaderView *>(root) || qobject_cast<QLineEdit *>(root)
        || qobject_cast<KUrlRequester *>(root)) {
        if (auto *edit = qobject_cast<QLineEdit *>(root)) {
            checkText(edit->placeholderText(), where + QStringLiteral(" placeholder"));
        }
        return;
    }
    if (root->isWindow()) {
        checkText(root->windowTitle(), where + QStringLiteral(" title"));
    }
    checkText(root->toolTip(), where + QStringLiteral(" tooltip"));

    if (auto *label = qobject_cast<QLabel *>(root)) {
        checkText(label->text(), where);
    } else if (auto *button = qobject_cast<QAbstractButton *>(root)) {
        auto *box = qobject_cast<QDialogButtonBox *>(button->parentWidget());
        auto *wizard = qobject_cast<QWizard *>(button->window());
        bool standard = box && box->standardButton(button) != QDialogButtonBox::NoButton;
        for (int which = QWizard::BackButton; wizard && which <= QWizard::CustomButton3; ++which) {
            standard = standard || wizard->button(static_cast<QWizard::WizardButton>(which)) == button;
        }
        if (!standard) {
            checkText(button->text(), where);
        }
    } else if (auto *group = qobject_cast<QGroupBox *>(root)) {
        checkText(group->title(), where);
    } else if (auto *message = qobject_cast<KMessageWidget *>(root)) {
        checkText(message->text(), where);
        const QList<QAction *> actions = message->actions();
        for (QAction *action : actions) {
            checkText(action->text(), where + QStringLiteral(" action"));
        }
        return; // its close button is KDE's
    } else if (auto *tabs = qobject_cast<QTabWidget *>(root)) {
        if (!tabs->findChild<KDirOperator *>()) { // the folder tabs show folder names
            for (int i = 0; i < tabs->count(); ++i) {
                checkText(tabs->tabText(i), where + QStringLiteral(" tab"));
            }
        }
    } else if (auto *tree = qobject_cast<QTreeWidget *>(root)) {
        for (int i = 0; i < tree->columnCount(); ++i) {
            checkText(tree->headerItem()->text(i), where + QStringLiteral(" column"));
        }
    } else if (auto *view = qobject_cast<QTreeView *>(root)) {
        if (QAbstractItemModel *model = view->model()) {
            for (int i = 0; i < model->columnCount(); ++i) {
                checkText(model->headerData(i, Qt::Horizontal).toString(), where + QStringLiteral(" column"));
            }
        }
    } else if (auto *edit = qobject_cast<QPlainTextEdit *>(root)) {
        checkText(edit->placeholderText(), where + QStringLiteral(" placeholder"));
    } else if (auto *page = qobject_cast<QWizardPage *>(root)) {
        checkText(page->title(), where + QStringLiteral(" page title"));
        checkText(page->subTitle(), where + QStringLiteral(" page subtitle"));
    }

    const QList<QWidget *> children = root->findChildren<QWidget *>(Qt::FindDirectChildrenOnly);
    for (QWidget *child : children) {
        check(child, where);
    }
}

void TestPseudoLocale::mainWindow()
{
    m_leaks.clear();
    MainWindow window(QUrl::fromLocalFile(makeRepository()), TranslationCatalogResult{});
    window.show();
    QVERIFY(QTest::qWaitFor([&window] {
        return window.currentFolderView() && window.currentFolderView()->folderContext()->hasStatus();
    }));
    QTest::qWait(200);
    check(window.centralWidget(), QStringLiteral("MainWindow"));
    // The app's own actions; KDE's standard ones are translated by KDE.
    const QStringList ours{QStringLiteral("new_tab"),         QStringLiteral("close_tab"),     QStringLiteral("send"),          QStringLiteral("receive"),
                           QStringLiteral("history"),         QStringLiteral("conflicts"),     QStringLiteral("undo_commit"),   QStringLiteral("initialize_here"),
                           QStringLiteral("clone_here"),      QStringLiteral("connect_server"), QStringLiteral("change_server"), QStringLiteral("identities"),
                           QStringLiteral("show_commands"),   QStringLiteral("command_log"),   QStringLiteral("open_terminal"), QStringLiteral("advanced_mode"),
                           QStringLiteral("app_language"),     QStringLiteral("trust_filters")};
    for (const QString &name : ours) {
        QAction *action = window.actionCollection()->action(name);
        QVERIFY2(action, qPrintable(name));
        checkText(action->text(), QStringLiteral("action ") + name);
        checkText(action->toolTip(), QStringLiteral("action tooltip ") + name);
    }
    QVERIFY2(m_leaks.isEmpty(), qPrintable(m_leaks.join(QLatin1Char('\n'))));
}

void TestPseudoLocale::dialogs()
{
    m_leaks.clear();
    const QString root = makeRepository();
    {
        SendDialog dialog(&m_runner, root);
        QVERIFY(QTest::qWaitFor([&dialog] {
            return !dialog.isLoading();
        }));
        check(&dialog, QStringLiteral("SendDialog"));
    }
    {
        ReceiveDialog dialog(&m_runner, root);
        dialog.showStrategyChoice();
        check(&dialog, QStringLiteral("ReceiveDialog"));
    }
    {
        ConflictsDialog dialog(&m_runner, root);
        QVERIFY(QTest::qWaitFor([&dialog] {
            return !dialog.isBusy();
        }));
        check(&dialog, QStringLiteral("ConflictsDialog"));
    }
    {
        HistoryDialog dialog(&m_runner, root);
        QTest::qWait(500);
        check(&dialog, QStringLiteral("HistoryDialog"));
    }
    {
        CloneDialog dialog(&m_runner, m_dir->path());
        dialog.setAddress(QStringLiteral("https://token@github.com/ana/site.git"));
        check(&dialog, QStringLiteral("CloneDialog"));
    }
    {
        IdentitiesDialog dialog(&m_runner);
        QVERIFY(QTest::qWaitFor([&dialog] {
            return !dialog.isLoading();
        }));
        check(&dialog, QStringLiteral("IdentitiesDialog"));
    }
    {
        FirstUseDialog dialog(&m_runner);
        check(&dialog, QStringLiteral("FirstUseDialog"));
    }
    {
        CommandReviewDialog dialog({QStringLiteral("git -C /x status")}, root);
        check(&dialog, QStringLiteral("CommandReviewDialog"));
    }
    {
        RepositoryList list;
        RepositoryScanDialog dialog(&list);
        check(&dialog, QStringLiteral("RepositoryScanDialog"));
    }
    {
        LanguageDialog dialog(TranslationCatalogResult{});
        check(&dialog, QStringLiteral("LanguageDialog"));
    }
    QVERIFY2(m_leaks.isEmpty(), qPrintable(m_leaks.join(QLatin1Char('\n'))));
}

void TestPseudoLocale::connectWizard()
{
    m_leaks.clear();
    ConnectWizard wizard(&m_runner, makeRepository(), ConnectWizard::Mode::Connect);
    wizard.show();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.isReady();
    }));
    // Every page, as each service shows it.
    for (ConnectWizard::Service service : {ConnectWizard::Service::GitHub, ConnectWizard::Service::GitLab, ConnectWizard::Service::OwnServer}) {
        wizard.restart();
        wizard.setService(service);
        for (int step = 0; step < 4; ++step) {
            check(&wizard, QStringLiteral("ConnectWizard page %1").arg(wizard.currentId()));
            wizard.next();
        }
    }
    wizard.setAddress(QStringLiteral("https://ana:x@github.com/ana/repo"));
    check(&wizard, QStringLiteral("ConnectWizard address"));
    QVERIFY2(m_leaks.isEmpty(), qPrintable(m_leaks.join(QLatin1Char('\n'))));
}

void TestPseudoLocale::contextBarStates()
{
    m_leaks.clear();
    ContextBar bar;
    RepositoryStatus status;
    status.valid = true;
    status.branch.head = QStringLiteral("main");
    status.branch.upstream = QStringLiteral("origin/main");
    for (RepoContext::Kind kind : {RepoContext::Kind::Outside,
                                   RepoContext::Kind::WorkTree,
                                   RepoContext::Kind::Bare,
                                   RepoContext::Kind::InsideGitDir,
                                   RepoContext::Kind::DubiousOwnership,
                                   RepoContext::Kind::GitMissing,
                                   RepoContext::Kind::Error}) {
        RepoContext context;
        context.kind = kind;
        context.root = QStringLiteral("/tmp/repo");
        ContextOffers offers;
        offers.initialize = offers.clone = offers.connect = true;
        bar.setAdvancedMode(kind == RepoContext::Kind::WorkTree);
        bar.showContext(context, &status, 2, false, false, offers);
        check(&bar, QStringLiteral("ContextBar %1").arg(int(kind)));
        bar.showContext(context, &status, 0, false, true, offers, true);
        check(&bar, QStringLiteral("ContextBar rebase %1").arg(int(kind)));
    }
    QVERIFY2(m_leaks.isEmpty(), qPrintable(m_leaks.join(QLatin1Char('\n'))));
}

QTEST_MAIN(TestPseudoLocale)

#include "tst_pseudolocale.moc"

#include "dialogs/clonedialog.h"
#include "dialogs/connectwizard.h"
#include "dialogs/firstusedialog.h"
#include "dialogs/identitiesdialog.h"
#include "dialogs/sshkeyswidget.h"
#include "testsupport.h"
#include "views/foldercontext.h"
#include "views/folderview.h"
#include "window/contextbar.h"

#include <KFilePlacesModel>
#include <KLocalizedString>

#include <QCheckBox>
#include <QLineEdit>
#include <QSignalSpy>
#include <QStandardPaths>

using namespace Waypoint;
using namespace TestSupport;

namespace
{
QString originOf(const QString &root)
{
    return QString::fromUtf8(git(root, {QStringLiteral("remote"), QStringLiteral("get-url"), QStringLiteral("origin")}).out.trimmed());
}
} // namespace

/** The screens of M5 (specs.md, seções 7.2 e 8). */
class TestM5Dialogs : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void contextBarOffers();
    void folderViewKnowsTheServers();
    void initializeHere();
    void cloneDialog();
    void cloneRefusesCredentials();
    void cloneOffersSshForm();
    void connectWithAddress();
    void connectToGitLabByPush();
    void connectWizardAddressRules();
    void connectThroughSshUsesTheKey();
    void connectThroughHttpsWarnsAboutTheToken();
    void changeAddressOffersSshForm();
    void connectionTestFails();
    void changeAddressMasksCredentials();
    void ownServerNeedsValidHost();
    void identitiesDialog();
    void firstUse();
    void keysWidgetGeneratesKey();
    void screenshotsForReview();

private:
    QString makeRepository(const QString &name, bool withCommit = true);
    QString makeBare(const QString &name);
    /// A key in ~/.ssh of the test's home: only its first line is ever read.
    void makeSshKey();
    /// Both forms of GitHub's addresses of "ana" lead to the folder of the test.
    void redirectGitHub();
    static QString savedAddress(const QString &root);
    void goTo(ConnectWizard &wizard, int page);

    QTemporaryDir m_home;
    std::unique_ptr<QTemporaryDir> m_dir;
    GitRunner m_runner;
    KFilePlacesModel *m_places = nullptr;
};

void TestM5Dialogs::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
    KLocalizedString::setApplicationDomain(QByteArrayLiteral("br-waypoint"));
    m_places = new KFilePlacesModel(this);
}

void TestM5Dialogs::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
}

void TestM5Dialogs::cleanup()
{
    QFile::remove(m_home.filePath(QStringLiteral(".gitconfig")));
    QDir(m_home.filePath(QStringLiteral(".ssh"))).removeRecursively();
}

void TestM5Dialogs::makeSshKey()
{
    QDir().mkpath(m_home.filePath(QStringLiteral(".ssh")));
    writeFile(m_home.filePath(QStringLiteral(".ssh/id_ed25519")), "-----BEGIN OPENSSH PRIVATE KEY-----\n");
}

void TestM5Dialogs::redirectGitHub()
{
    const QString key = QStringLiteral("url.%1/.insteadOf").arg(m_dir->path());
    git(m_dir->path(), {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--add"), key, QStringLiteral("https://github.com/ana/")});
    git(m_dir->path(), {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--add"), key, QStringLiteral("git@github.com:ana/")});
}

QString TestM5Dialogs::savedAddress(const QString &root)
{
    // "git remote get-url" would follow the redirection.
    return QString::fromUtf8(git(root, {QStringLiteral("config"), QStringLiteral("remote.origin.url")}).out.trimmed());
}

QString TestM5Dialogs::makeRepository(const QString &name, bool withCommit)
{
    const QString root = m_dir->filePath(name);
    QDir().mkpath(root);
    git(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    if (withCommit) {
        writeFile(root + QStringLiteral("/a.txt"), "a\n");
        git(root, {QStringLiteral("add"), QStringLiteral("-A")});
        git(root, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("inicial")});
    }
    return QFileInfo(root).canonicalFilePath();
}

QString TestM5Dialogs::makeBare(const QString &name)
{
    const QString path = m_dir->filePath(name);
    git(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), path});
    return path;
}

void TestM5Dialogs::goTo(ConnectWizard &wizard, int page)
{
    for (int i = 0; i < 8 && wizard.currentId() != page; ++i) {
        wizard.next();
        QTest::qWait(20);
    }
    QCOMPARE(wizard.currentId(), page);
}

void TestM5Dialogs::contextBarOffers()
{
    ContextBar bar;
    RepoContext outside;
    outside.kind = RepoContext::Kind::Outside;
    ContextOffers offers;
    offers.initialize = true;
    offers.clone = true;
    bar.showContext(outside, nullptr, 0, false, false, offers);
    QVERIFY(bar.isInitializeOffered());
    QVERIFY(bar.isCloneOffered());
    QVERIFY(!bar.isConnectOffered());

    // The home folder: cloning only (seção 7.2.1).
    offers.initialize = false;
    bar.showContext(outside, nullptr, 0, false, false, offers);
    QVERIFY(!bar.isInitializeOffered());
    QVERIFY(bar.isCloneOffered());

    RepoContext repository;
    repository.kind = RepoContext::Kind::WorkTree;
    repository.root = QStringLiteral("/tmp/projeto");
    RepositoryStatus status;
    status.valid = true;
    status.branch.head = QStringLiteral("main");
    ContextOffers noServer;
    noServer.connect = true;
    bar.showContext(repository, &status, 0, false, false, noServer);
    QVERIFY(bar.isConnectOffered());
    QVERIFY(!bar.isInitializeOffered());
    QVERIFY(bar.detailText().contains(QStringLiteral("Not connected to a server")));
    // During a merge, the conflicts come first.
    bar.showContext(repository, &status, 0, false, true, noServer);
    QVERIFY(!bar.isConnectOffered());
}

void TestM5Dialogs::folderViewKnowsTheServers()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    FolderView view(&m_runner, m_places, QUrl::fromLocalFile(root));
    QVERIFY(QTest::qWaitFor([&view] {
        return view.folderContext()->serversKnown();
    }));
    QVERIFY(view.folderContext()->servers().isEmpty());
    QVERIFY(view.contextBar()->isConnectOffered());

    git(root, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), makeBare(QStringLiteral("srv.git"))});
    view.reload();
    QVERIFY(QTest::qWaitFor([&view] {
        return view.folderContext()->servers() == QStringList{QStringLiteral("origin")};
    }));
    QVERIFY(!view.contextBar()->isConnectOffered());
}

void TestM5Dialogs::initializeHere()
{
    const QString folder = m_dir->filePath(QStringLiteral("novo"));
    QDir().mkpath(folder);
    writeFile(folder + QStringLiteral("/leia.txt"), "oi\n");
    FolderView view(&m_runner, m_places, QUrl::fromLocalFile(folder));
    QVERIFY(QTest::qWaitFor([&view] {
        return view.folderContext()->hasContext();
    }));
    QCOMPARE(view.folderContext()->context().kind, RepoContext::Kind::Outside);
    QVERIFY(view.contextBar()->isInitializeOffered());
    QVERIFY(view.contextBar()->isCloneOffered());

    view.initializeHere();
    QVERIFY(QTest::qWaitFor([&view] {
        return view.folderContext()->context().kind == RepoContext::Kind::WorkTree && view.folderContext()->hasStatus();
    }));
    QCOMPARE(git(folder, {QStringLiteral("symbolic-ref"), QStringLiteral("--short"), QStringLiteral("HEAD")}).out.trimmed(), QByteArray("main"));
    // The files show as new, and the next step is connecting (seção 7.2.1).
    QCOMPARE(view.folderContext()->pendingChangeCount(), 1);
    QVERIFY(QTest::qWaitFor([&view] {
        return view.contextBar()->isConnectOffered();
    }));
}

void TestM5Dialogs::cloneDialog()
{
    const QString source = makeRepository(QStringLiteral("origem"));
    const QString bare = m_dir->filePath(QStringLiteral("site da loja.git"));
    git(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), QStringLiteral("--bare"), source, bare});
    const QString parent = m_dir->filePath(QStringLiteral("projetos"));
    QDir().mkpath(parent + QStringLiteral("/ocupada"));
    writeFile(parent + QStringLiteral("/ocupada/x.txt"), "x\n");

    CloneDialog dialog(&m_runner, parent);
    QSignalSpy cloned(&dialog, &CloneDialog::cloned);
    dialog.setAddress(QStringLiteral("--upload-pack=touch /tmp/x"));
    QVERIFY(!dialog.messageText().isEmpty());
    dialog.setAddress(bare);
    QCOMPARE(dialog.folderName(), QStringLiteral("site da loja"));
    QVERIFY(dialog.messageText().isEmpty());

    // A folder that is already there and not empty.
    dialog.setFolderName(QStringLiteral("ocupada"));
    QVERIFY(dialog.messageText().contains(QStringLiteral("ocupada")));
    dialog.setFolderName(QStringLiteral("loja"));
    dialog.startClone();
    QVERIFY(dialog.isBusy());
    QVERIFY(cloned.wait(60000));
    QCOMPARE(cloned.at(0).at(0).toString(), parent + QStringLiteral("/loja"));
    QVERIFY(QFile::exists(parent + QStringLiteral("/loja/a.txt")));
}

void TestM5Dialogs::cloneRefusesCredentials()
{
    CloneDialog dialog(&m_runner, m_dir->path());
    dialog.setAddress(QStringLiteral("https://ghp_segredo@github.com/ana/site.git"));
    QVERIFY(dialog.messageText().contains(QStringLiteral("plain text")));
    QVERIFY(dialog.isUseWithoutCredentialOffered());
    dialog.useWithoutCredential();
    QCOMPARE(dialog.folderName(), QStringLiteral("site"));
    QVERIFY(dialog.messageText().isEmpty());
}

void TestM5Dialogs::cloneOffersSshForm()
{
    const QString address = QStringLiteral("https://github.com/ana/site.git");
    {
        CloneDialog dialog(&m_runner, m_dir->path());
        dialog.setAddress(address);
        QVERIFY(!dialog.isSshFormOffered()); // there is no key
    }
    makeSshKey();
    CloneDialog dialog(&m_runner, m_dir->path());
    dialog.setAddress(QStringLiteral("https://example.invalid/ana/site.git"));
    QVERIFY(!dialog.isSshFormOffered()); // the SSH form is only known for GitHub and GitLab
    dialog.setAddress(address);
    QVERIFY(dialog.isSshFormOffered());
    dialog.setFolderName(QStringLiteral("minha cópia"));
    dialog.useSshForm();
    QVERIFY(!dialog.isSshFormOffered());
    QCOMPARE(dialog.folderName(), QStringLiteral("minha cópia"));

    // And it is a choice: HTTPS goes on working.
    git(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), QStringLiteral("--bare"), makeRepository(QStringLiteral("origem")), m_dir->filePath(QStringLiteral("site.git"))});
    redirectGitHub();
    dialog.setAddress(address);
    QSignalSpy cloned(&dialog, &CloneDialog::cloned);
    dialog.startClone();
    QVERIFY(cloned.wait());
    QCOMPARE(savedAddress(m_dir->filePath(QStringLiteral("minha cópia"))), address);
}

void TestM5Dialogs::connectWithAddress()
{
    const QString root = makeRepository(QStringLiteral("meu projeto"));
    const QString server = makeBare(QStringLiteral("servidor.git"));

    ConnectWizard wizard(&m_runner, root, ConnectWizard::Mode::Connect);
    QSignalSpy changed(&wizard, &ConnectWizard::repositoryChanged);
    wizard.show();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.isReady();
    }));
    QCOMPARE(wizard.currentId(), int(ConnectWizard::ServicePage));
    wizard.setService(ConnectWizard::Service::HaveAddress);
    goTo(wizard, ConnectWizard::ConnectionPage);
    goTo(wizard, ConnectWizard::AddressPage); // "Já tenho o endereço" skips the creation
    wizard.setAddress(server);
    goTo(wizard, ConnectWizard::TestPage);
    QCOMPARE(wizard.testState(), ConnectWizard::TestState::NotRun);
    wizard.next(); // not before the test
    QCOMPARE(wizard.currentId(), int(ConnectWizard::TestPage));
    QVERIFY(originOf(root).isEmpty()); // nothing saved before the test (passo 5)

    wizard.runConnectionTest();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.testState() != ConnectWizard::TestState::Running;
    }));
    QCOMPARE(wizard.testState(), ConnectWizard::TestState::Empty);
    goTo(wizard, ConnectWizard::SavePage);
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.isSaved();
    }));
    QCOMPARE(originOf(root), server);
    QCOMPARE(changed.count(), 1);
    QVERIFY(wizard.sendAfterwards()); // passo 7
    QSignalSpy send(&wizard, &ConnectWizard::sendRequested);
    wizard.accept();
    QCOMPARE(send.count(), 1);
}

void TestM5Dialogs::connectToGitLabByPush()
{
    const QString root = makeRepository(QStringLiteral("Meu Site"));
    ConnectWizard wizard(&m_runner, root, ConnectWizard::Mode::Connect);
    wizard.show();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.isReady();
    }));
    wizard.setService(ConnectWizard::Service::GitLab);
    goTo(wizard, ConnectWizard::CreatePage);
    wizard.setGitLabNamespace(QStringLiteral("ana"));
    goTo(wizard, ConnectWizard::AddressPage);
    QCOMPARE(wizard.address(), QStringLiteral("git@gitlab.com:ana/Meu-Site.git"));
    goTo(wizard, ConnectWizard::TestPage);
    // The project does not exist yet: the first send creates it.
    QCOMPARE(wizard.testState(), ConnectWizard::TestState::Skipped);
    goTo(wizard, ConnectWizard::SavePage);
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.isSaved();
    }));
    QCOMPARE(originOf(root), QStringLiteral("git@gitlab.com:ana/Meu-Site.git"));
    wizard.reject();
}

void TestM5Dialogs::connectWizardAddressRules()
{
    const QString root = makeRepository(QStringLiteral("meu projeto"));
    ConnectWizard wizard(&m_runner, root, ConnectWizard::Mode::Connect);
    wizard.show();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.isReady();
    }));
    // GitHub's form comes filled (seção 7.2.4, passo 3; seção 16, item 16).
    QCOMPARE(wizard.gitHubPageUrl(), QStringLiteral("https://github.com/new?name=meu%20projeto&visibility=private"));

    wizard.setService(ConnectWizard::Service::GitHub);
    goTo(wizard, ConnectWizard::CreatePage);
    goTo(wizard, ConnectWizard::AddressPage);
    wizard.setAddress(QStringLiteral("https://ana:senha@github.com/ana/meu-projeto"));
    QVERIFY(wizard.addressMessage().contains(QStringLiteral("plain text")));
    wizard.next();
    QCOMPARE(wizard.currentId(), int(ConnectWizard::AddressPage)); // refused
    wizard.useAddressWithoutCredential();
    QCOMPARE(wizard.address(), QStringLiteral("https://github.com/ana/meu-projeto"));
    // Copied from the browser while connecting through SSH (seção 7.2.3).
    QVERIFY(wizard.isSshFormOffered());
    wizard.useSshForm();
    QCOMPARE(wizard.address(), QStringLiteral("git@github.com:ana/meu-projeto.git"));
    QVERIFY(!wizard.isSshFormOffered());
    wizard.reject();

    // Through HTTPS, the browser's address is kept.
    ConnectWizard https(&m_runner, root, ConnectWizard::Mode::Connect);
    https.show();
    QVERIFY(QTest::qWaitFor([&https] {
        return https.isReady();
    }));
    goTo(https, ConnectWizard::ConnectionPage);
    https.setUseSsh(false);
    goTo(https, ConnectWizard::AddressPage);
    https.setAddress(QStringLiteral("https://github.com/ana/meu-projeto"));
    QVERIFY(!https.isSshFormOffered());
    https.reject();
}

// With SSH chosen, an address copied from the browser was saved as it was. Reading a public
// repository through HTTPS asks for nothing, so the test passed, and the login showed up only
// when sending (Br Conversor, 27/12/2026).
void TestM5Dialogs::connectThroughSshUsesTheKey()
{
    const QString root = makeRepository(QStringLiteral("projeto"));
    makeBare(QStringLiteral("site.git"));
    redirectGitHub();
    ConnectWizard wizard(&m_runner, root, ConnectWizard::Mode::Connect);
    wizard.show();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.isReady();
    }));
    wizard.setService(ConnectWizard::Service::GitHub);
    goTo(wizard, ConnectWizard::AddressPage);
    wizard.setAddress(QStringLiteral("https://github.com/ana/site.git"));
    QVERIFY(wizard.addressMessage().contains(QStringLiteral("git@github.com:ana/site.git")));
    goTo(wizard, ConnectWizard::TestPage); // without using the button of the message
    QCOMPARE(wizard.address(), QStringLiteral("git@github.com:ana/site.git"));
    wizard.runConnectionTest();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.testState() != ConnectWizard::TestState::Running;
    }));
    QCOMPARE(wizard.testState(), ConnectWizard::TestState::Empty);
    QVERIFY(!wizard.testMessage().contains(QStringLiteral("token")));
    goTo(wizard, ConnectWizard::SavePage);
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.isSaved();
    }));
    QCOMPARE(savedAddress(root), QStringLiteral("git@github.com:ana/site.git"));
    wizard.reject();
}

void TestM5Dialogs::connectThroughHttpsWarnsAboutTheToken()
{
    const QString root = makeRepository(QStringLiteral("projeto"));
    makeBare(QStringLiteral("site.git"));
    redirectGitHub();
    ConnectWizard wizard(&m_runner, root, ConnectWizard::Mode::Connect);
    wizard.show();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.isReady();
    }));
    goTo(wizard, ConnectWizard::ConnectionPage);
    wizard.setUseSsh(false);
    goTo(wizard, ConnectWizard::AddressPage);
    wizard.setAddress(QStringLiteral("https://github.com/ana/site.git"));
    goTo(wizard, ConnectWizard::TestPage);
    // It was the user who chose HTTPS.
    QCOMPARE(wizard.address(), QStringLiteral("https://github.com/ana/site.git"));
    wizard.runConnectionTest();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.testState() != ConnectWizard::TestState::Running;
    }));
    QCOMPARE(wizard.testState(), ConnectWizard::TestState::Empty);
    QVERIFY(wizard.testMessage().contains(QStringLiteral("token")));
    wizard.reject();
}

void TestM5Dialogs::changeAddressOffersSshForm()
{
    const QString root = makeRepository(QStringLiteral("projeto"));
    git(root, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), QStringLiteral("https://github.com/ana/site.git")});
    const auto open = [&root, this] {
        auto wizard = std::make_unique<ConnectWizard>(&m_runner, root, ConnectWizard::Mode::ChangeAddress);
        wizard->show();
        return QTest::qWaitFor([&wizard] {
            return wizard->isReady();
        })
            ? std::move(wizard)
            : nullptr;
    };
    {
        // Without a key, HTTPS is what works.
        const auto wizard = open();
        QVERIFY(wizard && !wizard->isSshFormOffered());
        wizard->setAddress(QStringLiteral("https://github.com/ana/outro"));
        QVERIFY(!wizard->isSshFormOffered());
        wizard->reject();
    }
    makeSshKey();
    {
        // For the address in use, before anything is typed.
        const auto wizard = open();
        QVERIFY(wizard && wizard->isSshFormOffered());
        wizard->useSshForm();
        QCOMPARE(wizard->address(), QStringLiteral("git@github.com:ana/site.git"));
        QVERIFY(!wizard->isSshFormOffered());
        wizard->reject();
    }
    {
        // Only an offer: there was no question about how to connect.
        const auto wizard = open();
        QVERIFY(wizard);
        wizard->setAddress(QStringLiteral("https://github.com/ana/outro"));
        QVERIFY(wizard->isSshFormOffered());
        goTo(*wizard, ConnectWizard::TestPage);
        QCOMPARE(wizard->address(), QStringLiteral("https://github.com/ana/outro"));
        wizard->back();
        wizard->useSshForm();
        QCOMPARE(wizard->address(), QStringLiteral("git@github.com:ana/outro.git"));
        wizard->reject();
    }
}

void TestM5Dialogs::connectionTestFails()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    ConnectWizard wizard(&m_runner, root, ConnectWizard::Mode::Connect);
    wizard.show();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.isReady();
    }));
    wizard.setService(ConnectWizard::Service::HaveAddress);
    goTo(wizard, ConnectWizard::AddressPage);
    wizard.setAddress(m_dir->filePath(QStringLiteral("nao-existe.git")));
    goTo(wizard, ConnectWizard::TestPage);
    wizard.runConnectionTest();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.testState() != ConnectWizard::TestState::Running;
    }));
    QCOMPARE(wizard.testState(), ConnectWizard::TestState::Failed);
    QVERIFY(wizard.testMessage().contains(QStringLiteral("Nothing was saved")));
    wizard.next();
    QCOMPARE(wizard.currentId(), int(ConnectWizard::TestPage));
    QVERIFY(originOf(root).isEmpty());
    wizard.reject();
}

void TestM5Dialogs::changeAddressMasksCredentials()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    git(root, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), QStringLiteral("https://ana:token123@example.invalid/ana/repo.git")});
    const QString server = makeBare(QStringLiteral("novo.git"));

    ConnectWizard wizard(&m_runner, root, ConnectWizard::Mode::ChangeAddress);
    wizard.show();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.isReady();
    }));
    QCOMPARE(wizard.currentId(), int(ConnectWizard::AddressPage));
    QVERIFY(!wizard.currentServerAddress().contains(QStringLiteral("token123")));
    QVERIFY(wizard.currentServerAddress().contains(QStringLiteral("***")));

    wizard.setAddress(server);
    goTo(wizard, ConnectWizard::TestPage);
    wizard.runConnectionTest();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.testState() == ConnectWizard::TestState::Empty;
    }));
    goTo(wizard, ConnectWizard::SavePage);
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.isSaved();
    }));
    QCOMPARE(originOf(root), server); // git remote set-url
    QVERIFY(!wizard.sendAfterwards()); // only the address changes
    wizard.accept();
}

void TestM5Dialogs::ownServerNeedsValidHost()
{
    const QString root = makeRepository(QStringLiteral("repo"));
    ConnectWizard wizard(&m_runner, root, ConnectWizard::Mode::Connect);
    wizard.show();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.isReady();
    }));
    wizard.setService(ConnectWizard::Service::OwnServer);
    goTo(wizard, ConnectWizard::CreatePage);
    QVERIFY(!wizard.currentPage()->isComplete());
    wizard.setOwnServer(QStringLiteral("-oProxyCommand=touch /tmp/x"), QStringLiteral("repo.git"));
    const auto checkBoxes = wizard.findChildren<QCheckBox *>();
    for (QCheckBox *box : checkBoxes) {
        if (box->text().contains(QStringLiteral("already exists on the server"))) {
            box->setChecked(true);
        }
    }
    QVERIFY(!wizard.currentPage()->isComplete()); // the host would become an option of ssh
    wizard.setOwnServer(QStringLiteral("ana@servidor"), QStringLiteral("repos/repo.git"));
    QVERIFY(wizard.currentPage()->isComplete());
    goTo(wizard, ConnectWizard::AddressPage);
    QCOMPARE(wizard.address(), QStringLiteral("ana@servidor:repos/repo.git"));
    wizard.reject();
}

void TestM5Dialogs::identitiesDialog()
{
    IdentitiesDialog dialog(&m_runner);
    QVERIFY(QTest::qWaitFor([&dialog] {
        return !dialog.isLoading();
    }));
    QVERIFY(dialog.nameEdit()->text().isEmpty());
    dialog.nameEdit()->setText(QStringLiteral("Ana Ção"));
    dialog.emailEdit()->setText(QStringLiteral("ana@example.invalid"));
    QSignalSpy saved(&dialog, &IdentitiesDialog::saved);
    dialog.saveGlobal();
    QVERIFY(saved.wait());
    QCOMPARE(git(m_dir->path(), {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("user.name")}).out.trimmed(), QByteArray("Ana Ção"));

    const QString work = m_dir->filePath(QStringLiteral("Trabalho"));
    QDir().mkpath(work + QStringLiteral("/projeto"));
    git(work + QStringLiteral("/projeto"), {QStringLiteral("init"), QStringLiteral("-q")});
    dialog.saveFolderIdentity(work, Identity{QStringLiteral("Ana Marques"), QStringLiteral("ana@empresa.invalid")});
    QVERIFY(QTest::qWaitFor([&dialog] {
        return !dialog.isLoading() && dialog.folderIdentities().size() == 1;
    }));
    QCOMPARE(dialog.folderIdentities().constFirst().identity.email, QStringLiteral("ana@empresa.invalid"));
    QCOMPARE(git(work + QStringLiteral("/projeto"), {QStringLiteral("config"), QStringLiteral("user.email")}).out.trimmed(), QByteArray("ana@empresa.invalid"));

    // Changing it again keeps the same file.
    const QString file = dialog.folderIdentities().constFirst().file;
    dialog.saveFolderIdentity(work, Identity{QStringLiteral("Ana M."), QStringLiteral("ana.m@empresa.invalid")});
    QVERIFY(QTest::qWaitFor([&dialog] {
        return !dialog.isLoading() && dialog.folderIdentities().value(0).identity.name == QStringLiteral("Ana M.");
    }));
    QCOMPARE(dialog.folderIdentities().constFirst().file, file);

    dialog.removeFolderIdentity(work);
    QVERIFY(QTest::qWaitFor([&dialog] {
        return !dialog.isLoading() && dialog.folderIdentities().isEmpty();
    }));
    QVERIFY(QFile::exists(file)); // P8
    QVERIFY(dialog.identityMessage().contains(QStringLiteral("kept")));
}

void TestM5Dialogs::firstUse()
{
    FirstUseDialog dialog(&m_runner);
    dialog.nameEdit()->setText(QStringLiteral("Anderson"));
    dialog.emailEdit()->setText(QStringLiteral("nao-e-email"));
    dialog.save(); // refused: no valid e-mail
    QTest::qWait(100);
    QVERIFY(git(m_dir->path(), {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("user.email")}).out.isEmpty());
    dialog.emailEdit()->setText(QStringLiteral("anderson@example.invalid"));
    QSignalSpy accepted(&dialog, &QDialog::accepted);
    dialog.save();
    QVERIFY(accepted.wait());
    QCOMPARE(git(m_dir->path(), {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("user.email")}).out.trimmed(),
             QByteArray("anderson@example.invalid"));
}

void TestM5Dialogs::keysWidgetGeneratesKey()
{
    // The widget reads ~/.ssh of the test's own home.
    QDir(m_home.filePath(QStringLiteral(".ssh"))).removeRecursively();
    SshKeysWidget widget;
    QVERIFY(widget.keys().isEmpty());
    QSignalSpy changed(&widget, &SshKeysWidget::keysChanged);
    QByteArray passphrase("uma frase");
    widget.generateKey(m_home.filePath(QStringLiteral(".ssh/id_ed25519")), QStringLiteral("ana@example.invalid"), passphrase);
    QVERIFY(passphrase.isEmpty()); // wiped at once
    QVERIFY(changed.wait(30000));
    QCOMPARE(widget.keys().size(), 1);
    QVERIFY(widget.selectedPublicKey().startsWith(QStringLiteral("ssh-ed25519 ")));
    QVERIFY(widget.selectedPublicKey().endsWith(QStringLiteral("ana@example.invalid")));

    // A private key copied alone gets its public key back.
    QVERIFY(QFile::remove(m_home.filePath(QStringLiteral(".ssh/id_ed25519.pub"))));
    widget.reload();
    QVERIFY(!widget.keys().constFirst().hasPublicKey());
}

void TestM5Dialogs::screenshotsForReview()
{
    const QString folder = qEnvironmentVariable("BR_WAYPOINT_SCREENSHOT_DIR");
    if (folder.isEmpty()) {
        QSKIP("set BR_WAYPOINT_SCREENSHOT_DIR=<folder> to save screenshots");
    }
    const QString root = makeRepository(QStringLiteral("meu projeto"));
    ConnectWizard wizard(&m_runner, root, ConnectWizard::Mode::Connect);
    wizard.show();
    QVERIFY(QTest::qWaitFor([&wizard] {
        return wizard.isReady();
    }));
    QTest::qWait(200);
    QVERIFY(wizard.grab().save(folder + QStringLiteral("/conectar-1-servico.png")));
    goTo(wizard, ConnectWizard::ConnectionPage);
    QTest::qWait(200);
    QVERIFY(wizard.grab().save(folder + QStringLiteral("/conectar-2-conexao.png")));
    goTo(wizard, ConnectWizard::CreatePage);
    QTest::qWait(200);
    QVERIFY(wizard.grab().save(folder + QStringLiteral("/conectar-3-criar.png")));
    goTo(wizard, ConnectWizard::AddressPage);
    wizard.setAddress(QStringLiteral("https://github.com/ana/meu-projeto"));
    QTest::qWait(200);
    QVERIFY(wizard.grab().save(folder + QStringLiteral("/conectar-4-endereco.png")));
    makeBare(QStringLiteral("meu-projeto.git"));
    redirectGitHub();
    goTo(wizard, ConnectWizard::TestPage);
    QTest::qWait(200);
    QVERIFY(wizard.grab().save(folder + QStringLiteral("/conectar-5-teste.png")));
    wizard.reject();

    // With a key, on the screens that only offer the SSH form.
    makeSshKey();
    QFile::remove(m_home.filePath(QStringLiteral(".gitconfig"))); // git would show where it was led to
    const QString connected = makeRepository(QStringLiteral("com servidor"));
    git(connected, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), QStringLiteral("https://github.com/ana/meu-projeto.git")});
    ConnectWizard change(&m_runner, connected, ConnectWizard::Mode::ChangeAddress);
    change.show();
    QVERIFY(QTest::qWaitFor([&change] {
        return change.isReady();
    }));
    QTest::qWait(500);
    QVERIFY(change.grab().save(folder + QStringLiteral("/trocar-endereco.png")));
    redirectGitHub();
    change.setAddress(QStringLiteral("https://github.com/ana/meu-projeto.git"));
    goTo(change, ConnectWizard::TestPage);
    change.runConnectionTest();
    QVERIFY(QTest::qWaitFor([&change] {
        return change.testState() == ConnectWizard::TestState::Empty;
    }));
    QTest::qWait(500);
    QVERIFY(change.grab().save(folder + QStringLiteral("/trocar-teste-https.png")));
    change.reject();
    CloneDialog cloneWithKey(&m_runner, m_dir->path());
    cloneWithKey.show();
    cloneWithKey.setAddress(QStringLiteral("https://github.com/ana/site.git"));
    QTest::qWait(500);
    QVERIFY(cloneWithKey.grab().save(folder + QStringLiteral("/clonar-ssh.png")));
    cloneWithKey.close();

    IdentitiesDialog identities(&m_runner);
    identities.show();
    QVERIFY(QTest::qWaitFor([&identities] {
        return !identities.isLoading();
    }));
    QTest::qWait(200);
    QVERIFY(identities.grab().save(folder + QStringLiteral("/identidades.png")));
    identities.showTab(IdentitiesDialog::KeysTab);
    QTest::qWait(200);
    QVERIFY(identities.grab().save(folder + QStringLiteral("/chaves.png")));

    CloneDialog clone(&m_runner, m_dir->path());
    clone.show();
    clone.setAddress(QStringLiteral("https://ghp_x@github.com/ana/site.git"));
    QTest::qWait(200);
    QVERIFY(clone.grab().save(folder + QStringLiteral("/clonar.png")));

    FolderView view(&m_runner, m_places, QUrl::fromLocalFile(root));
    view.resize(800, 400);
    view.show();
    QVERIFY(QTest::qWaitFor([&view] {
        return view.contextBar()->isConnectOffered();
    }));
    QTest::qWait(300);
    QVERIFY(view.grab().save(folder + QStringLiteral("/barra-sem-servidor.png")));
}

QTEST_MAIN(TestM5Dialogs)

#include "tst_m5dialogs.moc"

#include "auth/identities.h"
#include "auth/sshkeys.h"
#include "operations/gitfailure.h"
#include "operations/remoteaddress.h"
#include "operations/repositorysetup.h"
#include "runner/externalprocess.h"
#include "testsupport.h"

using namespace Waypoint;
using namespace TestSupport;

namespace
{
GitResult runProgram(const QString &program, const QStringList &arguments, const QByteArray &input = QByteArray())
{
    GitResult result;
    bool done = false;
    QObject context;
    ExternalProcess *process = ExternalProcess::start(program, arguments, &context, input);
    QObject::connect(process, &ExternalProcess::finished, &context, [&](const GitResult &finished) {
        result = finished;
        done = true;
    });
    (void)QTest::qWaitFor(
        [&done] {
            return done;
        },
        30000);
    return result;
}

bool generateKey(const QString &path, const QByteArray &passphrase, QString *error)
{
    SshKeyGenerator generator;
    bool done = false;
    bool ok = false;
    QObject::connect(&generator, &SshKeyGenerator::finished, &generator, [&](bool success, const QString &message) {
        ok = success;
        *error = message;
        done = true;
    });
    QByteArray secret = passphrase;
    generator.start(path, QStringLiteral("teste@example.invalid"), secret);
    (void)QTest::qWaitFor(
        [&done] {
            return done;
        },
        30000);
    return ok;
}
} // namespace

/** Starting, cloning, connecting, identities and SSH keys (specs.md, seções 7.2 e 8). */
class TestSetup : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void init();

    void addresses_data();
    void addresses();
    void credentialsAreRefused();
    void protectedFolders();
    void initAndClone();
    void serverOperations();
    void ownServerArguments();
    void externalProcess();
    void identities();
    void folderIdentityIsUsedByGit();
    void findsKeys();
    void generatesKeys();

private:
    QTemporaryDir m_home;
    std::unique_ptr<QTemporaryDir> m_dir;
    GitRunner m_runner;
};

void TestSetup::initTestCase()
{
    QVERIFY(m_home.isValid());
    isolateGit(m_home);
}

void TestSetup::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
}

void TestSetup::addresses_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<int>("problem");
    QTest::addColumn<int>("kind");
    QTest::addColumn<QString>("service");
    QTest::addColumn<QString>("folder");
    QTest::addColumn<QString>("ssh");

    using P = RemoteAddress::Problem;
    using K = RemoteAddress::Kind;
    QTest::newRow("github https") << QStringLiteral("  https://github.com/ana/site-da-loja  ") << int(P::None) << int(K::Https) << QStringLiteral("github")
                                  << QStringLiteral("site-da-loja") << QStringLiteral("git@github.com:ana/site-da-loja.git");
    QTest::newRow("github .git") << QStringLiteral("https://github.com/ana/site.git") << int(P::None) << int(K::Https) << QStringLiteral("github")
                                 << QStringLiteral("site") << QStringLiteral("git@github.com:ana/site.git");
    QTest::newRow("github ssh") << QStringLiteral("git@github.com:ana/site.git") << int(P::None) << int(K::ScpLike) << QStringLiteral("github")
                                << QStringLiteral("site") << QStringLiteral("git@github.com:ana/site.git");
    QTest::newRow("gitlab subgroup") << QStringLiteral("https://gitlab.com/grupo/sub/projeto") << int(P::None) << int(K::Https) << QStringLiteral("gitlab")
                                     << QStringLiteral("projeto") << QStringLiteral("git@gitlab.com:grupo/sub/projeto.git");
    QTest::newRow("ssh url") << QStringLiteral("ssh://git@servidor.local:2222/srv/git/app.git") << int(P::None) << int(K::Ssh) << QString() << QStringLiteral("app")
                             << QString();
    QTest::newRow("own server") << QStringLiteral("ana@servidor:repos/app.git") << int(P::None) << int(K::ScpLike) << QString() << QStringLiteral("app") << QString();
    QTest::newRow("local") << QStringLiteral("/srv/git/app.git") << int(P::None) << int(K::Local) << QString() << QStringLiteral("app") << QString();
    QTest::newRow("home") << QStringLiteral("~/servidor-teste.git") << int(P::None) << int(K::Local) << QString() << QStringLiteral("servidor-teste") << QString();
    QTest::newRow("empty") << QStringLiteral("   ") << int(P::Empty) << int(K::Unknown) << QString() << QString() << QString();
    QTest::newRow("dash") << QStringLiteral("--upload-pack=touch x") << int(P::LeadingDash) << int(K::Unknown) << QString() << QString() << QString();
    QTest::newRow("control") << QStringLiteral("https://github.com/a/b\x01") << int(P::ControlCharacters) << int(K::Unknown) << QString() << QString() << QString();
    QTest::newRow("http") << QStringLiteral("http://github.com/a/b") << int(P::Unsupported) << int(K::Unknown) << QString() << QString() << QString();
    QTest::newRow("ext") << QStringLiteral("ext::sh -c touch% /tmp/x") << int(P::Unsupported) << int(K::Unknown) << QString() << QString() << QString();
    QTest::newRow("ssh dash host") << QStringLiteral("ssh://-oProxyCommand=x/a") << int(P::Unsupported) << int(K::Unknown) << QString() << QString() << QString();
    QTest::newRow("relative") << QStringLiteral("pasta/repo") << int(P::Unsupported) << int(K::Unknown) << QString() << QString() << QString();
}

void TestSetup::addresses()
{
    QFETCH(QString, text);
    QFETCH(int, problem);
    QFETCH(int, kind);
    QFETCH(QString, service);
    QFETCH(QString, folder);
    QFETCH(QString, ssh);

    const RemoteAddress address = RemoteAddress::parse(text);
    QCOMPARE(int(address.problem), problem);
    if (address.isValid()) {
        QCOMPARE(int(address.kind), kind);
        QCOMPARE(address.service, service);
        QCOMPARE(address.suggestedFolderName(), folder);
        QCOMPARE(address.sshForm(), ssh);
        QCOMPARE(address.address, text.trimmed());
    }
}

void TestSetup::credentialsAreRefused()
{
    // As found in tutorials: the token would be in plain text in .git/config (P3).
    RemoteAddress address = RemoteAddress::parse(QStringLiteral("https://ghp_abc123@github.com/ana/site.git"));
    QCOMPARE(address.problem, RemoteAddress::Problem::Credentials);
    QCOMPARE(address.withoutCredentials, QStringLiteral("https://github.com/ana/site.git"));
    address = RemoteAddress::parse(QStringLiteral("https://ana:senha@gitlab.com/ana/site"));
    QCOMPARE(address.problem, RemoteAddress::Problem::Credentials);
    QCOMPARE(address.withoutCredentials, QStringLiteral("https://gitlab.com/ana/site"));
    QVERIFY(RemoteAddress::parse(address.withoutCredentials).isValid());
}

void TestSetup::protectedFolders()
{
    const QString home = QStringLiteral("/home/ana");
    QVERIFY(InitOperation::isProtectedFolder(home, home));
    QVERIFY(InitOperation::isProtectedFolder(home + QStringLiteral("/"), home));
    QVERIFY(InitOperation::isProtectedFolder(QStringLiteral("/"), home));
    QVERIFY(InitOperation::isProtectedFolder(QStringLiteral("/usr/share"), home));
    QVERIFY(InitOperation::isProtectedFolder(QStringLiteral("/etc"), home));
    QVERIFY(InitOperation::isProtectedFolder(QStringLiteral("/home"), home));
    QVERIFY(!InitOperation::isProtectedFolder(QStringLiteral("/home/ana/Projetos/site"), home));
    QVERIFY(!InitOperation::isProtectedFolder(QStringLiteral("/media/ana/PENDRIVE/trabalho"), home));
}

void TestSetup::initAndClone()
{
    const QString folder = m_dir->filePath(QStringLiteral("novo projeto"));
    QDir().mkpath(folder);
    QVERIFY(writeFile(folder + QStringLiteral("/a.txt"), "a\n"));
    QVERIFY(waitFor(m_runner.run(folder, InitOperation::command())).succeeded);
    QCOMPARE(git(folder, {QStringLiteral("symbolic-ref"), QStringLiteral("--short"), QStringLiteral("HEAD")}).out.trimmed(), QByteArray("main"));
    GIT_OK(folder, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(folder, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("inicial")});

    const QString target = m_dir->filePath(QStringLiteral("copia"));
    QVERIFY(CloneOperation::canCloneInto(target));
    const JobOutcome cloned = waitFor(m_runner.run(m_dir->path(), CloneOperation::command(folder, QStringLiteral("copia"))));
    QVERIFY2(cloned.succeeded, cloned.last().standardError.constData());
    QVERIFY(QFile::exists(target + QStringLiteral("/a.txt")));
    QVERIFY(!CloneOperation::canCloneInto(target));
    QDir().mkpath(m_dir->filePath(QStringLiteral("vazia")));
    QVERIFY(CloneOperation::canCloneInto(m_dir->filePath(QStringLiteral("vazia"))));
}

void TestSetup::serverOperations()
{
    const QString root = m_dir->filePath(QStringLiteral("meu"));
    QDir().mkpath(root);
    GIT_OK(root, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")});
    const QString empty = m_dir->filePath(QStringLiteral("vazio.git"));
    const QString full = m_dir->filePath(QStringLiteral("cheio.git"));
    GIT_OK(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), empty});
    GIT_OK(m_dir->path(), {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("-b"), QStringLiteral("main"), full});
    const QString seed = m_dir->filePath(QStringLiteral("semente"));
    GIT_OK(m_dir->path(), {QStringLiteral("clone"), QStringLiteral("-q"), full, seed});
    QVERIFY(writeFile(seed + QStringLiteral("/README.md"), "# remoto\n"));
    GIT_OK(seed, {QStringLiteral("add"), QStringLiteral("-A")});
    GIT_OK(seed, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("README")});
    GIT_OK(seed, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("main")});

    // The connection test (seção 7.2.4, passo 5).
    JobOutcome test = waitFor(m_runner.run(root, RemoteOperations::connectionTest(empty)));
    QVERIFY(test.succeeded);
    QVERIFY(!RemoteOperations::serverHasContent(test.last()));
    test = waitFor(m_runner.run(root, RemoteOperations::connectionTest(full)));
    QVERIFY(RemoteOperations::serverHasContent(test.last()));
    test = waitFor(m_runner.run(root, RemoteOperations::connectionTest(m_dir->filePath(QStringLiteral("nao-existe.git")))));
    QVERIFY(!test.succeeded);
    GitResult failed = test.last();
    failed.ok = false;
    QCOMPARE(classifyFailure(failed), GitFailure::RepositoryNotFound);

    // Recording the server, and changing it (passo 6).
    QVERIFY(RemoteOperations::parseList(waitFor(m_runner.run(root, RemoteOperations::list())).last()).isEmpty());
    QVERIFY(waitFor(m_runner.run(root, RemoteOperations::add(QStringLiteral("origin"), empty))).succeeded);
    QCOMPARE(RemoteOperations::parseList(waitFor(m_runner.run(root, RemoteOperations::list())).last()), QStringList{QStringLiteral("origin")});
    QVERIFY(!waitFor(m_runner.run(root, RemoteOperations::add(QStringLiteral("origin"), full))).succeeded); // origin already there
    QVERIFY(waitFor(m_runner.run(root, RemoteOperations::setUrl(QStringLiteral("origin"), full))).succeeded);
    QCOMPARE(waitFor(m_runner.run(root, RemoteOperations::getUrl(QStringLiteral("origin")))).last().standardOutput.trimmed(), full.toUtf8());
}

void TestSetup::ownServerArguments()
{
    QVERIFY(OwnServer::isValidHost(QStringLiteral("servidor")));
    QVERIFY(OwnServer::isValidHost(QStringLiteral("ana@servidor.local")));
    QVERIFY(OwnServer::isValidHost(QStringLiteral("git@192.168.0.10")));
    QVERIFY(!OwnServer::isValidHost(QStringLiteral("-oProxyCommand=touch /tmp/x")));
    QVERIFY(!OwnServer::isValidHost(QStringLiteral("servidor rm -rf")));
    QVERIFY(!OwnServer::isValidHost(QStringLiteral("servidor;id")));
    QVERIFY(!OwnServer::isValidHost(QString()));

    QVERIFY(OwnServer::isValidPath(QStringLiteral("repos/app.git")));
    QVERIFY(!OwnServer::isValidPath(QStringLiteral("-x")));
    QVERIFY(!OwnServer::isValidPath(QStringLiteral("a\nb")));

    const QStringList arguments = OwnServer::sshArguments(QStringLiteral("ana@servidor"), QStringLiteral("repos/l'app $(id).git"));
    QCOMPARE(arguments.size(), 3);
    QCOMPARE(arguments.at(0), QStringLiteral("--"));
    QCOMPARE(arguments.at(1), QStringLiteral("ana@servidor"));
    QCOMPARE(arguments.at(2), QStringLiteral("git init --bare -q -- 'repos/l'\\''app $(id).git'"));
    // What the server's shell would read: one argument, no command run.
    const GitResult shell = runProgram(QStringLiteral("sh"), {QStringLiteral("-c"), QStringLiteral("printf '%s|' ") + OwnServer::shellQuote(QStringLiteral("l'app $(id).git"))});
    QCOMPARE(shell.standardOutput, QByteArray("l'app $(id).git|"));
    QCOMPARE(OwnServer::address(QStringLiteral("ana@servidor"), QStringLiteral("repos/app.git")), QStringLiteral("ana@servidor:repos/app.git"));
}

void TestSetup::externalProcess()
{
    QCOMPARE(runProgram(QStringLiteral("cat"), {}, "entrada").standardOutput, QByteArray("entrada"));
    QCOMPARE(runProgram(QStringLiteral("false"), {}).exitCode, 1);
    QVERIFY(!runProgram(m_dir->filePath(QStringLiteral("nao-existe")), {}).started);
}

void TestSetup::identities()
{
    const Identity global{QStringLiteral("Ana Ção"), QStringLiteral("ana@example.invalid")};
    QVERIFY(waitFor(m_runner.run(QString(), Identities::writeGlobal(global))).succeeded);
    const Identity read = Identities::parseIdentity(waitFor(m_runner.run(QString(), Identities::readGlobal())).last());
    QCOMPARE(read.name, global.name);
    QCOMPARE(read.email, global.email);

    FolderIdentity work;
    work.folder = m_dir->filePath(QStringLiteral("Trabalho da Ana"));
    work.file = Identities::suggestedFile(work.folder, m_home.path());
    QCOMPARE(work.file, m_home.path() + QStringLiteral("/.config/git/identity-trabalho-da-ana.gitconfig"));
    work.identity = {QStringLiteral("Ana Marques"), QStringLiteral("ana@empresa.invalid")};
    QVERIFY(Identities::prepareFile(work.file));
    QVERIFY(waitFor(m_runner.run(QString(), Identities::writeFolderIdentity(work))).succeeded);

    const QList<FolderIdentity> listed = Identities::parseFolderIdentities(waitFor(m_runner.run(QString(), Identities::listFolderIdentities())).last());
    QCOMPARE(listed.size(), 1);
    QCOMPARE(listed.constFirst().folder, work.folder);
    QCOMPARE(listed.constFirst().file, work.file);
    const Identity fromFile = Identities::parseIdentity(waitFor(m_runner.run(QString(), Identities::readFile(work.file))).last());
    QCOMPARE(fromFile.email, work.identity.email);

    QVERIFY(waitFor(m_runner.run(QString(), Identities::removeFolderIdentity(work.folder))).succeeded);
    QVERIFY(Identities::parseFolderIdentities(waitFor(m_runner.run(QString(), Identities::listFolderIdentities())).last()).isEmpty());
    QVERIFY(QFile::exists(work.file)); // the file itself stays
    QVERIFY(waitFor(m_runner.run(QString(), Identities::removeFolderIdentity(work.folder))).succeeded); // already gone: fine

    QFile::remove(m_home.filePath(QStringLiteral(".gitconfig")));
}

void TestSetup::folderIdentityIsUsedByGit()
{
    // The real effect: inside the folder, git commits with the folder's identity.
    FolderIdentity work;
    work.folder = m_dir->filePath(QStringLiteral("trabalho"));
    work.file = Identities::suggestedFile(work.folder, m_home.path());
    work.identity = {QStringLiteral("Ana no Trabalho"), QStringLiteral("ana@empresa.invalid")};
    QVERIFY(Identities::prepareFile(work.file));
    QVERIFY(waitFor(m_runner.run(QString(), Identities::writeFolderIdentity(work))).succeeded);

    const QString inside = work.folder + QStringLiteral("/projeto");
    const QString outside = m_dir->filePath(QStringLiteral("pessoal"));
    for (const QString &repository : {inside, outside}) {
        QDir().mkpath(repository);
        GIT_OK(repository, {QStringLiteral("init"), QStringLiteral("-q")});
    }
    QCOMPARE(git(inside, {QStringLiteral("config"), QStringLiteral("user.email")}).out.trimmed(), QByteArray("ana@empresa.invalid"));
    QVERIFY(git(outside, {QStringLiteral("config"), QStringLiteral("user.email")}).out.trimmed().isEmpty());

    QVERIFY(waitFor(m_runner.run(QString(), Identities::removeFolderIdentity(work.folder))).succeeded);
    QFile::remove(m_home.filePath(QStringLiteral(".gitconfig")));
}

void TestSetup::findsKeys()
{
    const QString ssh = m_dir->filePath(QStringLiteral(".ssh"));
    QDir().mkpath(ssh);
    QVERIFY(writeFile(ssh + QStringLiteral("/id_a"), "-----BEGIN OPENSSH PRIVATE KEY-----\nsegredo\n-----END OPENSSH PRIVATE KEY-----\n"));
    QVERIFY(writeFile(ssh + QStringLiteral("/id_a.pub"), "ssh-ed25519 AAAAchave a@x\n"));
    QVERIFY(writeFile(ssh + QStringLiteral("/so_privada"), "-----BEGIN OPENSSH PRIVATE KEY-----\nsegredo\n-----END OPENSSH PRIVATE KEY-----\n"));
    QVERIFY(writeFile(ssh + QStringLiteral("/config"), "Host x\n"));
    QVERIFY(writeFile(ssh + QStringLiteral("/known_hosts"), "github.com ssh-ed25519 AAAA\n"));
    QVERIFY(writeFile(ssh + QStringLiteral("/anotacoes.txt"), "nada\n"));
    QFile::setPermissions(ssh + QStringLiteral("/id_a"), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    QFile::setPermissions(ssh + QStringLiteral("/so_privada"), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);

    const QList<SshKey> keys = SshKeys::find(ssh);
    QCOMPARE(keys.size(), 2);
    QCOMPARE(keys.at(0).privatePath, ssh + QStringLiteral("/id_a"));
    QCOMPARE(keys.at(0).publicKey, QStringLiteral("ssh-ed25519 AAAAchave a@x"));
    QVERIFY(!keys.at(0).permissionsTooOpen);
    QCOMPARE(keys.at(1).privatePath, ssh + QStringLiteral("/so_privada"));
    QVERIFY(!keys.at(1).hasPublicKey());
    QVERIFY(keys.at(1).permissionsTooOpen);

    QFile::setPermissions(ssh, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadGroup | QFileDevice::WriteGroup
                              | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther); // 775, as on the dev machine
    QVERIFY(SshKeys::directoryTooOpen(ssh));
    QVERIFY(SshKeys::fixDirectoryPermissions(ssh));
    QVERIFY(!SshKeys::directoryTooOpen(ssh));
    QVERIFY(SshKeys::fixPermissions(keys.at(1)));
    QVERIFY(!SshKeys::find(ssh).at(1).permissionsTooOpen);
    QVERIFY(!SshKeys::directoryTooOpen(ssh));
    QCOMPARE(SshKeys::suggestedNewKeyPath(ssh), ssh + QStringLiteral("/id_ed25519"));
    QVERIFY(writeFile(ssh + QStringLiteral("/id_ed25519"), "x"));
    QCOMPARE(SshKeys::suggestedNewKeyPath(ssh), ssh + QStringLiteral("/id_ed25519_2"));
}

void TestSetup::generatesKeys()
{
    const QString ssh = m_dir->filePath(QStringLiteral(".ssh"));
    QString error;

    // Without a passphrase.
    const QString plain = ssh + QStringLiteral("/sem_senha");
    QVERIFY2(generateKey(plain, QByteArray(), &error), qPrintable(error));
    QVERIFY(runProgram(QStringLiteral("ssh-keygen"), {QStringLiteral("-y"), QStringLiteral("-P"), QString(), QStringLiteral("-f"), plain}).ok);

    // With a passphrase: it goes through the pseudo-terminal, never as an argument.
    const QString protectedKey = ssh + QStringLiteral("/com_senha");
    QVERIFY2(generateKey(protectedKey, "frase secreta com espaços", &error), qPrintable(error));
    QVERIFY(!error.contains(QStringLiteral("frase secreta")));
    const GitResult right =
        runProgram(QStringLiteral("ssh-keygen"), {QStringLiteral("-y"), QStringLiteral("-P"), QStringLiteral("frase secreta com espaços"), QStringLiteral("-f"), protectedKey});
    QVERIFY2(right.ok, right.standardError.constData());
    QVERIFY(!runProgram(QStringLiteral("ssh-keygen"), {QStringLiteral("-y"), QStringLiteral("-P"), QStringLiteral("errada"), QStringLiteral("-f"), protectedKey}).ok);

    const QList<SshKey> keys = SshKeys::find(ssh);
    QCOMPARE(keys.size(), 2);
    QVERIFY(keys.at(0).publicKey.endsWith(QStringLiteral("teste@example.invalid")));
    QVERIFY(!keys.at(0).permissionsTooOpen);

    // Never over an existing key.
    QVERIFY(!generateKey(plain, QByteArray(), &error));

    // A lost public key comes back from the private one.
    QVERIFY(QFile::remove(plain + QStringLiteral(".pub")));
    const GitResult pub = runProgram(QStringLiteral("ssh-keygen"), SshKeys::publicKeyArguments(plain));
    QVERIFY(pub.ok);
    QVERIFY(SshKeys::writePublicKey(plain, pub.standardOutput));
    QVERIFY(SshKeys::find(ssh).at(1).hasPublicKey() || SshKeys::find(ssh).at(0).hasPublicKey());
    QVERIFY(!SshKeys::writePublicKey(plain, "não é uma chave"));

    QByteArray secret("segredo");
    wipeSecret(secret);
    QVERIFY(secret.isEmpty());
}

QTEST_GUILESS_MAIN(TestSetup)

#include "tst_setup.moc"

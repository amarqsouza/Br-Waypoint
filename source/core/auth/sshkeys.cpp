#include "sshkeys.h"

#include "runner/commandlog.h"

#include <KPtyDevice>
#include <KPtyProcess>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>

namespace Waypoint
{

namespace
{
constexpr qint64 headerBytes = 64;

bool looksLikePrivateKey(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    // Only the first line: "-----BEGIN OPENSSH PRIVATE KEY-----" and the like.
    const QByteArray head = file.read(headerBytes);
    return head.startsWith("-----BEGIN ") && head.contains("PRIVATE KEY-----");
}

bool readableByOthers(const QString &path)
{
    const QFileDevice::Permissions permissions = QFileInfo(path).permissions();
    return permissions & (QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther);
}
} // namespace

void wipeSecret(QByteArray &secret)
{
    if (!secret.isEmpty()) {
        volatile char *data = secret.data();
        for (qsizetype i = 0; i < secret.size(); ++i) {
            data[i] = 0;
        }
    }
    secret.clear();
}

QString SshKeys::directory(const QString &homePath)
{
    return homePath + QStringLiteral("/.ssh");
}

QList<SshKey> SshKeys::find(const QString &directory)
{
    QList<SshKey> keys;
    const QDir dir(directory);
    if (!dir.exists()) {
        return keys;
    }
    QStringList seen;
    const QFileInfoList files = dir.entryInfoList(QDir::Files | QDir::Hidden, QDir::Name);
    for (const QFileInfo &file : files) {
        if (file.suffix() != QLatin1String("pub")) {
            continue;
        }
        SshKey key;
        key.publicPath = file.absoluteFilePath();
        QFile pub(key.publicPath);
        if (pub.open(QIODevice::ReadOnly)) {
            key.publicKey = QString::fromUtf8(pub.readLine().trimmed());
        }
        const QString privatePath = file.absolutePath() + QLatin1Char('/') + file.completeBaseName();
        if (QFileInfo(privatePath).isFile()) {
            key.privatePath = privatePath;
            key.permissionsTooOpen = readableByOthers(privatePath);
            seen << privatePath;
        }
        if (!key.publicKey.isEmpty()) {
            keys << key;
        }
    }
    // A private key copied alone (seção 8.2).
    static const QStringList notKeys{QStringLiteral("config"), QStringLiteral("known_hosts"), QStringLiteral("known_hosts.old"), QStringLiteral("authorized_keys")};
    for (const QFileInfo &file : files) {
        const QString path = file.absoluteFilePath();
        if (file.suffix() == QLatin1String("pub") || seen.contains(path) || notKeys.contains(file.fileName()) || file.size() > 64 * 1024) {
            continue;
        }
        if (!looksLikePrivateKey(path)) {
            continue;
        }
        SshKey key;
        key.privatePath = path;
        key.permissionsTooOpen = readableByOthers(path);
        keys << key;
    }
    return keys;
}

bool SshKeys::directoryTooOpen(const QString &directory)
{
    const QFileDevice::Permissions permissions = QFileInfo(directory).permissions();
    return permissions & (QFileDevice::WriteGroup | QFileDevice::WriteOther | QFileDevice::ReadOther);
}

bool SshKeys::fixPermissions(const SshKey &key, QString *error)
{
    bool ok = true;
    if (!key.privatePath.isEmpty()) {
        ok = QFile::setPermissions(key.privatePath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
    const QString directory = QFileInfo(key.privatePath.isEmpty() ? key.publicPath : key.privatePath).absolutePath();
    ok = QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner) && ok;
    if (!ok && error) {
        *error = QStringLiteral("could not change the permissions");
    }
    return ok;
}

bool SshKeys::fixDirectoryPermissions(const QString &directory)
{
    return QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}

QStringList SshKeys::publicKeyArguments(const QString &privatePath)
{
    return {QStringLiteral("-y"), QStringLiteral("-f"), privatePath};
}

bool SshKeys::writePublicKey(const QString &privatePath, const QByteArray &publicKey, QString *error)
{
    const QByteArray line = publicKey.trimmed() + '\n';
    if (!line.startsWith("ssh-") && !line.startsWith("ecdsa-") && !line.startsWith("sk-")) {
        if (error) {
            *error = QStringLiteral("not a public key");
        }
        return false;
    }
    QSaveFile file(privatePath + QStringLiteral(".pub"));
    if (!file.open(QIODevice::WriteOnly) || file.write(line) != line.size() || !file.commit()) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    return true;
}

QString SshKeys::suggestedNewKeyPath(const QString &directory)
{
    QString candidate = directory + QStringLiteral("/id_ed25519");
    for (int n = 2; QFileInfo::exists(candidate) || QFileInfo::exists(candidate + QStringLiteral(".pub")); ++n) {
        candidate = directory + QStringLiteral("/id_ed25519_%1").arg(n);
    }
    return candidate;
}

QString SshKeys::keysPage(const QString &service)
{
    if (service == QLatin1String("gitlab")) {
        return QStringLiteral("https://gitlab.com/-/user_settings/ssh_keys");
    }
    return QStringLiteral("https://github.com/settings/ssh/new");
}

QString SshKeys::fingerprintsPage(const QString &service)
{
    if (service == QLatin1String("gitlab")) {
        return QStringLiteral("https://docs.gitlab.com/user/gitlab_com/#ssh-host-keys-fingerprints");
    }
    return QStringLiteral("https://docs.github.com/pt/authentication/keeping-your-account-and-data-secure/githubs-ssh-key-fingerprints");
}

QStringList SshKeys::testArguments(const QString &service)
{
    const QString host = service == QLatin1String("gitlab") ? QStringLiteral("git@gitlab.com") : QStringLiteral("git@github.com");
    return {QStringLiteral("-T"), QStringLiteral("--"), host};
}

SshTestResult SshKeys::parseTest(const GitResult &result)
{
    SshTestResult test;
    // GitHub answers with exit 1, as it gives no shell; GitLab with 0.
    const QString output = QString::fromUtf8(result.standardOutput + '\n' + result.standardError);
    static const QRegularExpression gitHub(QStringLiteral("Hi ([^!\\s]+)! You've successfully authenticated"));
    static const QRegularExpression gitLab(QStringLiteral("Welcome to GitLab, @([^!\\s]+)!"));
    QRegularExpressionMatch match = gitHub.match(output);
    if (!match.hasMatch()) {
        match = gitLab.match(output);
    }
    if (match.hasMatch()) {
        test.outcome = SshTestResult::Outcome::Authenticated;
        test.user = match.captured(1);
    } else if (output.contains(QLatin1String("Permission denied"))) {
        test.outcome = SshTestResult::Outcome::KeyRefused;
    }
    return test;
}

// ---------------------------------------------------------- SshKeyGenerator

SshKeyGenerator::SshKeyGenerator(QObject *parent)
    : QObject(parent)
{
}

SshKeyGenerator::~SshKeyGenerator()
{
    wipe();
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->kill();
        m_process->waitForFinished(1000);
    }
}

void SshKeyGenerator::wipe()
{
    wipeSecret(m_passphrase);
    wipeSecret(m_output);
}

void SshKeyGenerator::start(const QString &path, const QString &comment, QByteArray &passphrase)
{
    m_passphrase = passphrase;
    m_passphrase.detach();
    wipeSecret(passphrase);
    m_path = path;
    m_answered = 0;
    m_output.clear();

    if (QFileInfo::exists(path) || QFileInfo::exists(path + QStringLiteral(".pub"))) {
        wipe();
        Q_EMIT finished(false, QStringLiteral("a key already exists at %1").arg(path));
        return;
    }
    QDir().mkpath(QFileInfo(path).absolutePath());

    m_process = new KPtyProcess(this);
    m_process->setPtyChannels(KPtyProcess::AllChannels);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    environment.remove(QStringLiteral("LANGUAGE"));
    m_process->setProcessEnvironment(environment);
    // Arguments as a list; the passphrase is never one of them (P3).
    m_process->setProgram(QStringLiteral("ssh-keygen"),
                          {QStringLiteral("-t"), QStringLiteral("ed25519"), QStringLiteral("-C"), comment, QStringLiteral("-f"), path, QStringLiteral("-q")});
    connect(m_process->pty(), &KPtyDevice::readyRead, this, &SshKeyGenerator::readPrompt);
    connect(m_process, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus) {
        processFinished(exitCode);
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            wipe();
            Q_EMIT finished(false, m_process->errorString());
        }
    });
    m_process->start();
}

void SshKeyGenerator::readPrompt()
{
    m_output += m_process->pty()->readAll();
    // "Enter passphrase for ... (empty for no passphrase):" and "Enter same passphrase again:"
    const int prompts = static_cast<int>(m_output.count("Enter "));
    while (m_answered < prompts && m_answered < 2) {
        m_process->pty()->write(m_passphrase + '\n');
        ++m_answered;
    }
}

void SshKeyGenerator::processFinished(int exitCode)
{
    const bool ok = exitCode == 0 && QFileInfo::exists(m_path) && QFileInfo::exists(m_path + QStringLiteral(".pub"));
    // The command log (P7) gets the command and its exit code, never what went
    // through the pseudo-terminal (P3).
    GitResult logged;
    logged.started = true;
    logged.exitCode = exitCode;
    logged.ok = ok;
    const QStringList command = m_process->program(); // KProcess: the program, then its arguments
    CommandLog::instance()->recordProgram(QString(), command.value(0), command.mid(1), logged, false, false);
    QString error;
    if (!ok) {
        // ssh-keygen's own words, without anything the user typed.
        error = QString::fromUtf8(m_output).remove(QLatin1Char('\r')).trimmed();
    }
    wipe();
    Q_EMIT finished(ok, error);
}

} // namespace Waypoint

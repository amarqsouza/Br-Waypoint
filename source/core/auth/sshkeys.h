#pragma once

#include "runner/gitcommand.h"

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

class KPtyProcess;

namespace Waypoint
{

/** An SSH key of the user (specs.md, seção 8.2). */
struct SshKey {
    QString privatePath;
    /// Empty when only the private key was copied to ~/.ssh.
    QString publicPath;
    /// The public key, one line: what the user pastes on the service.
    QString publicKey;
    /// ssh refuses a private key that other users can read.
    bool permissionsTooOpen = false;

    bool hasPublicKey() const
    {
        return !publicKey.isEmpty();
    }
};

/** What `ssh -T git@github.com` answered (seção 8.2). */
struct SshTestResult {
    enum class Outcome {
        /// The service knows the key: "Hi <user>!" (GitHub), "Welcome to GitLab, @<user>!".
        Authenticated,
        /// "Permission denied (publickey)": the public key is not on the service yet.
        KeyRefused,
        Failed,
    };
    Outcome outcome = Outcome::Failed;
    QString user;
};

class SshKeys
{
public:
    static QString directory(const QString &homePath);

    /**
     * The keys in @p directory: each "*.pub" with its private key, and private
     * keys without a public one, recognized by their first line only (the
     * rest of a private key is never read).
     */
    static QList<SshKey> find(const QString &directory);
    /// ~/.ssh readable by others, or writable by the group.
    static bool directoryTooOpen(const QString &directory);
    /// chmod 600 on the key and 700 on its folder.
    static bool fixPermissions(const SshKey &key, QString *error = nullptr);
    /// chmod 700 on ~/.ssh only.
    static bool fixDirectoryPermissions(const QString &directory);

    /// `ssh-keygen -y -f <key>`: prints the public key of a private one.
    static QStringList publicKeyArguments(const QString &privatePath);
    /// Writes <key>.pub from the output of publicKeyArguments().
    static bool writePublicKey(const QString &privatePath, const QByteArray &publicKey, QString *error = nullptr);

    /// id_ed25519, or id_ed25519_2... when taken.
    static QString suggestedNewKeyPath(const QString &directory);

    /// The service's page to paste a public key on.
    static QString keysPage(const QString &service);
    /// GitHub's official fingerprints, to check the first connection.
    static QString fingerprintsPage(const QString &service);

    /// `ssh -T -- git@github.com`: does the service accept one of the keys?
    static QStringList testArguments(const QString &service);
    static SshTestResult parseTest(const GitResult &result);
};

/**
 * Generates a new ed25519 key (seção 8.2, passo 2). ssh-keygen reads the
 * passphrase from a terminal, and passing it with -N would show it in `ps`:
 * the passphrase goes through a pseudo-terminal (KPtyProcess), the only place
 * where a secret passes through the app (P3 exception, seção 16 item 13).
 * It is never stored and its memory is overwritten right after.
 */
class SshKeyGenerator : public QObject
{
    Q_OBJECT

public:
    explicit SshKeyGenerator(QObject *parent = nullptr);
    ~SshKeyGenerator() override;

    /// @p passphrase is taken over and wiped; empty means no passphrase.
    void start(const QString &path, const QString &comment, QByteArray &passphrase);

Q_SIGNALS:
    void finished(bool ok, const QString &error);

private:
    void readPrompt();
    void processFinished(int exitCode);
    void wipe();

    KPtyProcess *m_process = nullptr;
    QByteArray m_passphrase;
    QByteArray m_output;
    QString m_path;
    int m_answered = 0;
};

/// Overwrites the bytes of @p secret, then empties it.
void wipeSecret(QByteArray &secret);

} // namespace Waypoint

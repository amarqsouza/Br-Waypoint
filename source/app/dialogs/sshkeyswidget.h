#pragma once

#include "auth/sshkeys.h"

#include <QWidget>

class KMessageWidget;
class QPushButton;
class QTreeWidget;

namespace Waypoint
{

/**
 * The SSH part of "Identidades e conexão" (specs.md, seção 8.2): the keys in
 * ~/.ssh, "Copiar" for the public key, a new key with the passphrase asked
 * in a KDE dialog, the public key recreated when only the private one was
 * copied, permissions fixed, and the service's page to paste the key on.
 */
class SshKeysWidget : public QWidget
{
    Q_OBJECT

public:
    explicit SshKeysWidget(QWidget *parent = nullptr);

    /// "github" or "gitlab": which page "Abrir a página de chaves" opens.
    void setService(const QString &service);
    void reload();

    QList<SshKey> keys() const;
    /// The selected key, or nullptr.
    const SshKey *selectedKey() const;
    void selectKey(const QString &privatePath);
    /// For the tests: what "Copiar" would put on the clipboard.
    QString selectedPublicKey() const;

    /// Generates a key without asking (for the tests); @p passphrase is wiped.
    void generateKey(const QString &path, const QString &comment, QByteArray &passphrase);

Q_SIGNALS:
    void keysChanged();
    void message(int type, const QString &text);

private:
    void updateButtons();
    void copyPublicKey();
    void askAndGenerate();
    void recreatePublicKey();
    void fixPermissions();
    void openKeysPage();

    QString m_service = QStringLiteral("github");
    QString m_directory;
    QList<SshKey> m_keys;
    KMessageWidget *m_message = nullptr;
    QTreeWidget *m_list = nullptr;
    QPushButton *m_copyButton = nullptr;
    QPushButton *m_generateButton = nullptr;
    QPushButton *m_recreateButton = nullptr;
    QPushButton *m_fixButton = nullptr;
    QPushButton *m_pageButton = nullptr;
};

} // namespace Waypoint

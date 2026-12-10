#pragma once

#include "auth/identities.h"

#include <QDialog>

class KMessageWidget;
class QComboBox;
class QLineEdit;
class QPushButton;
class QTabWidget;
class QTreeWidget;

namespace Waypoint
{

class GitRunner;
class SshKeysWidget;

/**
 * "Identidades e conexão" (specs.md, seções 8.1 e 8.2): the global name and
 * e-mail, other identities for some folders (includeIf), the SSH keys and
 * the guidance for HTTPS tokens. Only Git's and SSH's own files are edited.
 */
class IdentitiesDialog : public QDialog
{
    Q_OBJECT

public:
    enum Tab {
        IdentityTab,
        KeysTab,
        HttpsTab,
    };

    IdentitiesDialog(GitRunner *runner, QWidget *parent = nullptr);

    void showTab(Tab tab);
    bool isLoading() const;

    /// For the tests.
    QLineEdit *nameEdit() const;
    QLineEdit *emailEdit() const;
    void saveGlobal();
    QList<FolderIdentity> folderIdentities() const;
    /// Adds or replaces the identity of @p folder.
    void saveFolderIdentity(const QString &folder, const Identity &identity);
    void removeFolderIdentity(const QString &folder);
    QString identityMessage() const;
    QString keysMessage() const;
    SshKeysWidget *keysWidget() const;

Q_SIGNALS:
    void loaded();
    void saved();

private:
    void load();
    void loadFolderFiles(const QList<FolderIdentity> &entries);
    void showFolderIdentities();
    void addFolderIdentity();
    void testSsh();

    GitRunner *m_runner;
    int m_loading = 0;
    QList<FolderIdentity> m_folders;

    QTabWidget *m_tabs = nullptr;
    KMessageWidget *m_identityMessage = nullptr;
    QLineEdit *m_name = nullptr;
    QLineEdit *m_email = nullptr;
    QPushButton *m_saveButton = nullptr;
    QTreeWidget *m_folderList = nullptr;
    QPushButton *m_removeButton = nullptr;

    QComboBox *m_service = nullptr;
    SshKeysWidget *m_keys = nullptr;
    KMessageWidget *m_keysMessage = nullptr;
    QPushButton *m_testButton = nullptr;
};

} // namespace Waypoint

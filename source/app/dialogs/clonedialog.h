#pragma once

#include <QDialog>
#include <QPointer>

class KMessageWidget;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;

namespace Waypoint
{

class GitJob;
class GitRunner;

/**
 * "Clonar aqui" (specs.md, seção 7.2.2): asks for the address (rules of
 * seção 7.2.3) and the name of the new folder, then runs
 * `git clone --progress -- <address> <folder>` with progress and Cancel.
 */
class CloneDialog : public QDialog
{
    Q_OBJECT

public:
    CloneDialog(GitRunner *runner, const QString &parentFolder, QWidget *parent = nullptr);

    void setAddress(const QString &address);
    void setFolderName(const QString &name);
    QString folderName() const;
    /// Starts cloning, if the address and the folder are fine.
    void startClone();

    bool isBusy() const;
    QString messageText() const;
    bool isUseWithoutCredentialOffered() const;
    void useWithoutCredential();
    /// An https:// address of GitHub or GitLab, on a computer with an SSH key (seção 7.2.3).
    bool isSshFormOffered() const;
    void useSshForm();

Q_SIGNALS:
    /// The clone is ready: open it.
    void cloned(const QString &path);
    /// "Abrir Identidades e conexão" after an authentication failure (seção 9).
    void identitiesRequested();

protected:
    void reject() override;

private:
    void addressEdited();
    /// The address and folder problems, shown under the fields; false when there is one.
    bool validate();
    void finished(GitJob *job);
    void setBusy(bool busy);
    QString targetPath() const;

    GitRunner *m_runner;
    QString m_parentFolder;
    QPointer<GitJob> m_job;
    bool m_folderEdited = false;
    QString m_withoutCredentials;
    QString m_sshForm;
    bool m_hasSshKey = false;

    QLineEdit *m_address = nullptr;
    QLineEdit *m_folder = nullptr;
    QLabel *m_target = nullptr;
    KMessageWidget *m_message = nullptr;
    QLabel *m_phase = nullptr;
    QProgressBar *m_progress = nullptr;
    QPushButton *m_cloneButton = nullptr;
    QPushButton *m_identitiesButton = nullptr;
    QPushButton *m_cancelButton = nullptr;
};

} // namespace Waypoint

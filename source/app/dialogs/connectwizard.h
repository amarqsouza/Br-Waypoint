#pragma once

#include <QPointer>
#include <QWizard>

class KMessageWidget;
class QCheckBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;

namespace Waypoint
{

class ExternalProcess;
class GitJob;
class GitRunner;
class SshKeysWidget;
class WizardPage;

/**
 * "Conectar a um servidor" (specs.md, seção 7.2.4): service, connection,
 * creating the repository on the server, address, connection test, saving
 * the server and the first send. In ChangeAddress mode only the address,
 * the test and the saving ("Ver e trocar o servidor depois").
 */
class ConnectWizard : public QWizard
{
    Q_OBJECT

public:
    enum class Mode {
        Connect,
        ChangeAddress,
    };
    enum PageId {
        ServicePage,
        ConnectionPage,
        CreatePage,
        AddressPage,
        TestPage,
        SavePage,
    };
    enum class Service {
        GitHub,
        GitLab,
        OwnServer,
        HaveAddress,
    };
    enum class TestState {
        NotRun,
        Running,
        Failed,
        /// The server's repository is empty: the normal case.
        Empty,
        /// It already has commits (created with a README, for example).
        HasContent,
        /// GitLab creating the project on the first send: nothing to test yet.
        Skipped,
    };

    ConnectWizard(GitRunner *runner, const QString &repositoryRoot, Mode mode, QWidget *parent = nullptr);
    ~ConnectWizard() override;

    /// True once the current server and the commits were read.
    bool isReady() const;
    Service service() const;
    void setService(Service service);
    void setUseSsh(bool useSsh);
    QString address() const;
    void setAddress(const QString &address);
    /// The current address of "origin", credentials masked; empty when there is none.
    QString currentServerAddress() const;
    QString addressMessage() const;
    /// For the address that was typed or, before that, for the current one.
    bool isSshFormOffered() const;
    void useSshForm();
    void useAddressWithoutCredential();

    void setOwnServer(const QString &host, const QString &path);
    void setGitLabNamespace(const QString &name);
    void setGitLabProjectExists(bool exists);

    void runConnectionTest();
    TestState testState() const;
    QString testMessage() const;
    bool isSaved() const;
    QString saveMessage() const;
    bool sendAfterwards() const;

    /// For the tests: the page GitHub's button opens.
    QString gitHubPageUrl() const;
    SshKeysWidget *keysWidget() const;

Q_SIGNALS:
    void repositoryChanged();
    /// The first send (passo 7): open "Enviar" for the repository.
    void sendRequested();

protected:
    void done(int result) override;

private:
    void buildServicePage();
    void buildConnectionPage();
    void buildCreatePage();
    void buildAddressPage();
    void buildTestPage();
    void buildSavePage();

    void loadCurrentState();
    void updateConnectionPage();
    void updateCreatePage();
    void createOnOwnServer();
    void validateAddress();
    /// Fills the address, unless the user typed one.
    void prefillAddress(const QString &address);
    bool confirmAddressChange();
    void addSshFormAction(KMessageWidget *message);
    void testFinished(GitJob *job);
    void enterTestPage();
    void save();
    QString serviceName() const;

    GitRunner *m_runner;
    QString m_root;
    QString m_folderName;
    Mode m_mode;
    Service m_service = Service::GitHub;
    bool m_useSsh = true;
    bool m_ready = false;
    QString m_currentUrl;
    bool m_hasCommits = false;
    bool m_serverCreated = false;
    QString m_withoutCredentials;
    /// The SSH form of the address on the screen, or of the current one if there is none.
    QString m_sshForm;
    /// What the address became when leaving the page, because the connection is through SSH.
    QString m_convertedAddress;
    /// An own key, to offer the SSH form where the connection was not asked about.
    bool m_hasSshKey = false;
    QString m_lastPrefill;
    TestState m_testState = TestState::NotRun;
    QString m_testedAddress;
    bool m_saved = false;
    QPointer<GitJob> m_job;
    QPointer<ExternalProcess> m_process;

    WizardPage *m_servicePage = nullptr;
    QRadioButton *m_gitHub = nullptr;
    QRadioButton *m_gitLab = nullptr;
    QRadioButton *m_ownServer = nullptr;
    QRadioButton *m_haveAddress = nullptr;

    WizardPage *m_connectionPage = nullptr;
    QRadioButton *m_ssh = nullptr;
    QRadioButton *m_https = nullptr;
    QWidget *m_httpsBox = nullptr;
    QLabel *m_httpsText = nullptr;
    QPushButton *m_tokenButton = nullptr;
    SshKeysWidget *m_keys = nullptr;

    WizardPage *m_createPage = nullptr;
    QWidget *m_gitHubBox = nullptr;
    QWidget *m_gitLabBox = nullptr;
    QWidget *m_ownServerBox = nullptr;
    QLineEdit *m_gitLabNamespace = nullptr;
    QCheckBox *m_gitLabExists = nullptr;
    QLineEdit *m_host = nullptr;
    QLineEdit *m_path = nullptr;
    QCheckBox *m_ownServerExists = nullptr;
    QPushButton *m_createButton = nullptr;
    KMessageWidget *m_createMessage = nullptr;

    WizardPage *m_addressPage = nullptr;
    KMessageWidget *m_currentMessage = nullptr;
    QLineEdit *m_address = nullptr;
    KMessageWidget *m_addressMessage = nullptr;

    WizardPage *m_testPage = nullptr;
    QLabel *m_testIntro = nullptr;
    QLabel *m_fingerprints = nullptr;
    QPushButton *m_testButton = nullptr;
    QProgressBar *m_testProgress = nullptr;
    KMessageWidget *m_testMessage = nullptr;

    WizardPage *m_savePage = nullptr;
    KMessageWidget *m_saveMessage = nullptr;
    QCheckBox *m_sendNow = nullptr;
};

} // namespace Waypoint

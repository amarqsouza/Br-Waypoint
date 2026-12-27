#include "connectwizard.h"

#include "auth/sshkeys.h"
#include "dialogs/failuretexts.h"
#include "dialogs/sshkeyswidget.h"
#include "operations/gitfailure.h"
#include "operations/remoteaddress.h"
#include "operations/repositorysetup.h"
#include "runner/externalprocess.h"
#include "runner/gitcommand.h"
#include "runner/gitrunner.h"

#include <KGuiItem>
#include <KLocalizedString>
#include <KMessageBox>
#include <KMessageWidget>

#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDir>
#include <QDesktopServices>
#include <QFileInfo>
#include <QFormLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>

namespace Waypoint
{

/** A wizard page whose navigation is decided by the wizard (lambdas). */
class WizardPage : public QWizardPage
{
public:
    using QWizardPage::QWizardPage;

    std::function<int()> next;
    std::function<bool()> complete;
    std::function<void()> enter;
    std::function<bool()> leave;

    int nextId() const override
    {
        return next ? next() : QWizardPage::nextId();
    }
    bool isComplete() const override
    {
        return complete ? complete() : true;
    }
    void initializePage() override
    {
        if (enter) {
            enter();
        }
    }
    bool validatePage() override
    {
        // QWizard::next() does not look at isComplete(): only the button does.
        return isComplete() && (leave ? leave() : true);
    }
    void changed()
    {
        Q_EMIT completeChanged();
    }
};

namespace
{
KMessageWidget *makeMessage(QWidget *parent)
{
    auto *message = new KMessageWidget(parent);
    message->setWordWrap(true);
    message->setCloseButtonVisible(false);
    message->hide();
    return message;
}

QLabel *makeText(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    return label;
}

/// A project path GitLab accepts: letters, digits, "_", "-" and ".".
QString pathSlug(const QString &name)
{
    QString slug = name.trimmed();
    static const QRegularExpression other(QStringLiteral("[^A-Za-z0-9_.-]+"));
    slug.replace(other, QStringLiteral("-"));
    return slug.isEmpty() ? QStringLiteral("projeto") : slug;
}

void openPage(const QString &url)
{
    QDesktopServices::openUrl(QUrl::fromEncoded(url.toLatin1()));
}
} // namespace

ConnectWizard::ConnectWizard(GitRunner *runner, const QString &repositoryRoot, Mode mode, QWidget *parent)
    : QWizard(parent)
    , m_runner(runner)
    , m_root(repositoryRoot)
    , m_folderName(QFileInfo(repositoryRoot).fileName())
    , m_mode(mode)
    , m_hasSshKey(!SshKeys::find(SshKeys::directory(QDir::homePath())).isEmpty())
{
    setWindowTitle(mode == Mode::Connect ? i18nc("@title:window", "Connect to a Server") : i18nc("@title:window", "Change the Server's Address"));
    setOption(QWizard::NoBackButtonOnLastPage, false);
    setOption(QWizard::NoCancelButtonOnLastPage, true);

    buildServicePage();
    buildConnectionPage();
    buildCreatePage();
    buildAddressPage();
    buildTestPage();
    buildSavePage();
    setStartId(mode == Mode::Connect ? ServicePage : AddressPage);
    resize(680, 560);

    loadCurrentState();
}

ConnectWizard::~ConnectWizard() = default;

QString ConnectWizard::serviceName() const
{
    switch (m_service) {
    case Service::GitHub:
        return QStringLiteral("github");
    case Service::GitLab:
        return QStringLiteral("gitlab");
    default:
        return RemoteAddress::parse(m_address->text()).service;
    }
}

// ------------------------------------------------------------------ pages

void ConnectWizard::buildServicePage()
{
    m_servicePage = new WizardPage(this);
    m_servicePage->setTitle(i18nc("@title", "Where Will the Repository Be?"));
    m_servicePage->setSubTitle(i18nc("@info", "Br Waypoint connects this repository to a server, so its commits can be sent there and received from there."));

    m_gitHub = new QRadioButton(QStringLiteral("GitHub"), m_servicePage);
    m_gitLab = new QRadioButton(QStringLiteral("GitLab"), m_servicePage);
    m_ownServer = new QRadioButton(i18nc("@option:radio", "My own server, through SSH"), m_servicePage);
    m_haveAddress = new QRadioButton(i18nc("@option:radio", "I already have the address of the repository"), m_servicePage);
    m_gitHub->setChecked(true);
    auto *group = new QButtonGroup(m_servicePage);
    for (QRadioButton *button : {m_gitHub, m_gitLab, m_ownServer, m_haveAddress}) {
        group->addButton(button);
    }
    connect(group, &QButtonGroup::buttonToggled, this, [this](QAbstractButton *, bool) {
        m_service = m_gitLab->isChecked() ? Service::GitLab
            : m_ownServer->isChecked()    ? Service::OwnServer
            : m_haveAddress->isChecked()  ? Service::HaveAddress
                                          : Service::GitHub;
    });

    auto *layout = new QVBoxLayout(m_servicePage);
    layout->addWidget(m_gitHub);
    layout->addWidget(m_gitLab);
    layout->addWidget(m_ownServer);
    layout->addWidget(m_haveAddress);
    layout->addStretch();

    m_servicePage->next = [] {
        return int(ConnectionPage);
    };
    setPage(ServicePage, m_servicePage);
}

void ConnectWizard::buildConnectionPage()
{
    m_connectionPage = new WizardPage(this);
    m_connectionPage->setTitle(i18nc("@title", "How Will You Connect?"));
    m_connectionPage->setSubTitle(i18nc("@info",
                                        "GitHub and GitLab do not accept the account's password for Git: "
                                        "they need an SSH key or a token. This is set up once."));

    m_ssh = new QRadioButton(i18nc("@option:radio", "With an SSH key (recommended)"), m_connectionPage);
    m_https = new QRadioButton(i18nc("@option:radio", "Through HTTPS, with a token"), m_connectionPage);
    m_ssh->setChecked(true);
    auto *group = new QButtonGroup(m_connectionPage);
    group->addButton(m_ssh);
    group->addButton(m_https);
    connect(group, &QButtonGroup::buttonToggled, this, [this](QAbstractButton *, bool) {
        m_useSsh = m_ssh->isChecked();
        updateConnectionPage();
    });

    m_keys = new SshKeysWidget(m_connectionPage);

    m_httpsBox = new QWidget(m_connectionPage);
    m_httpsText = makeText(QString(), m_httpsBox);
    m_tokenButton = new QPushButton(QIcon::fromTheme(QStringLiteral("internet-services")), QString(), m_httpsBox);
    connect(m_tokenButton, &QPushButton::clicked, this, [this] {
        openPage(ServicePages::tokenPage(serviceName()));
    });
    auto *httpsLayout = new QVBoxLayout(m_httpsBox);
    httpsLayout->setContentsMargins(0, 0, 0, 0);
    httpsLayout->addWidget(m_httpsText);
    httpsLayout->addWidget(m_tokenButton, 0, Qt::AlignLeft);
    httpsLayout->addStretch();

    auto *layout = new QVBoxLayout(m_connectionPage);
    layout->addWidget(m_ssh);
    layout->addWidget(m_https);
    layout->addWidget(m_keys, 1);
    layout->addWidget(m_httpsBox, 1);

    m_connectionPage->enter = [this] {
        updateConnectionPage();
    };
    m_connectionPage->next = [this] {
        return int(m_service == Service::HaveAddress ? AddressPage : CreatePage);
    };
    setPage(ConnectionPage, m_connectionPage);
}

void ConnectWizard::updateConnectionPage()
{
    // An own server is reached through SSH only.
    const bool ownServer = m_service == Service::OwnServer;
    m_https->setVisible(!ownServer);
    if (ownServer && !m_ssh->isChecked()) {
        m_ssh->setChecked(true);
    }
    m_keys->setService(m_service == Service::GitLab ? QStringLiteral("gitlab") : QStringLiteral("github"));
    m_keys->setVisible(m_useSsh);
    m_httpsBox->setVisible(!m_useSsh);

    const QString remember = i18nc("@info",
                                   "When Git asks, type your user name and paste the token in the password field; "
                                   "check “remember” to keep it in the KDE wallet. Br Waypoint never sees the token.");
    switch (m_service) {
    case Service::GitHub:
        m_httpsText->setText(i18nc("@info",
                                   "Create a fine-grained token with access only to this repository, the permission "
                                   "“Contents: Read and write” and an expiration date. When it expires, sending fails and you create another one.")
                             + QLatin1Char(' ') + remember);
        m_tokenButton->setText(i18nc("@action:button", "Open GitHub's Token Page"));
        m_tokenButton->show();
        break;
    case Service::GitLab:
        m_httpsText->setText(i18nc("@info", "Create a personal access token with the scope “write_repository” and an expiration date.")
                             + QLatin1Char(' ') + remember);
        m_tokenButton->setText(i18nc("@action:button", "Open GitLab's Token Page"));
        m_tokenButton->show();
        break;
    default:
        m_httpsText->setText(i18nc("@info", "Your server tells which user and token, or password, to use.") + QLatin1Char(' ') + remember);
        m_tokenButton->hide();
        break;
    }
}

void ConnectWizard::buildCreatePage()
{
    m_createPage = new WizardPage(this);

    // GitHub: its own form, filled through documented parameters.
    m_gitHubBox = new QWidget(m_createPage);
    auto *readmeWarning = makeMessage(m_gitHubBox);
    readmeWarning->setMessageType(KMessageWidget::Warning);
    readmeWarning->setText(i18nc("@info",
                                 "On the page that opens, do not check “Add README”, “.gitignore” or “license”. "
                                 "The repository must be born empty, because its content is already on this computer."));
    readmeWarning->show();
    auto *gitHubButton = new QPushButton(QIcon::fromTheme(QStringLiteral("internet-services")), i18nc("@action:button", "Open GitHub to Create the Repository"), m_gitHubBox);
    connect(gitHubButton, &QPushButton::clicked, this, [this] {
        openPage(gitHubPageUrl());
    });
    auto *gitHubLayout = new QVBoxLayout(m_gitHubBox);
    gitHubLayout->setContentsMargins(0, 0, 0, 0);
    gitHubLayout->addWidget(readmeWarning);
    gitHubLayout->addWidget(makeText(i18nc("@info",
                                           "The page comes filled with the folder's name, as a private repository; "
                                           "for a public one, change it there. After creating it, copy its address and continue. "
                                           "If the repository already exists, just continue."),
                                     m_gitHubBox));
    gitHubLayout->addWidget(gitHubButton, 0, Qt::AlignLeft);
    gitHubLayout->addStretch();

    // GitLab: the first send creates the project.
    m_gitLabBox = new QWidget(m_createPage);
    m_gitLabNamespace = new QLineEdit(m_gitLabBox);
    m_gitLabNamespace->setPlaceholderText(i18nc("@info:placeholder", "your user name or group"));
    m_gitLabExists = new QCheckBox(i18nc("@option:check", "The project already exists on GitLab"), m_gitLabBox);
    auto *gitLabButton = new QPushButton(QIcon::fromTheme(QStringLiteral("internet-services")), i18nc("@action:button", "Open GitLab's New Project Page"), m_gitLabBox);
    connect(gitLabButton, &QPushButton::clicked, this, [] {
        openPage(ServicePages::gitLabNewProject());
    });
    auto *gitLabForm = new QFormLayout;
    gitLabForm->addRow(i18nc("@label:textbox", "User or group on GitLab:"), m_gitLabNamespace);
    auto *gitLabLayout = new QVBoxLayout(m_gitLabBox);
    gitLabLayout->setContentsMargins(0, 0, 0, 0);
    gitLabLayout->addWidget(makeText(i18nc("@info",
                                           "GitLab creates the project when it receives the first send, as a private project. "
                                           "Paths that were already used or renamed do not work: in that case, create the project on GitLab's page."),
                                     m_gitLabBox));
    gitLabLayout->addLayout(gitLabForm);
    gitLabLayout->addWidget(m_gitLabExists);
    gitLabLayout->addWidget(gitLabButton, 0, Qt::AlignLeft);
    gitLabLayout->addStretch();

    // Own server: `ssh -- <host> git init --bare <path>`.
    m_ownServerBox = new QWidget(m_createPage);
    m_host = new QLineEdit(m_ownServerBox);
    m_host->setPlaceholderText(i18nc("@info:placeholder", "user@server"));
    m_path = new QLineEdit(m_ownServerBox);
    m_path->setText(m_folderName + QStringLiteral(".git"));
    m_ownServerExists = new QCheckBox(i18nc("@option:check", "The repository already exists on the server"), m_ownServerBox);
    m_createButton = new QPushButton(QIcon::fromTheme(QStringLiteral("folder-new")), i18nc("@action:button", "Create on the Server"), m_ownServerBox);
    m_createMessage = makeMessage(m_ownServerBox);
    connect(m_createButton, &QPushButton::clicked, this, &ConnectWizard::createOnOwnServer);
    for (QLineEdit *edit : {m_host, m_path}) {
        connect(edit, &QLineEdit::textEdited, this, [this] {
            m_serverCreated = false;
            m_createPage->changed();
        });
    }
    connect(m_ownServerExists, &QCheckBox::toggled, m_createPage, &WizardPage::changed);
    auto *ownForm = new QFormLayout;
    ownForm->addRow(i18nc("@label:textbox", "Server:"), m_host);
    ownForm->addRow(i18nc("@label:textbox", "Path on the server:"), m_path);
    auto *ownLayout = new QVBoxLayout(m_ownServerBox);
    ownLayout->setContentsMargins(0, 0, 0, 0);
    ownLayout->addWidget(makeText(i18nc("@info",
                                        "Br Waypoint creates an empty repository on the server through SSH. "
                                        "A relative path starts at your home folder on the server."),
                                  m_ownServerBox));
    ownLayout->addLayout(ownForm);
    ownLayout->addWidget(m_createButton, 0, Qt::AlignLeft);
    ownLayout->addWidget(m_ownServerExists);
    ownLayout->addWidget(m_createMessage);
    ownLayout->addStretch();

    auto *layout = new QVBoxLayout(m_createPage);
    layout->addWidget(m_gitHubBox);
    layout->addWidget(m_gitLabBox);
    layout->addWidget(m_ownServerBox);

    m_createPage->enter = [this] {
        updateCreatePage();
    };
    m_createPage->complete = [this] {
        if (m_service != Service::OwnServer) {
            return true;
        }
        const bool valid = OwnServer::isValidHost(m_host->text().trimmed()) && OwnServer::isValidPath(m_path->text().trimmed());
        return valid && !m_process && (m_serverCreated || m_ownServerExists->isChecked());
    };
    m_createPage->leave = [this] {
        // The address follows from what was typed here.
        if (m_service == Service::OwnServer) {
            prefillAddress(OwnServer::address(m_host->text().trimmed(), m_path->text().trimmed()));
        } else if (m_service == Service::GitLab && !m_gitLabNamespace->text().trimmed().isEmpty()) {
            const QString owner = m_gitLabNamespace->text().trimmed();
            const QString project = pathSlug(m_folderName);
            prefillAddress(m_useSsh ? QStringLiteral("git@gitlab.com:%1/%2.git").arg(owner, project)
                                    : QStringLiteral("https://gitlab.com/%1/%2.git").arg(owner, project));
        }
        return true;
    };
    m_createPage->next = [] {
        return int(AddressPage);
    };
    setPage(CreatePage, m_createPage);
}

void ConnectWizard::updateCreatePage()
{
    m_gitHubBox->setVisible(m_service == Service::GitHub);
    m_gitLabBox->setVisible(m_service == Service::GitLab);
    m_ownServerBox->setVisible(m_service == Service::OwnServer);
    switch (m_service) {
    case Service::GitHub:
        m_createPage->setTitle(i18nc("@title", "Create the Repository on GitHub"));
        break;
    case Service::GitLab:
        m_createPage->setTitle(i18nc("@title", "The Project on GitLab"));
        break;
    default:
        m_createPage->setTitle(i18nc("@title", "Create the Repository on the Server"));
        break;
    }
    m_createPage->setSubTitle(QString());
}

void ConnectWizard::createOnOwnServer()
{
    const QString host = m_host->text().trimmed();
    const QString path = m_path->text().trimmed();
    if (!OwnServer::isValidHost(host)) {
        FailureTexts::show(m_createMessage, KMessageWidget::Warning, i18nc("@info", "Type the server as “server” or “user@server”, without spaces."));
        return;
    }
    if (!OwnServer::isValidPath(path)) {
        FailureTexts::show(m_createMessage, KMessageWidget::Warning, i18nc("@info", "Type a path on the server that does not start with “-”."));
        return;
    }
    m_createButton->setEnabled(false);
    FailureTexts::show(m_createMessage, KMessageWidget::Information, i18nc("@info:progress", "Creating the repository on the server…"));
    m_process = ExternalProcess::start(QStringLiteral("ssh"), OwnServer::sshArguments(host, path), this);
    connect(m_process, &ExternalProcess::finished, this, [this](const GitResult &result) {
        m_process.clear();
        m_createButton->setEnabled(true);
        if (result.canceled) {
            m_createMessage->hide();
        } else if (!result.started) {
            FailureTexts::show(m_createMessage, KMessageWidget::Error, i18nc("@info", "The program ssh is not installed. Install the package “openssh-client”."));
        } else if (result.ok) {
            m_serverCreated = true;
            FailureTexts::show(m_createMessage, KMessageWidget::Positive, i18nc("@info", "Repository created on the server."));
        } else {
            FailureTexts::show(m_createMessage,
                               KMessageWidget::Error,
                               i18nc("@info", "The repository could not be created on the server. The original message is in the details."),
                               QString::fromUtf8(result.standardError).trimmed());
        }
        m_createPage->changed();
    });
    m_createPage->changed();
}

void ConnectWizard::buildAddressPage()
{
    m_addressPage = new WizardPage(this);
    m_addressPage->setTitle(i18nc("@title", "Address of the Repository"));
    m_addressPage->setSubTitle(i18nc("@info", "Paste the address of the repository on the server. On GitHub and GitLab it is on the repository's page, under “Code”."));

    m_currentMessage = makeMessage(m_addressPage);
    m_address = new QLineEdit(m_addressPage);
    m_address->setClearButtonEnabled(true);
    m_addressMessage = makeMessage(m_addressPage);
    connect(m_address, &QLineEdit::textEdited, this, &ConnectWizard::validateAddress);

    auto *form = new QFormLayout;
    form->addRow(i18nc("@label:textbox", "Address:"), m_address);
    auto *layout = new QVBoxLayout(m_addressPage);
    layout->addWidget(m_currentMessage);
    layout->addLayout(form);
    layout->addWidget(m_addressMessage);
    layout->addStretch();

    m_addressPage->enter = [this] {
        switch (m_service) {
        case Service::GitHub:
            m_address->setPlaceholderText(m_useSsh ? QStringLiteral("git@github.com:…/%1.git").arg(m_folderName) : QStringLiteral("https://github.com/…/%1").arg(m_folderName));
            break;
        case Service::GitLab:
            m_address->setPlaceholderText(m_useSsh ? QStringLiteral("git@gitlab.com:…") : QStringLiteral("https://gitlab.com/…"));
            break;
        default:
            m_address->setPlaceholderText(QString());
            break;
        }
        validateAddress();
    };
    m_addressPage->complete = [this] {
        return m_ready && RemoteAddress::parse(m_address->text()).isValid();
    };
    m_addressPage->leave = [this] {
        if (m_mode == Mode::Connect && m_useSsh && !m_sshForm.isEmpty()) {
            // SSH was chosen, and git ignores the keys with an https:// address. The connection
            // test would not notice: reading a public repository asks for nothing.
            m_convertedAddress = m_sshForm;
            setAddress(m_sshForm);
        }
        return confirmAddressChange();
    };
    m_addressPage->next = [] {
        return int(TestPage);
    };
    setPage(AddressPage, m_addressPage);
}

void ConnectWizard::prefillAddress(const QString &address)
{
    // Never over an address the user typed.
    if (m_address->text().trimmed().isEmpty() || m_address->text() == m_lastPrefill) {
        m_address->setText(address);
        m_lastPrefill = address;
    }
}

void ConnectWizard::validateAddress()
{
    m_withoutCredentials.clear();
    m_sshForm.clear();
    const RemoteAddress address = RemoteAddress::parse(m_address->text());

    // The current server, masked (seção 7.2.3).
    if (!m_currentUrl.isEmpty()) {
        const RemoteAddress current = RemoteAddress::parse(m_currentUrl);
        const QString masked = maskCredentials(m_currentUrl);
        if (current.problem == RemoteAddress::Problem::Credentials) {
            FailureTexts::show(m_currentMessage,
                               KMessageWidget::Warning,
                               i18nc("@info address",
                                     "The current address of the server, %1, has a user name or token in it, saved in plain text in the repository's settings. "
                                     "Use the address without it: Git asks for the identification when needed.",
                                     masked));
            auto *use = new QAction(QIcon::fromTheme(QStringLiteral("edit-clear")), i18nc("@action:button", "Use the Address Without It"), m_currentMessage);
            const QString clean = current.withoutCredentials;
            connect(use, &QAction::triggered, this, [this, clean] {
                m_address->setText(clean);
                validateAddress();
            });
            m_currentMessage->addAction(use);
        } else if (m_mode == Mode::Connect) {
            FailureTexts::show(m_currentMessage,
                               KMessageWidget::Information,
                               i18nc("@info address", "This repository is already connected to %1. Continuing changes the address of the server.", masked));
        } else {
            QString text = i18nc("@info address", "Current address: %1", masked);
            const QString sshForm = current.kind == RemoteAddress::Kind::Https && m_hasSshKey ? current.sshForm() : QString();
            const bool offer = address.problem == RemoteAddress::Problem::Empty && !sshForm.isEmpty();
            if (offer) {
                m_sshForm = sshForm;
                text += QLatin1String("\n\n") + FailureTexts::sshFormHint(sshForm);
            }
            FailureTexts::show(m_currentMessage, KMessageWidget::Information, text);
            if (offer) {
                addSshFormAction(m_currentMessage);
            }
        }
    } else {
        m_currentMessage->hide();
    }

    if (address.problem == RemoteAddress::Problem::Empty) {
        m_addressMessage->hide();
    } else if (!address.isValid()) {
        FailureTexts::show(m_addressMessage, KMessageWidget::Warning, FailureTexts::forAddress(address));
        if (address.problem == RemoteAddress::Problem::Credentials) {
            m_withoutCredentials = address.withoutCredentials;
            auto *use = new QAction(QIcon::fromTheme(QStringLiteral("edit-clear")), i18nc("@action:button", "Use the Address Without It"), m_addressMessage);
            connect(use, &QAction::triggered, this, &ConnectWizard::useAddressWithoutCredential);
            m_addressMessage->addAction(use);
        }
    } else if ((m_mode == Mode::Connect ? m_useSsh : m_hasSshKey) && address.kind == RemoteAddress::Kind::Https && !address.sshForm().isEmpty()) {
        // Copied from the browser, but the connection is through SSH (seção 7.2.3). When only
        // changing the address, how to connect was not asked: it is an offer.
        m_sshForm = address.sshForm();
        FailureTexts::show(m_addressMessage,
                           KMessageWidget::Information,
                           m_mode == Mode::Connect
                               ? i18nc("@info address", "This is the address shown in the browser. To connect with your SSH key, its SSH form will be used: %1", m_sshForm)
                               : FailureTexts::sshFormHint(m_sshForm));
        addSshFormAction(m_addressMessage);
    } else {
        m_addressMessage->hide();
    }
    m_addressPage->changed();
}

void ConnectWizard::addSshFormAction(KMessageWidget *message)
{
    auto *use = new QAction(QIcon::fromTheme(QStringLiteral("network-connect")), i18nc("@action:button", "Use the SSH Form"), message);
    connect(use, &QAction::triggered, this, &ConnectWizard::useSshForm);
    message->addAction(use);
}

bool ConnectWizard::confirmAddressChange()
{
    const QString address = RemoteAddress::parse(m_address->text()).address;
    if (m_mode != Mode::Connect || m_currentUrl.isEmpty() || address == m_currentUrl) {
        return true;
    }
    const auto answer = KMessageBox::warningContinueCancel(this,
                                                           i18nc("@info addresses",
                                                                 "Change the address of the server from %1 to %2?",
                                                                 maskCredentials(m_currentUrl),
                                                                 maskCredentials(address)),
                                                           i18nc("@title:window", "Change the Server's Address"),
                                                           KGuiItem(i18nc("@action:button", "Change the Address"), QStringLiteral("network-connect")));
    return answer == KMessageBox::Continue;
}

void ConnectWizard::buildTestPage()
{
    m_testPage = new WizardPage(this);
    m_testPage->setTitle(i18nc("@title", "Test the Connection"));
    m_testPage->setSubTitle(i18nc("@info", "Br Waypoint contacts the server without changing anything, to check the address and the connection."));

    m_testIntro = makeText(QString(), m_testPage);
    m_fingerprints = makeText(QString(), m_testPage);
    m_fingerprints->setTextFormat(Qt::RichText);
    m_fingerprints->setOpenExternalLinks(true);
    m_testButton = new QPushButton(QIcon::fromTheme(QStringLiteral("network-connect")), i18nc("@action:button", "Test the Connection"), m_testPage);
    connect(m_testButton, &QPushButton::clicked, this, &ConnectWizard::runConnectionTest);
    m_testProgress = new QProgressBar(m_testPage);
    m_testProgress->setRange(0, 0);
    m_testProgress->hide();
    m_testMessage = makeMessage(m_testPage);

    auto *layout = new QVBoxLayout(m_testPage);
    layout->addWidget(m_testIntro);
    layout->addWidget(m_fingerprints);
    layout->addWidget(m_testButton, 0, Qt::AlignLeft);
    layout->addWidget(m_testProgress);
    layout->addWidget(m_testMessage);
    layout->addStretch();

    m_testPage->enter = [this] {
        enterTestPage();
    };
    m_testPage->complete = [this] {
        return m_testState == TestState::Empty || m_testState == TestState::HasContent || m_testState == TestState::Skipped;
    };
    m_testPage->next = [] {
        return int(SavePage);
    };
    setPage(TestPage, m_testPage);
}

void ConnectWizard::enterTestPage()
{
    const RemoteAddress address = RemoteAddress::parse(m_address->text());
    if (address.address != m_testedAddress) {
        m_testState = TestState::NotRun;
        m_testMessage->hide();
    }
    const bool ssh = address.kind == RemoteAddress::Kind::Ssh || address.kind == RemoteAddress::Kind::ScpLike;
    if (ssh) {
        QString text = i18nc("@info",
                             "On the first connection to a server, a window asks to confirm the server's fingerprint. "
                             "If your key has a passphrase, it is asked too; check “remember” to keep it in the KDE wallet.");
        if (address.address == m_convertedAddress) {
            text.prepend(i18nc("@info address", "The address was changed to its SSH form, to use your key: %1", address.address) + QLatin1String("\n\n"));
        }
        m_testIntro->setText(text);
    } else if (address.kind == RemoteAddress::Kind::Https) {
        m_testIntro->setText(i18nc("@info",
                                   "If the server asks who you are, a window asks for the user name and the password: "
                                   "for GitHub and GitLab, paste the token as the password and check “remember”."));
    } else {
        m_testIntro->setText(i18nc("@info", "The repository is a folder on this computer: no identification is needed."));
    }
    const QString pageUrl = ssh && !address.service.isEmpty() ? SshKeys::fingerprintsPage(address.service) : QString();
    m_fingerprints->setVisible(!pageUrl.isEmpty());
    if (!pageUrl.isEmpty()) {
        m_fingerprints->setText(i18nc("@info link to the service's page",
                                      "Compare the fingerprint with the <a href=\"%1\">official list of the service</a> before answering “yes”.",
                                      pageUrl.toHtmlEscaped()));
    }

    // GitLab creating the project on the first send: there is nothing to test yet.
    const bool skip = m_service == Service::GitLab && m_mode == Mode::Connect && !m_gitLabExists->isChecked() && address.service == QLatin1String("gitlab");
    m_testButton->setVisible(!skip);
    if (skip) {
        m_testState = TestState::Skipped;
        m_testedAddress = address.address;
        FailureTexts::show(m_testMessage,
                           KMessageWidget::Information,
                           i18nc("@info", "GitLab creates the project on the first send, so there is nothing to test yet."));
    }
    m_testPage->changed();
}

void ConnectWizard::runConnectionTest()
{
    const RemoteAddress address = RemoteAddress::parse(m_address->text());
    if (m_job || !address.isValid() || !m_runner) {
        return;
    }
    m_testState = TestState::Running;
    m_testedAddress = address.address;
    m_testMessage->hide();
    m_testButton->setEnabled(false);
    m_testProgress->show();
    m_job = m_runner->run(m_root, RemoteOperations::connectionTest(address.address));
    connect(m_job, &GitJob::finished, this, &ConnectWizard::testFinished);
    m_testPage->changed();
}

void ConnectWizard::testFinished(GitJob *job)
{
    m_job.clear();
    m_testButton->setEnabled(true);
    m_testProgress->hide();
    if (job->succeeded()) {
        const bool content = RemoteOperations::serverHasContent(job->lastResult());
        m_testState = content ? TestState::HasContent : TestState::Empty;
        QString text = content ? i18nc("@info",
                                       "Connected. The repository on the server already has commits (it was created with a README, for example). "
                                       "On the first send, Br Waypoint first receives them and joins them with yours.")
                               : i18nc("@info", "Connected. The repository on the server is empty, ready for the first send.");
        if (RemoteAddress::parse(m_testedAddress).kind == RemoteAddress::Kind::Https) {
            text += QLatin1String("\n\n")
                + i18nc("@info", "This test only reads. If no window asked who you are, the repository is public, and the user name and the token will be asked for on the first send.");
        }
        FailureTexts::show(m_testMessage, content ? KMessageWidget::Warning : KMessageWidget::Positive, text);
    } else if (job->isCanceled()) {
        m_testState = TestState::NotRun;
        m_testMessage->hide();
    } else {
        m_testState = TestState::Failed;
        GitResult result = job->lastResult();
        result.ok = false;
        const GitFailure failure = classifyFailure(result);
        QString text = FailureTexts::forFailure(failure);
        if (failure == GitFailure::AuthenticationFailed && RemoteAddress::parse(m_testedAddress).kind == RemoteAddress::Kind::Https) {
            text += QLatin1Char(' ') + i18nc("@info", "If you connect with a token, it may have expired: create another one.");
        }
        text += QLatin1Char(' ') + i18nc("@info", "Nothing was saved. Go back to check the address or the connection.");
        FailureTexts::show(m_testMessage, KMessageWidget::Error, text, maskCredentials(QString::fromUtf8(result.standardError).trimmed()));
    }
    m_testPage->changed();
}

void ConnectWizard::buildSavePage()
{
    m_savePage = new WizardPage(this);
    m_savePage->setTitle(i18nc("@title", "Save the Server"));
    m_saveMessage = makeMessage(m_savePage);
    m_sendNow = new QCheckBox(m_savePage);
    m_sendNow->setChecked(true);
    m_sendNow->hide();

    auto *layout = new QVBoxLayout(m_savePage);
    layout->addWidget(m_saveMessage);
    layout->addWidget(m_sendNow);
    layout->addStretch();

    m_savePage->setFinalPage(true);
    m_savePage->enter = [this] {
        save();
    };
    m_savePage->complete = [this] {
        return m_saved;
    };
    m_savePage->next = [] {
        return -1;
    };
    setPage(SavePage, m_savePage);
}

void ConnectWizard::save()
{
    const QString address = RemoteAddress::parse(m_address->text()).address;
    m_sendNow->hide();
    if (address == m_currentUrl) {
        m_saved = true;
        FailureTexts::show(m_saveMessage, KMessageWidget::Information, i18nc("@info", "The address of the server did not change."));
        m_savePage->changed();
        return;
    }
    m_saved = false;
    const QString remote = QStringLiteral("origin");
    const GitCommand command = m_currentUrl.isEmpty() ? RemoteOperations::add(remote, address) : RemoteOperations::setUrl(remote, address);
    m_job = m_runner->run(m_root, command);
    connect(m_job, &GitJob::finished, this, [this, address](GitJob *job) {
        m_job.clear();
        if (job->wasDeclined()) {
            FailureTexts::show(m_saveMessage, KMessageWidget::Information, i18nc("@info", "Nothing was saved."));
            m_savePage->changed();
            return;
        }
        if (!job->succeeded()) {
            FailureTexts::show(m_saveMessage,
                               KMessageWidget::Error,
                               i18nc("@info", "The server could not be saved. The original message is in the details."),
                               maskCredentials(QString::fromUtf8(job->lastResult().standardError).trimmed()));
            m_savePage->changed();
            return;
        }
        m_currentUrl = address;
        m_saved = true;
        Q_EMIT repositoryChanged();
        FailureTexts::show(m_saveMessage, KMessageWidget::Positive, i18nc("@info address", "Server saved: %1", maskCredentials(address)));
        if (m_mode == Mode::Connect) {
            // Passo 7: the first send.
            if (m_hasCommits) {
                m_sendNow->setText(m_testState == TestState::HasContent ? i18nc("@option:check", "Send the commits now (the server's commits are received first)")
                                                                        : i18nc("@option:check", "Send the commits to the server now"));
            } else {
                m_sendNow->setText(i18nc("@option:check", "Record the files and send them now"));
            }
            m_sendNow->show();
        }
        m_savePage->changed();
    });
}

void ConnectWizard::done(int result)
{
    if (m_job) {
        m_job->cancel();
    }
    if (m_process) {
        m_process->cancel();
    }
    if (result == QDialog::Accepted && m_saved && !m_sendNow->isHidden() && m_sendNow->isChecked()) {
        Q_EMIT sendRequested();
    }
    QWizard::done(result);
}

// ------------------------------------------------------------------ state

void ConnectWizard::loadCurrentState()
{
    const GitCommand url = RemoteOperations::getUrl(QStringLiteral("origin")).accepting({0, 2});
    const GitCommand head = GitCommand::automatic({QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("-q"), QStringLiteral("HEAD")}).accepting({0, 1});
    GitJob *job = m_runner->run(m_root, {url, head});
    connect(job, &GitJob::finished, this, [this](GitJob *finished) {
        const QList<GitResult> results = finished->results();
        m_currentUrl = results.value(0).exitCode == 0 ? QString::fromUtf8(results.value(0).standardOutput).trimmed() : QString();
        m_hasCommits = results.size() > 1 && results.at(1).exitCode == 0;
        m_ready = true;
        if (m_mode == Mode::ChangeAddress && !m_currentUrl.isEmpty()) {
            const RemoteAddress current = RemoteAddress::parse(m_currentUrl);
            m_useSsh = current.kind != RemoteAddress::Kind::Https;
            m_service = current.service == QLatin1String("github") ? Service::GitHub
                : current.service == QLatin1String("gitlab")        ? Service::GitLab
                                                                    : Service::HaveAddress;
        }
        if (currentId() == AddressPage) {
            validateAddress();
        }
    });
}

bool ConnectWizard::isReady() const
{
    return m_ready;
}

ConnectWizard::Service ConnectWizard::service() const
{
    return m_service;
}

void ConnectWizard::setService(Service service)
{
    switch (service) {
    case Service::GitHub:
        m_gitHub->setChecked(true);
        break;
    case Service::GitLab:
        m_gitLab->setChecked(true);
        break;
    case Service::OwnServer:
        m_ownServer->setChecked(true);
        break;
    case Service::HaveAddress:
        m_haveAddress->setChecked(true);
        break;
    }
}

void ConnectWizard::setUseSsh(bool useSsh)
{
    (useSsh ? m_ssh : m_https)->setChecked(true);
}

QString ConnectWizard::address() const
{
    return m_address->text().trimmed();
}

void ConnectWizard::setAddress(const QString &address)
{
    m_address->setText(address);
    validateAddress();
}

QString ConnectWizard::currentServerAddress() const
{
    return maskCredentials(m_currentUrl);
}

QString ConnectWizard::addressMessage() const
{
    return m_addressMessage->isHidden() ? QString() : m_addressMessage->text();
}

bool ConnectWizard::isSshFormOffered() const
{
    return !m_sshForm.isEmpty() && !(m_addressMessage->isHidden() && m_currentMessage->isHidden());
}

void ConnectWizard::useSshForm()
{
    if (!m_sshForm.isEmpty()) {
        setAddress(m_sshForm);
    }
}

void ConnectWizard::useAddressWithoutCredential()
{
    if (!m_withoutCredentials.isEmpty()) {
        setAddress(m_withoutCredentials);
    }
}

void ConnectWizard::setOwnServer(const QString &host, const QString &path)
{
    m_host->setText(host);
    m_path->setText(path);
    m_serverCreated = false;
    m_createPage->changed();
}

void ConnectWizard::setGitLabNamespace(const QString &name)
{
    m_gitLabNamespace->setText(name);
}

void ConnectWizard::setGitLabProjectExists(bool exists)
{
    m_gitLabExists->setChecked(exists);
}

ConnectWizard::TestState ConnectWizard::testState() const
{
    return m_testState;
}

QString ConnectWizard::testMessage() const
{
    return m_testMessage->isHidden() ? QString() : m_testMessage->text();
}

bool ConnectWizard::isSaved() const
{
    return m_saved;
}

QString ConnectWizard::saveMessage() const
{
    return m_saveMessage->isHidden() ? QString() : m_saveMessage->text();
}

bool ConnectWizard::sendAfterwards() const
{
    return !m_sendNow->isHidden() && m_sendNow->isChecked();
}

QString ConnectWizard::gitHubPageUrl() const
{
    return ServicePages::gitHubNewRepository(m_folderName);
}

SshKeysWidget *ConnectWizard::keysWidget() const
{
    return m_keys;
}

} // namespace Waypoint

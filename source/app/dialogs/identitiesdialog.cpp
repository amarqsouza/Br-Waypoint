#include "identitiesdialog.h"

#include "auth/sshkeys.h"
#include "dialogs/failuretexts.h"
#include "dialogs/sshkeyswidget.h"
#include "operations/repositorysetup.h"
#include "runner/externalprocess.h"
#include "runner/gitrunner.h"

#include <KLocalizedString>
#include <KMessageWidget>

#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace Waypoint
{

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

QString displayPath(const QString &path)
{
    const QString home = QDir::homePath();
    return path.startsWith(home + QLatin1Char('/')) ? QStringLiteral("~") + path.mid(home.size()) : path;
}
} // namespace

IdentitiesDialog::IdentitiesDialog(GitRunner *runner, QWidget *parent)
    : QDialog(parent)
    , m_runner(runner)
{
    setWindowTitle(i18nc("@title:window", "Identities and Connection"));
    m_tabs = new QTabWidget(this);

    // ---- Identity (seção 8.1)
    auto *identityPage = new QWidget(m_tabs);
    m_identityMessage = makeMessage(identityPage);
    auto *globalBox = new QGroupBox(i18nc("@title:group", "Your name and e-mail"), identityPage);
    m_name = new QLineEdit(globalBox);
    m_email = new QLineEdit(globalBox);
    m_saveButton = new QPushButton(QIcon::fromTheme(QStringLiteral("document-save")), i18nc("@action:button", "Save"), globalBox);
    connect(m_saveButton, &QPushButton::clicked, this, &IdentitiesDialog::saveGlobal);
    auto *globalForm = new QFormLayout;
    globalForm->addRow(i18nc("@label:textbox", "Name:"), m_name);
    globalForm->addRow(i18nc("@label:textbox", "E-mail:"), m_email);
    auto *globalLayout = new QVBoxLayout(globalBox);
    globalLayout->addWidget(makeText(i18nc("@info",
                                           "They go into every commit, and the server shows them. On GitHub, use the e-mail of your account, "
                                           "or the private address GitHub offers, so the commits are linked to you."),
                                     globalBox));
    globalLayout->addLayout(globalForm);
    globalLayout->addWidget(m_saveButton, 0, Qt::AlignRight);

    auto *foldersBox = new QGroupBox(i18nc("@title:group", "Another identity for some folders"), identityPage);
    m_folderList = new QTreeWidget(foldersBox);
    m_folderList->setHeaderLabels({i18nc("@title:column", "Folder"), i18nc("@title:column", "Name"), i18nc("@title:column", "E-mail")});
    m_folderList->setRootIsDecorated(false);
    m_folderList->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    auto *addButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), i18nc("@action:button", "Add…"), foldersBox);
    m_removeButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-remove")), i18nc("@action:button", "Remove"), foldersBox);
    m_removeButton->setEnabled(false);
    connect(addButton, &QPushButton::clicked, this, &IdentitiesDialog::addFolderIdentity);
    connect(m_removeButton, &QPushButton::clicked, this, [this] {
        const QList<QTreeWidgetItem *> items = m_folderList->selectedItems();
        if (!items.isEmpty()) {
            removeFolderIdentity(items.constFirst()->data(0, Qt::UserRole).toString());
        }
    });
    connect(m_folderList, &QTreeWidget::itemSelectionChanged, this, [this] {
        m_removeButton->setEnabled(!m_folderList->selectedItems().isEmpty());
    });
    auto *folderButtons = new QHBoxLayout;
    folderButtons->addWidget(addButton);
    folderButtons->addWidget(m_removeButton);
    folderButtons->addStretch();
    auto *foldersLayout = new QVBoxLayout(foldersBox);
    foldersLayout->addWidget(makeText(i18nc("@info",
                                            "For work and personal projects with different e-mails: repositories inside the folder use its identity. "
                                            "It is saved by Git itself, in ~/.gitconfig."),
                                      foldersBox));
    foldersLayout->addWidget(m_folderList, 1);
    foldersLayout->addLayout(folderButtons);

    auto *identityLayout = new QVBoxLayout(identityPage);
    identityLayout->addWidget(m_identityMessage);
    identityLayout->addWidget(globalBox);
    identityLayout->addWidget(foldersBox, 1);
    m_tabs->addTab(identityPage, QIcon::fromTheme(QStringLiteral("user-identity")), i18nc("@title:tab", "Identity"));

    // ---- SSH keys (seção 8.2)
    auto *keysPage = new QWidget(m_tabs);
    m_service = new QComboBox(keysPage);
    m_service->addItem(QStringLiteral("GitHub"), QStringLiteral("github"));
    m_service->addItem(QStringLiteral("GitLab"), QStringLiteral("gitlab"));
    m_keys = new SshKeysWidget(keysPage);
    m_keysMessage = makeMessage(keysPage);
    m_testButton = new QPushButton(QIcon::fromTheme(QStringLiteral("network-connect")), i18nc("@action:button", "Test the Connection"), keysPage);
    connect(m_testButton, &QPushButton::clicked, this, &IdentitiesDialog::testSsh);
    connect(m_service, &QComboBox::currentIndexChanged, this, [this] {
        m_keys->setService(m_service->currentData().toString());
        m_keysMessage->hide();
    });
    auto *serviceRow = new QHBoxLayout;
    serviceRow->addWidget(new QLabel(i18nc("@label:listbox", "Service:"), keysPage));
    serviceRow->addWidget(m_service);
    serviceRow->addWidget(m_testButton);
    serviceRow->addStretch();
    auto *keysLayout = new QVBoxLayout(keysPage);
    keysLayout->addLayout(serviceRow);
    keysLayout->addWidget(m_keysMessage);
    keysLayout->addWidget(m_keys, 1);
    m_tabs->addTab(keysPage, QIcon::fromTheme(QStringLiteral("dialog-password")), i18nc("@title:tab", "SSH Keys"));

    // ---- HTTPS (seção 8.2)
    auto *httpsPage = new QWidget(m_tabs);
    auto *gitHubToken = new QPushButton(QIcon::fromTheme(QStringLiteral("internet-services")), i18nc("@action:button", "Open GitHub's Token Page"), httpsPage);
    auto *gitLabToken = new QPushButton(QIcon::fromTheme(QStringLiteral("internet-services")), i18nc("@action:button", "Open GitLab's Token Page"), httpsPage);
    connect(gitHubToken, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(ServicePages::tokenPage(QStringLiteral("github"))));
    });
    connect(gitLabToken, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(ServicePages::tokenPage(QStringLiteral("gitlab"))));
    });
    auto *httpsLayout = new QVBoxLayout(httpsPage);
    httpsLayout->addWidget(makeText(i18nc("@info",
                                          "With an https:// address, GitHub and GitLab ask for a token instead of the account's password. "
                                          "When Git asks, type your user name and paste the token in the password field; check “remember” to keep it "
                                          "in the KDE wallet. Br Waypoint never sees the token."),
                                    httpsPage));
    httpsLayout->addWidget(makeText(i18nc("@info",
                                          "On GitHub, create a fine-grained token with access only to the repositories you need, the permission "
                                          "“Contents: Read and write” and an expiration date. When it expires, sending fails: create another one."),
                                    httpsPage));
    httpsLayout->addWidget(gitHubToken, 0, Qt::AlignLeft);
    httpsLayout->addWidget(makeText(i18nc("@info", "On GitLab, create a personal access token with the scope “write_repository”."), httpsPage));
    httpsLayout->addWidget(gitLabToken, 0, Qt::AlignLeft);
    httpsLayout->addStretch();
    m_tabs->addTab(httpsPage, QIcon::fromTheme(QStringLiteral("internet-services")), i18nc("@title:tab", "HTTPS"));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_tabs, 1);
    layout->addWidget(buttons);
    resize(680, 560);

    load();
}

void IdentitiesDialog::showTab(Tab tab)
{
    m_tabs->setCurrentIndex(tab);
}

bool IdentitiesDialog::isLoading() const
{
    return m_loading > 0;
}

void IdentitiesDialog::load()
{
    ++m_loading;
    GitJob *job = m_runner->run(QString(), {Identities::readGlobal(), Identities::listFolderIdentities()});
    connect(job, &GitJob::finished, this, [this](GitJob *finished) {
        const QList<GitResult> results = finished->results();
        const Identity global = Identities::parseIdentity(results.value(0));
        if (!m_name->isModified()) {
            m_name->setText(global.name);
        }
        if (!m_email->isModified()) {
            m_email->setText(global.email);
        }
        loadFolderFiles(results.size() > 1 ? Identities::parseFolderIdentities(results.at(1)) : QList<FolderIdentity>());
    });
}

void IdentitiesDialog::loadFolderFiles(const QList<FolderIdentity> &entries)
{
    if (entries.isEmpty()) {
        m_folders.clear();
        showFolderIdentities();
        --m_loading;
        Q_EMIT loaded();
        return;
    }
    QList<GitCommand> reads;
    for (const FolderIdentity &entry : entries) {
        reads << Identities::readFile(entry.file);
    }
    GitJob *job = m_runner->run(QString(), reads);
    connect(job, &GitJob::finished, this, [this, entries](GitJob *finished) {
        const QList<GitResult> results = finished->results();
        m_folders = entries;
        for (qsizetype i = 0; i < m_folders.size(); ++i) {
            m_folders[i].identity = Identities::parseIdentity(results.value(i));
        }
        showFolderIdentities();
        --m_loading;
        Q_EMIT loaded();
    });
}

void IdentitiesDialog::showFolderIdentities()
{
    m_folderList->clear();
    for (const FolderIdentity &entry : std::as_const(m_folders)) {
        auto *item = new QTreeWidgetItem(m_folderList, {displayPath(entry.folder), entry.identity.name, entry.identity.email});
        item->setData(0, Qt::UserRole, entry.folder);
        item->setToolTip(0, i18nc("@info:tooltip file path", "Saved in %1", entry.file));
    }
    m_removeButton->setEnabled(false);
}

void IdentitiesDialog::saveGlobal()
{
    const Identity identity{m_name->text().trimmed(), m_email->text().trimmed()};
    if (!IdentityOperation::isValidName(identity.name) || !IdentityOperation::isValidEmail(identity.email)) {
        FailureTexts::show(m_identityMessage, KMessageWidget::Warning, i18nc("@info", "Type your name and a valid e-mail."));
        return;
    }
    GitJob *job = m_runner->run(QString(), Identities::writeGlobal(identity));
    connect(job, &GitJob::finished, this, [this](GitJob *finished) {
        if (finished->wasDeclined()) {
            m_identityMessage->hide();
            return;
        }
        if (finished->succeeded()) {
            m_name->setModified(false);
            m_email->setModified(false);
            FailureTexts::show(m_identityMessage, KMessageWidget::Positive, i18nc("@info", "Name and e-mail saved."));
            Q_EMIT saved();
        } else {
            FailureTexts::show(m_identityMessage,
                               KMessageWidget::Error,
                               i18nc("@info", "Could not save. The original message is in the details."),
                               QString::fromUtf8(finished->lastResult().standardError));
        }
    });
}

QList<FolderIdentity> IdentitiesDialog::folderIdentities() const
{
    return m_folders;
}

void IdentitiesDialog::addFolderIdentity()
{
    QDialog editor(this);
    editor.setWindowTitle(i18nc("@title:window", "Identity for a Folder"));
    auto *folder = new QLineEdit(&editor);
    auto *browse = new QPushButton(QIcon::fromTheme(QStringLiteral("document-open-folder")), QString(), &editor);
    browse->setToolTip(i18nc("@info:tooltip", "Choose the folder"));
    connect(browse, &QPushButton::clicked, &editor, [&editor, folder] {
        const QString chosen = QFileDialog::getExistingDirectory(&editor, i18nc("@title:window", "Choose the Folder"), folder->text());
        if (!chosen.isEmpty()) {
            folder->setText(chosen);
        }
    });
    auto *name = new QLineEdit(m_name->text(), &editor);
    auto *email = new QLineEdit(&editor);
    auto *folderRow = new QHBoxLayout;
    folderRow->addWidget(folder, 1);
    folderRow->addWidget(browse);
    auto *form = new QFormLayout;
    form->addRow(i18nc("@label:textbox", "Folder:"), folderRow);
    form->addRow(i18nc("@label:textbox", "Name:"), name);
    form->addRow(i18nc("@label:textbox", "E-mail:"), email);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &editor);
    buttons->button(QDialogButtonBox::Ok)->setText(i18nc("@action:button", "Save"));
    connect(buttons, &QDialogButtonBox::accepted, &editor, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &editor, &QDialog::reject);
    const auto check = [&] {
        buttons->button(QDialogButtonBox::Ok)->setEnabled(QDir(folder->text()).isAbsolute() && QFileInfo(folder->text()).isDir()
                                                          && IdentityOperation::isValidName(name->text().trimmed())
                                                          && IdentityOperation::isValidEmail(email->text().trimmed()));
    };
    for (QLineEdit *edit : {folder, name, email}) {
        connect(edit, &QLineEdit::textChanged, &editor, check);
    }
    check();
    auto *layout = new QVBoxLayout(&editor);
    layout->addLayout(form);
    layout->addWidget(buttons);
    editor.resize(520, editor.sizeHint().height());
    if (editor.exec() != QDialog::Accepted) {
        return;
    }
    saveFolderIdentity(QDir::cleanPath(folder->text()), Identity{name->text().trimmed(), email->text().trimmed()});
}

void IdentitiesDialog::saveFolderIdentity(const QString &folder, const Identity &identity)
{
    FolderIdentity entry;
    entry.folder = QDir::cleanPath(folder);
    entry.identity = identity;
    // The same file again when the folder already has one.
    for (const FolderIdentity &existing : std::as_const(m_folders)) {
        if (existing.folder == entry.folder) {
            entry.file = existing.file;
        }
    }
    if (entry.file.isEmpty()) {
        entry.file = Identities::suggestedFile(entry.folder, QDir::homePath());
    }
    if (!Identities::prepareFile(entry.file)) {
        FailureTexts::show(m_identityMessage, KMessageWidget::Error, i18nc("@info folder path", "Could not create the folder %1.", QFileInfo(entry.file).absolutePath()));
        return;
    }
    ++m_loading;
    GitJob *job = m_runner->run(QString(), Identities::writeFolderIdentity(entry));
    connect(job, &GitJob::finished, this, [this, entry](GitJob *finished) {
        --m_loading;
        if (finished->wasDeclined()) {
            m_identityMessage->hide();
        } else if (finished->succeeded()) {
            FailureTexts::show(m_identityMessage,
                               KMessageWidget::Positive,
                               i18nc("@info folder path", "Repositories inside %1 now use this identity.", displayPath(entry.folder)));
            Q_EMIT saved();
        } else {
            FailureTexts::show(m_identityMessage,
                               KMessageWidget::Error,
                               i18nc("@info", "Could not save. The original message is in the details."),
                               QString::fromUtf8(finished->lastResult().standardError));
        }
        load();
    });
}

void IdentitiesDialog::removeFolderIdentity(const QString &folder)
{
    QString file;
    for (const FolderIdentity &existing : std::as_const(m_folders)) {
        if (existing.folder == folder) {
            file = existing.file;
        }
    }
    ++m_loading;
    GitJob *job = m_runner->run(QString(), Identities::removeFolderIdentity(folder));
    connect(job, &GitJob::finished, this, [this, file](GitJob *finished) {
        --m_loading;
        if (finished->wasDeclined()) {
            m_identityMessage->hide();
        } else if (finished->succeeded()) {
            // P8: the identity file itself stays where it is.
            FailureTexts::show(m_identityMessage,
                               KMessageWidget::Positive,
                               i18nc("@info file path", "Removed. The file %1 was kept.", displayPath(file)));
            Q_EMIT saved();
        } else {
            FailureTexts::show(m_identityMessage,
                               KMessageWidget::Error,
                               i18nc("@info", "Could not remove. The original message is in the details."),
                               QString::fromUtf8(finished->lastResult().standardError));
        }
        load();
    });
}

void IdentitiesDialog::testSsh()
{
    const QString service = m_service->currentData().toString();
    m_testButton->setEnabled(false);
    // The first connection asks to confirm the server's fingerprint (ksshaskpass).
    FailureTexts::show(m_keysMessage,
                       KMessageWidget::Information,
                       i18nc("@info",
                             "Connecting… On the first connection, a window asks to confirm the server's fingerprint; "
                             "compare it with the service's official list before answering “yes”."));
    ExternalProcess *process = ExternalProcess::start(QStringLiteral("ssh"), SshKeys::testArguments(service), this);
    connect(process, &ExternalProcess::finished, this, [this, service](const GitResult &result) {
        m_testButton->setEnabled(true);
        const QString name = service == QLatin1String("gitlab") ? QStringLiteral("GitLab") : QStringLiteral("GitHub");
        if (result.canceled) {
            m_keysMessage->hide();
            return;
        }
        if (!result.started) {
            FailureTexts::show(m_keysMessage, KMessageWidget::Error, i18nc("@info", "The program ssh is not installed. Install the package “openssh-client”."));
            return;
        }
        const SshTestResult test = SshKeys::parseTest(result);
        const QString details = QString::fromUtf8(result.standardError).trimmed();
        switch (test.outcome) {
        case SshTestResult::Outcome::Authenticated:
            FailureTexts::show(m_keysMessage, KMessageWidget::Positive, i18nc("@info service, user", "%1 recognizes your key: you are %2.", name, test.user));
            break;
        case SshTestResult::Outcome::KeyRefused:
            FailureTexts::show(m_keysMessage,
                               KMessageWidget::Warning,
                               i18nc("@info service", "%1 did not accept any of your keys. Copy the public key and paste it on the service's keys page.", name),
                               details);
            break;
        case SshTestResult::Outcome::Failed:
            FailureTexts::show(m_keysMessage,
                               KMessageWidget::Error,
                               i18nc("@info service", "Could not connect to %1. The original message is in the details.", name),
                               details);
            break;
        }
    });
}

QLineEdit *IdentitiesDialog::nameEdit() const
{
    return m_name;
}

QLineEdit *IdentitiesDialog::emailEdit() const
{
    return m_email;
}

QString IdentitiesDialog::identityMessage() const
{
    return m_identityMessage->isHidden() ? QString() : m_identityMessage->text();
}

QString IdentitiesDialog::keysMessage() const
{
    return m_keysMessage->isHidden() ? QString() : m_keysMessage->text();
}

SshKeysWidget *IdentitiesDialog::keysWidget() const
{
    return m_keys;
}

} // namespace Waypoint

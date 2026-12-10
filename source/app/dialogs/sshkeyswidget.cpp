#include "sshkeyswidget.h"

#include "dialogs/failuretexts.h"
#include "runner/externalprocess.h"

#include <KLocalizedString>
#include <KMessageWidget>
#include <KNewPasswordDialog>

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QInputDialog>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace Waypoint
{

SshKeysWidget::SshKeysWidget(QWidget *parent)
    : QWidget(parent)
    , m_directory(SshKeys::directory(QDir::homePath()))
{
    auto *intro = new QLabel(i18nc("@info",
                                   "SSH is the recommended way to connect: a key on this computer, its public part pasted once on the service. "
                                   "The passphrase stays with the KDE wallet, never with Br Waypoint."),
                             this);
    intro->setWordWrap(true);

    m_message = new KMessageWidget(this);
    m_message->setWordWrap(true);
    m_message->setCloseButtonVisible(false);
    m_message->hide();

    m_list = new QTreeWidget(this);
    m_list->setColumnCount(2);
    m_list->setHeaderLabels({i18nc("@title:column", "Key"), i18nc("@title:column", "Situation")});
    m_list->setRootIsDecorated(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_list->header()->setStretchLastSection(false);
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &SshKeysWidget::updateButtons);

    m_copyButton = new QPushButton(QIcon::fromTheme(QStringLiteral("edit-copy")), i18nc("@action:button", "Copy Public Key"), this);
    m_pageButton = new QPushButton(QIcon::fromTheme(QStringLiteral("internet-services")), i18nc("@action:button", "Open the Service's Keys Page"), this);
    m_generateButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), i18nc("@action:button", "Generate New Key…"), this);
    m_recreateButton = new QPushButton(QIcon::fromTheme(QStringLiteral("document-new")), i18nc("@action:button", "Recreate Public Key"), this);
    m_fixButton = new QPushButton(QIcon::fromTheme(QStringLiteral("security-high")), i18nc("@action:button", "Fix Permissions"), this);
    connect(m_copyButton, &QPushButton::clicked, this, &SshKeysWidget::copyPublicKey);
    connect(m_pageButton, &QPushButton::clicked, this, &SshKeysWidget::openKeysPage);
    connect(m_generateButton, &QPushButton::clicked, this, &SshKeysWidget::askAndGenerate);
    connect(m_recreateButton, &QPushButton::clicked, this, &SshKeysWidget::recreatePublicKey);
    connect(m_fixButton, &QPushButton::clicked, this, &SshKeysWidget::fixPermissions);

    auto *firstRow = new QHBoxLayout;
    firstRow->addWidget(m_copyButton);
    firstRow->addWidget(m_pageButton);
    firstRow->addStretch();
    auto *secondRow = new QHBoxLayout;
    secondRow->addWidget(m_generateButton);
    secondRow->addWidget(m_recreateButton);
    secondRow->addWidget(m_fixButton);
    secondRow->addStretch();

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(intro);
    layout->addWidget(m_message);
    layout->addWidget(m_list, 1);
    layout->addLayout(firstRow);
    layout->addLayout(secondRow);

    connect(this, &SshKeysWidget::message, this, [this](int type, const QString &text) {
        FailureTexts::show(m_message, type, text);
    });
    reload();
}

void SshKeysWidget::setService(const QString &service)
{
    m_service = service.isEmpty() ? QStringLiteral("github") : service;
    m_pageButton->setText(m_service == QLatin1String("gitlab") ? i18nc("@action:button", "Open GitLab's Keys Page")
                                                               : i18nc("@action:button", "Open GitHub's Keys Page"));
}

void SshKeysWidget::reload()
{
    const QString previous = selectedKey() ? selectedKey()->privatePath : QString();
    m_keys = SshKeys::find(m_directory);
    m_list->clear();
    for (const SshKey &key : std::as_const(m_keys)) {
        const QString name = QFileInfo(key.privatePath.isEmpty() ? key.publicPath : key.privatePath).fileName();
        QString situation;
        if (key.permissionsTooOpen) {
            situation = i18nc("@item key situation", "Other users can read it: fix the permissions");
        } else if (!key.hasPublicKey()) {
            situation = i18nc("@item key situation", "Public key missing");
        } else if (key.privatePath.isEmpty()) {
            situation = i18nc("@item key situation", "Public key only");
        } else {
            situation = i18nc("@item key situation", "Ready");
        }
        auto *item = new QTreeWidgetItem(m_list, {name, situation});
        item->setToolTip(0, key.hasPublicKey() ? key.publicKey : key.privatePath);
        if (key.privatePath == previous) {
            item->setSelected(true);
        }
    }
    if (m_list->selectedItems().isEmpty() && m_list->topLevelItemCount() > 0) {
        m_list->topLevelItem(0)->setSelected(true);
    }
    if (m_keys.isEmpty()) {
        FailureTexts::show(m_message, KMessageWidget::Information, i18nc("@info", "There is no SSH key on this computer yet. Generate one."));
    }
    updateButtons();
}

QList<SshKey> SshKeysWidget::keys() const
{
    return m_keys;
}

const SshKey *SshKeysWidget::selectedKey() const
{
    const QList<QTreeWidgetItem *> items = m_list->selectedItems();
    if (items.isEmpty()) {
        return nullptr;
    }
    const int row = m_list->indexOfTopLevelItem(items.constFirst());
    return row >= 0 && row < m_keys.size() ? &m_keys.at(row) : nullptr;
}

void SshKeysWidget::selectKey(const QString &privatePath)
{
    for (int row = 0; row < m_keys.size(); ++row) {
        m_list->topLevelItem(row)->setSelected(m_keys.at(row).privatePath == privatePath);
    }
}

QString SshKeysWidget::selectedPublicKey() const
{
    const SshKey *key = selectedKey();
    return key ? key->publicKey : QString();
}

void SshKeysWidget::updateButtons()
{
    const SshKey *key = selectedKey();
    m_copyButton->setEnabled(key && key->hasPublicKey());
    m_recreateButton->setEnabled(key && !key->hasPublicKey() && !key->privatePath.isEmpty());
    m_fixButton->setEnabled((key && key->permissionsTooOpen) || SshKeys::directoryTooOpen(m_directory));
}

void SshKeysWidget::copyPublicKey()
{
    const QString publicKey = selectedPublicKey();
    if (publicKey.isEmpty()) {
        return;
    }
    QApplication::clipboard()->setText(publicKey);
    Q_EMIT message(KMessageWidget::Positive, i18nc("@info", "Public key copied. Paste it on the service's keys page."));
}

void SshKeysWidget::openKeysPage()
{
    QDesktopServices::openUrl(QUrl(SshKeys::keysPage(m_service)));
}

void SshKeysWidget::askAndGenerate()
{
    // The e-mail goes in the key's comment, so the service shows whose key it is.
    bool ok = false;
    const QString comment = QInputDialog::getText(this,
                                                  i18nc("@title:window", "New SSH Key"),
                                                  i18nc("@label:textbox", "Your e-mail, to name the key:"),
                                                  QLineEdit::Normal,
                                                  QString(),
                                                  &ok);
    if (!ok) {
        return;
    }
    // P3 exception (seção 16, item 13): the passphrase is asked in a KDE dialog
    // and handed to ssh-keygen through a pseudo-terminal, never stored.
    auto *dialog = new KNewPasswordDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(i18nc("@title:window", "Passphrase of the New Key"));
    dialog->setPrompt(i18nc("@info",
                            "Choose a passphrase to protect the key. It is asked once per session and can be remembered by the KDE wallet. "
                            "Leave it empty for a key without a passphrase."));
    dialog->setAllowEmptyPasswords(true);
    connect(dialog, &KNewPasswordDialog::newPassword, this, [this, comment](const QString &password) {
        QByteArray passphrase = password.toUtf8();
        generateKey(SshKeys::suggestedNewKeyPath(m_directory), comment.trimmed(), passphrase);
    });
    dialog->open();
}

void SshKeysWidget::generateKey(const QString &path, const QString &comment, QByteArray &passphrase)
{
    m_generateButton->setEnabled(false);
    auto *generator = new SshKeyGenerator(this);
    connect(generator, &SshKeyGenerator::finished, this, [this, generator, path](bool ok, const QString &error) {
        generator->deleteLater();
        m_generateButton->setEnabled(true);
        reload();
        selectKey(path);
        if (ok) {
            Q_EMIT message(KMessageWidget::Positive, i18nc("@info", "New key created. Copy its public part and paste it on the service's keys page."));
            Q_EMIT keysChanged();
        } else {
            Q_EMIT message(KMessageWidget::Error, i18nc("@info", "The key could not be created: %1", error));
        }
    });
    generator->start(path, comment, passphrase);
}

void SshKeysWidget::recreatePublicKey()
{
    const SshKey *key = selectedKey();
    if (!key || key->privatePath.isEmpty()) {
        return;
    }
    // A protected key asks its passphrase through ksshaskpass (seção 8.2).
    const QString privatePath = key->privatePath;
    ExternalProcess *process = ExternalProcess::start(QStringLiteral("ssh-keygen"), SshKeys::publicKeyArguments(privatePath), this);
    connect(process, &ExternalProcess::finished, this, [this, privatePath](const GitResult &result) {
        if (result.canceled) {
            return; // the user gave up in "Ver comando"
        }
        QString error;
        if (result.ok && SshKeys::writePublicKey(privatePath, result.standardOutput, &error)) {
            reload();
            selectKey(privatePath);
            Q_EMIT message(KMessageWidget::Positive, i18nc("@info", "Public key recreated."));
            Q_EMIT keysChanged();
        } else {
            Q_EMIT message(KMessageWidget::Error, i18nc("@info", "The public key could not be recreated."));
        }
    });
}

void SshKeysWidget::fixPermissions()
{
    const SshKey *key = selectedKey();
    const bool ok = key ? SshKeys::fixPermissions(*key) : SshKeys::fixDirectoryPermissions(m_directory);
    if (ok) {
        Q_EMIT message(KMessageWidget::Positive, i18nc("@info", "Permissions fixed: only you can read the key now."));
    } else {
        Q_EMIT message(KMessageWidget::Error, i18nc("@info", "The permissions could not be changed."));
    }
    reload();
}

} // namespace Waypoint

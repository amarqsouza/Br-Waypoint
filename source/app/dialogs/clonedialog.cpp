#include "clonedialog.h"

#include "auth/sshkeys.h"
#include "dialogs/failuretexts.h"
#include "operations/gitfailure.h"
#include "operations/remoteaddress.h"
#include "operations/repositorysetup.h"
#include "runner/gitrunner.h"

#include <KLocalizedString>
#include <KMessageWidget>

#include <QAction>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

namespace Waypoint
{

CloneDialog::CloneDialog(GitRunner *runner, const QString &parentFolder, QWidget *parent)
    : QDialog(parent)
    , m_runner(runner)
    , m_parentFolder(QDir::cleanPath(parentFolder))
    , m_hasSshKey(!SshKeys::find(SshKeys::directory(QDir::homePath())).isEmpty())
{
    setWindowTitle(i18nc("@title:window", "Clone Here"));

    auto *intro = new QLabel(i18nc("@info",
                                   "Copies a repository from a server to a new folder here, with all its history. "
                                   "On GitHub and GitLab, the address is on the repository's page, under “Code”."),
                             this);
    intro->setWordWrap(true);

    m_address = new QLineEdit(this);
    m_address->setPlaceholderText(QStringLiteral("https://github.com/…"));
    m_address->setClearButtonEnabled(true);
    m_folder = new QLineEdit(this);
    m_target = new QLabel(this);
    m_target->setTextFormat(Qt::PlainText);
    m_target->setWordWrap(true);

    auto *form = new QFormLayout;
    form->addRow(i18nc("@label:textbox", "Address:"), m_address);
    form->addRow(i18nc("@label:textbox", "New folder:"), m_folder);
    form->addRow(QString(), m_target);

    m_message = new KMessageWidget(this);
    m_message->setWordWrap(true);
    m_message->setCloseButtonVisible(false);
    m_message->hide();
    m_phase = new QLabel(this);
    m_phase->hide();
    m_progress = new QProgressBar(this);
    m_progress->hide();

    auto *buttons = new QDialogButtonBox(this);
    m_identitiesButton = buttons->addButton(i18nc("@action:button", "Open Identities and Connection"), QDialogButtonBox::ActionRole);
    m_identitiesButton->hide();
    m_cloneButton = buttons->addButton(i18nc("@action:button", "Clone"), QDialogButtonBox::AcceptRole);
    m_cloneButton->setIcon(QIcon::fromTheme(QStringLiteral("folder-download")));
    m_cloneButton->setDefault(true);
    m_cancelButton = buttons->addButton(QDialogButtonBox::Cancel);
    connect(m_cloneButton, &QPushButton::clicked, this, &CloneDialog::startClone);
    connect(m_cancelButton, &QPushButton::clicked, this, &CloneDialog::reject);
    connect(m_identitiesButton, &QPushButton::clicked, this, [this] {
        Q_EMIT identitiesRequested();
    });

    connect(m_address, &QLineEdit::textEdited, this, &CloneDialog::addressEdited);
    connect(m_folder, &QLineEdit::textEdited, this, [this] {
        m_folderEdited = true;
        validate();
    });

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addLayout(form);
    layout->addWidget(m_message);
    layout->addWidget(m_phase);
    layout->addWidget(m_progress);
    layout->addStretch();
    layout->addWidget(buttons);
    resize(560, sizeHint().height());
    validate();
}

void CloneDialog::setAddress(const QString &address)
{
    m_address->setText(address);
    addressEdited();
}

void CloneDialog::setFolderName(const QString &name)
{
    m_folder->setText(name);
    m_folderEdited = true;
    validate();
}

QString CloneDialog::folderName() const
{
    return m_folder->text().trimmed();
}

QString CloneDialog::targetPath() const
{
    return m_parentFolder + QLatin1Char('/') + folderName();
}

void CloneDialog::addressEdited()
{
    if (!m_folderEdited) {
        // The repository's name, as git itself would choose.
        m_folder->setText(RemoteAddress::parse(m_address->text()).suggestedFolderName());
    }
    validate();
}

bool CloneDialog::validate()
{
    m_withoutCredentials.clear();
    m_sshForm.clear();
    const RemoteAddress address = RemoteAddress::parse(m_address->text());
    const QString name = folderName();

    QString problem;
    QString folderProblem;
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..") || name.contains(QLatin1Char('/'))) {
        folderProblem = i18nc("@info", "Choose a name for the new folder, without “/”.");
    } else if (!CloneOperation::canCloneInto(targetPath())) {
        folderProblem = i18nc("@info folder name", "There is already a folder named “%1” here, and it is not empty. Choose another name.", name);
    }
    if (address.problem != RemoteAddress::Problem::Empty) {
        problem = FailureTexts::forAddress(address);
    }
    if (address.problem == RemoteAddress::Problem::Credentials) {
        m_withoutCredentials = address.withoutCredentials;
    }

    m_target->setText(name.isEmpty() ? QString() : i18nc("@info path", "It will be created at %1", targetPath()));
    if (!m_job) {
        if (!problem.isEmpty()) {
            FailureTexts::show(m_message, KMessageWidget::Warning, problem);
            if (!m_withoutCredentials.isEmpty()) {
                auto *use = new QAction(QIcon::fromTheme(QStringLiteral("edit-clear")), i18nc("@action:button", "Use the Address Without It"), m_message);
                connect(use, &QAction::triggered, this, &CloneDialog::useWithoutCredential);
                m_message->addAction(use);
            }
        } else if (!folderProblem.isEmpty() && address.isValid()) {
            FailureTexts::show(m_message, KMessageWidget::Warning, folderProblem);
        } else if (m_hasSshKey && address.kind == RemoteAddress::Kind::Https && !address.sshForm().isEmpty()) {
            // Only an offer: to copy a repository of someone else, HTTPS asks for nothing.
            m_sshForm = address.sshForm();
            FailureTexts::show(m_message, KMessageWidget::Information, FailureTexts::sshFormHint(m_sshForm));
            auto *use = new QAction(QIcon::fromTheme(QStringLiteral("network-connect")), i18nc("@action:button", "Use the SSH Form"), m_message);
            connect(use, &QAction::triggered, this, &CloneDialog::useSshForm);
            m_message->addAction(use);
        } else {
            m_message->hide();
        }
    }
    const bool ok = address.isValid() && folderProblem.isEmpty();
    m_cloneButton->setEnabled(ok && !m_job);
    return ok;
}

bool CloneDialog::isUseWithoutCredentialOffered() const
{
    return !m_withoutCredentials.isEmpty() && !m_message->isHidden();
}

void CloneDialog::useWithoutCredential()
{
    if (!m_withoutCredentials.isEmpty()) {
        setAddress(m_withoutCredentials);
    }
}

bool CloneDialog::isSshFormOffered() const
{
    return !m_sshForm.isEmpty() && !m_message->isHidden();
}

void CloneDialog::useSshForm()
{
    if (!m_sshForm.isEmpty()) {
        setAddress(m_sshForm);
    }
}

void CloneDialog::startClone()
{
    if (m_job || !validate() || !m_runner) {
        return;
    }
    m_identitiesButton->hide();
    const RemoteAddress address = RemoteAddress::parse(m_address->text());
    m_job = m_runner->run(m_parentFolder, CloneOperation::command(address.address, folderName()));
    connect(m_job, &GitJob::progress, this, [this](int percent, const QString &) {
        m_progress->setRange(0, 100);
        m_progress->setValue(percent);
    });
    connect(m_job, &GitJob::finished, this, &CloneDialog::finished);
    setBusy(true);
}

void CloneDialog::setBusy(bool busy)
{
    m_address->setEnabled(!busy);
    m_folder->setEnabled(!busy);
    m_cloneButton->setEnabled(!busy);
    m_phase->setVisible(busy);
    m_progress->setVisible(busy);
    if (busy) {
        m_message->hide();
        // The first contact may ask for a passphrase or a fingerprint (ksshaskpass).
        m_phase->setText(i18nc("@info:progress", "Copying the repository from the server…"));
        m_progress->setRange(0, 0);
    }
}

void CloneDialog::finished(GitJob *job)
{
    m_job.clear();
    setBusy(false);
    const QString path = targetPath();
    if (job->succeeded()) {
        Q_EMIT cloned(path);
        accept();
        return;
    }
    validate();
    if (job->isCanceled()) {
        FailureTexts::show(m_message, KMessageWidget::Information, i18nc("@info", "Cloning was canceled."));
        return;
    }
    GitResult result = job->lastResult();
    result.ok = false;
    const GitFailure failure = classifyFailure(result);
    FailureTexts::show(m_message, KMessageWidget::Error, FailureTexts::forFailure(failure), QString::fromUtf8(result.standardError).trimmed());
    m_identitiesButton->setVisible(failure == GitFailure::AuthenticationFailed || failure == GitFailure::RepositoryNotFound);
}

void CloneDialog::reject()
{
    if (m_job) {
        m_job->cancel();
        return; // finished() reports it; the dialog stays for another try
    }
    QDialog::reject();
}

bool CloneDialog::isBusy() const
{
    return m_job;
}

QString CloneDialog::messageText() const
{
    return m_message->isHidden() ? QString() : m_message->text();
}

} // namespace Waypoint

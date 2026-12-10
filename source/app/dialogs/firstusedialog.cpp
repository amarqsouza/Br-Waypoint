#include "firstusedialog.h"

#include "auth/identities.h"
#include "dialogs/failuretexts.h"
#include "runner/gitrunner.h"

#include <KLocalizedString>
#include <KMessageWidget>

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace Waypoint
{

FirstUseDialog::FirstUseDialog(GitRunner *runner, QWidget *parent)
    : QDialog(parent)
    , m_runner(runner)
{
    setWindowTitle(i18nc("@title:window", "Welcome to Br Waypoint"));

    auto *intro = new QLabel(i18nc("@info",
                                   "Before the first commit, Git needs your name and e-mail: they go into every commit, and the server shows them. "
                                   "On GitHub, use the e-mail of your account, so the commits are linked to you."),
                             this);
    intro->setWordWrap(true);
    m_name = new QLineEdit(this);
    m_email = new QLineEdit(this);
    m_email->setPlaceholderText(i18nc("@info:placeholder", "you@example.com"));
    auto *form = new QFormLayout;
    form->addRow(i18nc("@label:textbox", "Name:"), m_name);
    form->addRow(i18nc("@label:textbox", "E-mail:"), m_email);
    auto *later = new QLabel(i18nc("@info", "They can be changed later in Settings › Identities and Connection, where the SSH keys are too."), this);
    later->setWordWrap(true);
    m_message = new KMessageWidget(this);
    m_message->setWordWrap(true);
    m_message->setCloseButtonVisible(false);
    m_message->hide();

    auto *buttons = new QDialogButtonBox(this);
    m_saveButton = buttons->addButton(i18nc("@action:button", "Save"), QDialogButtonBox::AcceptRole);
    m_saveButton->setIcon(QIcon::fromTheme(QStringLiteral("document-save")));
    m_saveButton->setDefault(true);
    auto *laterButton = buttons->addButton(i18nc("@action:button", "Later"), QDialogButtonBox::RejectRole);
    auto *identitiesButton = buttons->addButton(i18nc("@action:button", "Identities and Connection…"), QDialogButtonBox::ActionRole);
    connect(m_saveButton, &QPushButton::clicked, this, &FirstUseDialog::save);
    connect(laterButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(identitiesButton, &QPushButton::clicked, this, [this] {
        Q_EMIT identitiesRequested();
        reject();
    });
    connect(m_name, &QLineEdit::textChanged, this, &FirstUseDialog::check);
    connect(m_email, &QLineEdit::textChanged, this, &FirstUseDialog::check);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addLayout(form);
    layout->addWidget(later);
    layout->addWidget(m_message);
    layout->addWidget(buttons);
    resize(520, sizeHint().height());
    check();
}

void FirstUseDialog::check()
{
    m_saveButton->setEnabled(IdentityOperation::isValidName(m_name->text().trimmed()) && IdentityOperation::isValidEmail(m_email->text().trimmed()));
}

void FirstUseDialog::save()
{
    const Identity identity{m_name->text().trimmed(), m_email->text().trimmed()};
    if (!IdentityOperation::isValidName(identity.name) || !IdentityOperation::isValidEmail(identity.email)) {
        return;
    }
    m_saveButton->setEnabled(false);
    GitJob *job = m_runner->run(QString(), Identities::writeGlobal(identity));
    connect(job, &GitJob::finished, this, [this](GitJob *finished) {
        if (finished->succeeded()) {
            accept();
            return;
        }
        check();
        if (finished->wasDeclined()) {
            return; // the user gave up in "Ver comando"
        }
        FailureTexts::show(m_message,
                           KMessageWidget::Error,
                           i18nc("@info", "Could not save. The original message is in the details."),
                           QString::fromUtf8(finished->lastResult().standardError));
    });
}

QLineEdit *FirstUseDialog::nameEdit() const
{
    return m_name;
}

QLineEdit *FirstUseDialog::emailEdit() const
{
    return m_email;
}

QString FirstUseDialog::messageText() const
{
    return m_message->isHidden() ? QString() : m_message->text();
}

} // namespace Waypoint

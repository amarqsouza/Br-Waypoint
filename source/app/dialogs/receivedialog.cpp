#include "receivedialog.h"

#include "dialogs/failuretexts.h"

#include <KLocalizedString>
#include <KMessageWidget>

#include <QDialogButtonBox>
#include <QFileInfo>
#include <QIcon>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace Waypoint
{

ReceiveDialog::ReceiveDialog(GitRunner *runner, const QString &repositoryRoot, QWidget *parent)
    : QDialog(parent)
    , m_flow(new ReceiveFlow(runner, repositoryRoot, this))
{
    setWindowTitle(i18nc("@title:window repository name", "Receive — %1", QFileInfo(repositoryRoot).fileName()));

    m_message = new KMessageWidget(this);
    m_message->setWordWrap(true);
    m_message->setCloseButtonVisible(false);
    m_message->hide();
    m_phase = new QLabel(this);
    m_progress = new QProgressBar(this);

    // Advanced mode: how the server's commits come in (seção 7.4).
    m_strategyBox = new QWidget(this);
    m_merge = new QRadioButton(i18nc("@option:radio", "Merge the server's commits with yours (merge)"), m_strategyBox);
    m_rebase = new QRadioButton(i18nc("@option:radio", "Reapply your commits on top of the server's (rebase)"), m_strategyBox);
    m_rebase->setToolTip(i18nc("@info:tooltip", "Keeps the history in a straight line. Your commits not sent yet get new identities."));
    m_merge->setChecked(true);
    auto *strategyLayout = new QVBoxLayout(m_strategyBox);
    strategyLayout->setContentsMargins(0, 0, 0, 0);
    strategyLayout->addWidget(m_merge);
    strategyLayout->addWidget(m_rebase);
    m_strategyBox->hide();

    auto *buttons = new QDialogButtonBox(this);
    m_startButton = buttons->addButton(i18nc("@action:button pull", "Receive"), QDialogButtonBox::ActionRole);
    m_startButton->setIcon(QIcon::fromTheme(QStringLiteral("cloud-download"), QIcon::fromTheme(QStringLiteral("go-down"))));
    m_startButton->hide();
    connect(m_startButton, &QPushButton::clicked, this, [this] {
        start(false);
    });
    m_joinButton = buttons->addButton(i18nc("@action:button", "Join with the Server's Content"), QDialogButtonBox::ActionRole);
    m_conflictsButton = buttons->addButton(i18nc("@action:button", "Resolve Conflicts…"), QDialogButtonBox::ActionRole);
    m_retryButton = buttons->addButton(i18nc("@action:button", "Try Again"), QDialogButtonBox::ActionRole);
    m_connectButton = buttons->addButton(i18nc("@action:button", "Connect to a Server…"), QDialogButtonBox::ActionRole);
    m_connectButton->setIcon(QIcon::fromTheme(QStringLiteral("network-connect")));
    m_identitiesButton = buttons->addButton(i18nc("@action:button", "Open Identities and Connection"), QDialogButtonBox::ActionRole);
    m_identitiesButton->setIcon(QIcon::fromTheme(QStringLiteral("preferences-desktop-user-password")));
    m_stopButton = buttons->addButton(QDialogButtonBox::Cancel);
    m_closeButton = buttons->addButton(QDialogButtonBox::Close);
    for (QPushButton *button : {m_joinButton, m_conflictsButton, m_retryButton, m_connectButton, m_identitiesButton, m_closeButton}) {
        button->hide();
    }
    connect(m_connectButton, &QPushButton::clicked, this, [this] {
        Q_EMIT connectRequested();
        accept();
    });
    connect(m_identitiesButton, &QPushButton::clicked, this, &ReceiveDialog::identitiesRequested);
    connect(m_joinButton, &QPushButton::clicked, this, [this] {
        start(true);
    });
    connect(m_conflictsButton, &QPushButton::clicked, this, [this] {
        Q_EMIT conflictsRequested();
        accept();
    });
    connect(m_retryButton, &QPushButton::clicked, this, [this] {
        start(false);
    });
    connect(m_stopButton, &QPushButton::clicked, m_flow, &ReceiveFlow::cancel);
    connect(m_closeButton, &QPushButton::clicked, this, &QDialog::accept);

    connect(m_flow, &ReceiveFlow::finished, this, &ReceiveDialog::finished);
    connect(m_flow, &ReceiveFlow::progress, this, [this](int percent, const QString &) {
        m_progress->setRange(0, 100);
        m_progress->setValue(percent);
    });

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_message);
    layout->addWidget(m_strategyBox);
    layout->addWidget(m_phase);
    layout->addWidget(m_progress);
    layout->addStretch();
    layout->addWidget(buttons);
}

void ReceiveDialog::showStrategyChoice()
{
    m_strategyBox->show();
    m_startButton->show();
    m_startButton->setDefault(true);
    m_stopButton->hide();
    m_closeButton->show();
    m_phase->hide();
    m_progress->hide();
}

void ReceiveDialog::setStrategy(ReceiveFlow::Strategy strategy)
{
    (strategy == ReceiveFlow::Strategy::Rebase ? m_rebase : m_merge)->setChecked(true);
}

ReceiveFlow::Strategy ReceiveDialog::strategy() const
{
    return m_rebase->isChecked() ? ReceiveFlow::Strategy::Rebase : ReceiveFlow::Strategy::Merge;
}

void ReceiveDialog::start(bool joinUnrelated)
{
    m_strategyBox->setEnabled(false);
    m_startButton->hide();
    m_closeButton->hide();
    m_message->hide();
    for (QPushButton *button : {m_joinButton, m_conflictsButton, m_retryButton, m_connectButton, m_identitiesButton, m_closeButton}) {
        button->hide();
    }
    m_stopButton->show();
    m_phase->setText(i18nc("@info:progress", "Getting news from the server…"));
    m_phase->show();
    m_progress->setRange(0, 0);
    m_progress->show();
    m_flow->start(joinUnrelated, strategy());
}

void ReceiveDialog::finished(const ReceiveResult &result)
{
    m_outcome = result.outcome;
    m_phase->hide();
    m_progress->hide();
    m_stopButton->hide();
    m_closeButton->show();
    m_strategyBox->setEnabled(true);

    const FailureTexts::SendMessage message = FailureTexts::forReceiveResult(result);
    const bool showDetails = result.outcome == ReceiveResult::Outcome::Failed;
    FailureTexts::show(m_message, message.type, message.text, showDetails ? result.details : QString());

    switch (result.outcome) {
    case ReceiveResult::Outcome::Received:
        Q_EMIT repositoryChanged();
        m_closeButton->setDefault(true);
        break;
    case ReceiveResult::Outcome::Conflicts:
        Q_EMIT repositoryChanged();
        m_conflictsButton->show();
        m_conflictsButton->setDefault(true);
        break;
    case ReceiveResult::Outcome::UnrelatedHistories:
        m_joinButton->show();
        break;
    case ReceiveResult::Outcome::NoServer:
        m_connectButton->show();
        break;
    case ReceiveResult::Outcome::Failed:
        m_retryButton->show();
        m_identitiesButton->setVisible(result.failure == GitFailure::AuthenticationFailed || result.failure == GitFailure::RepositoryNotFound);
        break;
    case ReceiveResult::Outcome::Canceled:
        m_retryButton->show();
        break;
    default:
        break;
    }
}

void ReceiveDialog::reject()
{
    if (m_flow->isBusy()) {
        m_flow->cancel();
    }
    QDialog::reject();
}

bool ReceiveDialog::isBusy() const
{
    return m_flow->isBusy();
}

QString ReceiveDialog::messageText() const
{
    return m_message->isHidden() ? QString() : m_message->text();
}

ReceiveResult::Outcome ReceiveDialog::lastOutcome() const
{
    return m_outcome;
}

bool ReceiveDialog::isConnectOffered() const
{
    return !m_connectButton->isHidden();
}

bool ReceiveDialog::isIdentitiesOffered() const
{
    return !m_identitiesButton->isHidden();
}

} // namespace Waypoint

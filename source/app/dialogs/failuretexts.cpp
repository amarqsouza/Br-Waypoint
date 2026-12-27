#include "failuretexts.h"

#include <KLocalizedString>
#include <KMessageBox>
#include <KMessageWidget>

#include <QAction>
#include <QIcon>
#include <QLocale>

namespace Waypoint::FailureTexts
{

QString forFailure(GitFailure failure)
{
    switch (failure) {
    case GitFailure::None:
        return {};
    case GitFailure::IndexLocked:
        return i18nc("@info", "Another program is using this repository. Wait for it to finish and try again.");
    case GitFailure::DubiousOwnership:
        return i18nc("@info", "Git refuses to work with this repository because it belongs to another user.");
    case GitFailure::LargeFileRefused:
        return i18nc("@info", "The server refused a file that is too large.");
    case GitFailure::RepositoryNotFound:
        return i18nc("@info", "The server did not find this repository, or you have no access to it. Check the address of the server.");
    case GitFailure::AuthenticationFailed:
        return i18nc("@info", "Could not identify you to the server.");
    case GitFailure::NetworkUnreachable:
        return i18nc("@info", "Could not reach the server. Check the internet connection.");
    case GitFailure::NothingToCommit:
        return i18nc("@info", "The checked files have no changes any more.");
    case GitFailure::IdentityUnknown:
        return i18nc("@info", "Git does not know your name and e-mail yet.");
    case GitFailure::ToolMissing:
        return i18nc("@info", "The merge and comparison tool is not installed. Install the package “kdiff3”.");
    case GitFailure::Other:
        break;
    }
    return i18nc("@info", "Git reported an error. The original message is in the details.");
}

QString forAddress(const RemoteAddress &address)
{
    switch (address.problem) {
    case RemoteAddress::Problem::None:
        return {};
    case RemoteAddress::Problem::Empty:
        return i18nc("@info", "Paste the address of the repository on the server.");
    case RemoteAddress::Problem::LeadingDash:
    case RemoteAddress::Problem::ControlCharacters:
        return i18nc("@info", "This is not a valid address.");
    case RemoteAddress::Problem::Unsupported:
        return i18nc("@info",
                     "Use an address that starts with https:// or ssh://, the form user@server:path, or a folder on this computer.");
    case RemoteAddress::Problem::Credentials:
        return i18nc("@info",
                     "This address has a user name or token in it. It would be saved in plain text in the repository's settings, "
                     "where other programs can read it. Use the address without it: Git asks for the identification when needed.");
    }
    return {};
}

QString sshFormHint(const QString &sshForm)
{
    return i18nc("@info address",
                 "With an https:// address, sending asks for a user name and a token. This computer has an SSH key: to use it, change to the SSH form of the address, %1",
                 sshForm);
}

SendMessage forSendResult(const SendResult &result)
{
    const QString kept = i18nc("@info", "Your commits stay saved on this computer.");
    switch (result.outcome) {
    case SendResult::Outcome::Sent:
        return {KMessageWidget::Positive,
                result.target.remoteUrl.isEmpty() ? i18nc("@info", "Changes sent to the server.")
                                                  : i18nc("@info server address", "Changes sent to %1.", result.target.remoteUrl)};
    case SendResult::Outcome::NothingToSend:
        return {KMessageWidget::Information, i18nc("@info", "There is nothing to send: the server already has all the commits.")};
    case SendResult::Outcome::NoBranch:
        return {KMessageWidget::Warning,
                i18nc("@info",
                      "You are viewing a specific commit, outside of any branch. "
                      "Sending stays off until you go back to a branch.")};
    case SendResult::Outcome::NoCommits:
        return {KMessageWidget::Information, i18nc("@info", "There are no commits in this repository yet.")};
    case SendResult::Outcome::NoServer:
        return {KMessageWidget::Information, i18nc("@info", "This repository is not connected to a server yet.") + QLatin1Char(' ') + kept};
    case SendResult::Outcome::BehindServer:
        return {KMessageWidget::Warning, i18nc("@info", "The server has changes that you do not have yet.") + QLatin1Char(' ') + kept};
    case SendResult::Outcome::UnrelatedHistories:
        return {KMessageWidget::Warning,
                i18nc("@info",
                      "The repository on the server was created with files of its own (such as a README or a license) "
                      "and has no history in common with yours.")
                    + QLatin1Char(' ') + kept};
    case SendResult::Outcome::ServerRejected:
        return {KMessageWidget::Error, i18nc("@info", "The server refused the changes. Its message is in the details.") + QLatin1Char(' ') + kept};
    case SendResult::Outcome::LargeFileRefused:
        return {KMessageWidget::Error,
                result.refusedFile.isEmpty()
                    ? i18nc("@info", "The server refused a file that is too large: GitHub does not accept files over 100 MB.")
                    : i18nc("@info file name", "The server refused the file %1, which is too large: GitHub does not accept files over 100 MB.", result.refusedFile)};
    case SendResult::Outcome::Canceled:
        return {KMessageWidget::Information, i18nc("@info", "Sending was canceled. Nothing changed on the server.")};
    case SendResult::Outcome::Failed:
        break;
    }

    QString text = forFailure(result.failure);
    if (result.failure == GitFailure::AuthenticationFailed && result.target.remoteUrl.startsWith(QLatin1String("https://"))) {
        text += QLatin1Char(' ') + i18nc("@info", "If you use a token, it may have expired.");
    }
    if (result.failure == GitFailure::NetworkUnreachable || result.failure == GitFailure::AuthenticationFailed
        || result.failure == GitFailure::RepositoryNotFound) {
        text += QLatin1Char(' ') + kept;
    }
    return {KMessageWidget::Error, text};
}

SendMessage forReceiveResult(const ReceiveResult &result)
{
    switch (result.outcome) {
    case ReceiveResult::Outcome::Received:
        return {KMessageWidget::Positive,
                i18ncp("@info", "Received %1 commit from the server.", "Received %1 commits from the server.", result.received)};
    case ReceiveResult::Outcome::AlreadyUpToDate:
        return {KMessageWidget::Information, i18nc("@info", "You already have everything that is on the server.")};
    case ReceiveResult::Outcome::NothingOnServer:
        return {KMessageWidget::Information, i18nc("@info branch name", "The server does not have the branch %1 yet.", result.branch)};
    case ReceiveResult::Outcome::NoBranch:
        return {KMessageWidget::Warning,
                i18nc("@info", "You are viewing a specific commit, outside of any branch. Go back to a branch to receive.")};
    case ReceiveResult::Outcome::NoServer:
        return {KMessageWidget::Information, i18nc("@info", "This repository is not connected to a server yet.")};
    case ReceiveResult::Outcome::UnrelatedHistories:
        return {KMessageWidget::Warning,
                i18nc("@info",
                      "The repository on the server was created with files of its own (such as a README or a license) "
                      "and has no history in common with yours.")};
    case ReceiveResult::Outcome::Conflicts:
        return {KMessageWidget::Warning,
                i18nc("@info", "Some changes from the server conflict with yours. Resolve the conflicts to finish receiving.")};
    case ReceiveResult::Outcome::LocalChangesInTheWay:
        if (result.files.isEmpty()) {
            return {KMessageWidget::Warning,
                    i18nc("@info", "You have changes not recorded yet. Record them (Send) or discard them before receiving by reapplying (rebase).")};
        }
        return {KMessageWidget::Warning,
                i18nc("@info list of files",
                      "You have changes not recorded yet in files that the server also changed: %1. Record them (Send) before receiving.",
                      QLocale().createSeparatedList(result.files))};
    case ReceiveResult::Outcome::UntrackedInTheWay:
        return {KMessageWidget::Warning,
                i18nc("@info list of files",
                      "These new files, not recorded yet, have the same names as files coming from the server: %1. Record or rename them before receiving.",
                      QLocale().createSeparatedList(result.files))};
    case ReceiveResult::Outcome::Canceled:
        return {KMessageWidget::Information, i18nc("@info", "Receiving was canceled. Nothing changed in your files.")};
    case ReceiveResult::Outcome::Failed:
        break;
    }
    QString text = forFailure(result.failure);
    if (result.failure == GitFailure::AuthenticationFailed && result.remoteUrl.startsWith(QLatin1String("https://"))) {
        text += QLatin1Char(' ') + i18nc("@info", "If you use a token, it may have expired.");
    }
    return {KMessageWidget::Error, text};
}

void show(KMessageWidget *widget, int type, const QString &text, const QString &details)
{
    const QList<QAction *> actions = widget->actions();
    for (QAction *action : actions) {
        widget->removeAction(action);
        if (action->parent() == widget) {
            action->deleteLater();
        }
    }
    widget->setMessageType(static_cast<KMessageWidget::MessageType>(type));
    widget->setText(text);
    if (!details.isEmpty()) {
        auto *showDetails = new QAction(QIcon::fromTheme(QStringLiteral("documentinfo")), i18nc("@action:button", "Details"), widget);
        QObject::connect(showDetails, &QAction::triggered, widget, [widget, text, details] {
            KMessageBox::detailedError(widget, text, details);
        });
        widget->addAction(showDetails);
    }
    widget->setVisible(true);
}

} // namespace Waypoint::FailureTexts

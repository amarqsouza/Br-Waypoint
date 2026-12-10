#include "undocommit.h"

#include "dialogs/failuretexts.h"
#include "operations/commitoperation.h"
#include "runner/gitrunner.h"

#include <KGuiItem>
#include <KLocalizedString>
#include <KMessageBox>
#include <KStandardGuiItem>

namespace Waypoint
{

void UndoLastCommit::start(GitRunner *runner, const QString &repositoryRoot, QWidget *parent, std::function<void(bool)> done)
{
    auto *undo = new UndoLastCommit(runner, repositoryRoot, parent, std::move(done));
    // Is the commit already on a server? And what is its title, for the question?
    GitJob *job = runner->run(repositoryRoot,
                              {SentCheck::command(),
                               GitCommand::automatic({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--no-show-signature"), QStringLiteral("--format=%s")})});
    connect(job, &GitJob::finished, undo, &UndoLastCommit::checked);
}

UndoLastCommit::UndoLastCommit(GitRunner *runner, const QString &repositoryRoot, QWidget *parent, std::function<void(bool)> done)
    : QObject(runner)
    , m_runner(runner)
    , m_root(repositoryRoot)
    , m_parent(parent)
    , m_done(std::move(done))
{
}

void UndoLastCommit::checked(GitJob *job)
{
    const QList<GitResult> results = job->results();
    if (results.size() != 2 || !results.at(1).ok || results.at(1).standardOutput.trimmed().isEmpty()) {
        KMessageBox::information(m_parent, i18nc("@info", "There is no commit to undo in this repository."));
        end(false);
        return;
    }
    if (SentCheck::isOnServer(results.at(0))) {
        KMessageBox::information(m_parent,
                                 i18nc("@info", "The last commit is already on the server, so it can no longer be undone here."),
                                 i18nc("@title:window", "Undo Last Commit"));
        end(false);
        return;
    }
    const QString title = QString::fromUtf8(results.at(1).standardOutput).trimmed();
    const auto answer = KMessageBox::questionTwoActions(m_parent,
                                                        i18nc("@info commit title",
                                                              "Undo the last commit, “%1”? Its changes go back to pending; nothing is deleted.",
                                                              title),
                                                        i18nc("@title:window", "Undo Last Commit"),
                                                        KGuiItem(i18nc("@action:button", "Undo Commit"), QStringLiteral("edit-undo")),
                                                        KStandardGuiItem::cancel());
    if (answer != KMessageBox::PrimaryAction || !m_runner) {
        end(false);
        return;
    }
    GitJob *next = m_runner->run(m_root, UndoLastCommitOperation::parentCheckCommand());
    connect(next, &GitJob::finished, this, &UndoLastCommit::parentChecked);
}

void UndoLastCommit::parentChecked(GitJob *job)
{
    if (!m_runner || !job->succeeded()) {
        end(false);
        return;
    }
    const bool hasParent = job->lastResult().exitCode == 0;
    GitJob *next = m_runner->run(m_root, UndoLastCommitOperation::command(hasParent));
    connect(next, &GitJob::finished, this, &UndoLastCommit::finished);
}

void UndoLastCommit::finished(GitJob *job)
{
    if (job->wasDeclined()) {
        end(false);
        return;
    }
    if (!job->succeeded()) {
        const GitResult result = job->lastResult();
        KMessageBox::detailedError(m_parent, FailureTexts::forFailure(classifyFailure(result)), QString::fromUtf8(result.standardError));
        end(false);
        return;
    }
    end(true);
}

void UndoLastCommit::end(bool undone)
{
    if (m_done) {
        m_done(undone);
    }
    deleteLater();
}

} // namespace Waypoint

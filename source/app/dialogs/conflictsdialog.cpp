#include "conflictsdialog.h"

#include "dialogs/failuretexts.h"
#include "operations/statusoperation.h"
#include "runner/gitrunner.h"

#include <KGuiItem>
#include <KLocalizedString>
#include <KMessageBox>
#include <KMessageWidget>
#include <KStandardGuiItem>

#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace Waypoint
{

ConflictsDialog::ConflictsDialog(GitRunner *runner, const QString &repositoryRoot, QWidget *parent)
    : QDialog(parent)
    , m_runner(runner)
    , m_root(repositoryRoot)
{
    setWindowTitle(i18nc("@title:window repository name", "Conflicts — %1", QFileInfo(repositoryRoot).fileName()));

    m_intro = new QLabel(i18nc("@info",
                               "These files were changed here and on the server in ways that cannot be combined by themselves. "
                               "Resolve each one, then finish the merge."),
                         this);
    m_intro->setWordWrap(true);

    m_message = new KMessageWidget(this);
    m_message->setWordWrap(true);
    m_message->setCloseButtonVisible(false);
    m_message->hide();

    m_list = new QTreeWidget(this);
    m_list->setColumnCount(2);
    m_list->setHeaderLabels({i18nc("@title:column", "File"), i18nc("@title:column", "Situation")});
    m_list->setRootIsDecorated(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_list->header()->setStretchLastSection(false);
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &ConflictsDialog::updateButtons);

    m_toolButton = new QPushButton(QIcon::fromTheme(QStringLiteral("merge")), i18nc("@action:button", "Open in the Merge Tool"), this);
    m_resolvedButton = new QPushButton(QIcon::fromTheme(QStringLiteral("dialog-ok-apply")), i18nc("@action:button", "Mark as Resolved"), this);
    m_keepButton = new QPushButton(QIcon::fromTheme(QStringLiteral("document-save")), i18nc("@action:button", "Keep the File"), this);
    m_removeButton = new QPushButton(QIcon::fromTheme(QStringLiteral("edit-delete")), i18nc("@action:button", "Remove the File"), this);
    connect(m_toolButton, &QPushButton::clicked, this, &ConflictsDialog::openInMergeTool);
    connect(m_resolvedButton, &QPushButton::clicked, this, &ConflictsDialog::markResolved);
    connect(m_keepButton, &QPushButton::clicked, this, &ConflictsDialog::keepFile);
    connect(m_removeButton, &QPushButton::clicked, this, &ConflictsDialog::removeFile);
    auto *fileButtons = new QHBoxLayout;
    for (QPushButton *button : {m_toolButton, m_resolvedButton, m_keepButton, m_removeButton}) {
        fileButtons->addWidget(button);
    }
    fileButtons->addStretch();

    m_summary = new QLabel(this);

    auto *buttons = new QDialogButtonBox(this);
    m_finishButton = buttons->addButton(i18nc("@action:button", "Finish Merge"), QDialogButtonBox::AcceptRole);
    m_finishButton->setIcon(QIcon::fromTheme(QStringLiteral("dialog-ok")));
    m_abortButton = buttons->addButton(i18nc("@action:button", "Cancel Merge…"), QDialogButtonBox::DestructiveRole);
    auto *close = buttons->addButton(QDialogButtonBox::Close);
    connect(m_finishButton, &QPushButton::clicked, this, &ConflictsDialog::finishMerge);
    connect(m_abortButton, &QPushButton::clicked, this, [this] {
        abortMerge(false);
    });
    connect(close, &QPushButton::clicked, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_intro);
    layout->addWidget(m_message);
    layout->addWidget(m_list, 1);
    layout->addLayout(fileButtons);
    layout->addWidget(m_summary);
    layout->addWidget(buttons);

    reload();
}

QString ConflictsDialog::describe(const ConflictEntry &conflict, bool rebase)
{
    // In a rebase, git's "ours" is the server's side and "theirs" the commit being reapplied.
    ConflictEntry::Kind kind = conflict.kind;
    if (rebase) {
        switch (kind) {
        case ConflictEntry::Kind::DeletedByUs:
            kind = ConflictEntry::Kind::DeletedByThem;
            break;
        case ConflictEntry::Kind::DeletedByThem:
            kind = ConflictEntry::Kind::DeletedByUs;
            break;
        case ConflictEntry::Kind::AddedByUs:
            kind = ConflictEntry::Kind::AddedByThem;
            break;
        case ConflictEntry::Kind::AddedByThem:
            kind = ConflictEntry::Kind::AddedByUs;
            break;
        default:
            break;
        }
    }
    QString text;
    switch (kind) {
    case ConflictEntry::Kind::BothModified:
        text = i18nc("@item conflict situation", "Changed here and on the server");
        break;
    case ConflictEntry::Kind::BothAdded:
        text = i18nc("@item conflict situation", "Created here and on the server");
        break;
    case ConflictEntry::Kind::DeletedByUs:
        text = i18nc("@item conflict situation", "Removed here, changed on the server");
        break;
    case ConflictEntry::Kind::DeletedByThem:
        text = i18nc("@item conflict situation", "Changed here, removed on the server");
        break;
    case ConflictEntry::Kind::BothDeleted:
        text = i18nc("@item conflict situation", "Removed here and on the server");
        break;
    case ConflictEntry::Kind::AddedByUs:
        text = i18nc("@item conflict situation", "Added here");
        break;
    case ConflictEntry::Kind::AddedByThem:
        text = i18nc("@item conflict situation", "Added on the server");
        break;
    }
    if (conflict.symlink) {
        text = i18nc("@item conflict situation, then a note", "%1 (symbolic link)", text);
    }
    return text;
}

void ConflictsDialog::reload()
{
    m_busy = true;
    updateButtons();
    StatusOperation::Options options;
    options.origin = GitCommand::Origin::User;
    options.includeIgnored = false;
    GitJob *job = m_runner->run(m_root,
                                {ExternalTools::configQuery(),
                                 StatusOperation::command(options),
                                 ConflictOperations::gitDirQuery()});
    connect(job, &GitJob::finished, this, &ConflictsDialog::loaded);
}

void ConflictsDialog::loaded(GitJob *job)
{
    m_busy = false;
    const QList<GitResult> results = job->results();
    if (results.size() != 3) {
        const GitResult failed = job->lastResult();
        FailureTexts::show(m_message, KMessageWidget::Error, FailureTexts::forFailure(classifyFailure(failed)), QString::fromUtf8(failed.standardError));
        updateButtons();
        return;
    }
    m_tools = ExternalTools::parseConfig(results.at(0));
    m_conflicts = conflictsFrom(StatusOperation::parse(results.at(1)));
    m_gitDir = QString::fromUtf8(results.at(2).standardOutput).trimmed();
    const PendingOperation pending = pendingOperation(m_gitDir);
    m_merging = pending != PendingOperation::None;
    m_rebase = pending == PendingOperation::Rebase;
    m_intro->setText(m_rebase ? i18nc("@info",
                                      "Your commits are being reapplied on top of the server's (rebase), and these files could not be combined by themselves. "
                                      "Resolve each one, then continue.")
                              : i18nc("@info",
                                      "These files were changed here and on the server in ways that cannot be combined by themselves. "
                                      "Resolve each one, then finish the merge."));
    m_finishButton->setText(m_rebase ? i18nc("@action:button", "Continue Rebase") : i18nc("@action:button", "Finish Merge"));
    m_abortButton->setText(m_rebase ? i18nc("@action:button", "Cancel Rebase…") : i18nc("@action:button", "Cancel Merge…"));

    const QString previous = selected() ? selected()->path : QString();
    m_list->clear();
    for (const ConflictEntry &conflict : std::as_const(m_conflicts)) {
        auto *item = new QTreeWidgetItem(m_list, {conflict.path, describe(conflict, m_rebase)});
        item->setToolTip(0, conflict.path);
        if (conflict.path == previous) {
            item->setSelected(true);
        }
    }
    if (m_list->selectedItems().isEmpty() && m_list->topLevelItemCount() > 0) {
        m_list->topLevelItem(0)->setSelected(true);
    }

    if (!m_merging) {
        m_summary->setText(i18nc("@info", "There is no merge or rebase in progress in this repository."));
    } else if (m_conflicts.isEmpty()) {
        m_summary->setText(m_rebase ? i18nc("@info", "Every conflict is resolved. Continue the rebase to reapply the next commits.")
                                    : i18nc("@info", "Every conflict is resolved. Finish the merge to record the result."));
    } else {
        m_summary->setText(i18ncp("@info", "%1 file still in conflict.", "%1 files still in conflict.", static_cast<int>(m_conflicts.size())));
    }
    updateButtons();
}

const ConflictEntry *ConflictsDialog::selected() const
{
    const QList<QTreeWidgetItem *> items = m_list->selectedItems();
    if (items.isEmpty()) {
        return nullptr;
    }
    const int row = m_list->indexOfTopLevelItem(items.constFirst());
    return row >= 0 && row < m_conflicts.size() ? &m_conflicts.at(row) : nullptr;
}

void ConflictsDialog::updateButtons()
{
    const ConflictEntry *conflict = m_busy ? nullptr : selected();
    m_toolButton->setEnabled(conflict && conflict->canUseMergeTool());
    m_resolvedButton->setEnabled(conflict && conflict->canUseMergeTool());
    m_keepButton->setEnabled(conflict && !conflict->canUseMergeTool() && conflict->canKeep());
    m_removeButton->setEnabled(conflict && !conflict->canUseMergeTool());
    m_finishButton->setEnabled(canFinish());
    m_abortButton->setEnabled(!m_busy && m_merging);
}

bool ConflictsDialog::canFinish() const
{
    // "Concluir mesclagem" only when no conflict is left (seção 7.4).
    return !m_busy && m_merging && m_conflicts.isEmpty();
}

void ConflictsDialog::runOnSelected(const GitCommand &command, const QString &doneText)
{
    m_busy = true;
    updateButtons();
    GitJob *job = m_runner->run(m_root, command);
    connect(job, &GitJob::finished, this, [this, doneText](GitJob *finished) {
        if (finished->succeeded()) {
            if (doneText.isEmpty()) {
                m_message->hide();
            } else {
                FailureTexts::show(m_message, KMessageWidget::Positive, doneText);
            }
        } else if (finished->wasDeclined()) {
            m_message->hide();
        } else {
            const GitResult failed = finished->lastResult();
            FailureTexts::show(m_message,
                               KMessageWidget::Error,
                               FailureTexts::forFailure(classifyFailure(failed)),
                               QString::fromUtf8(failed.standardError + failed.standardOutput).trimmed());
        }
        Q_EMIT repositoryChanged();
        reload();
    });
}

void ConflictsDialog::openInMergeTool()
{
    const ConflictEntry *conflict = selected();
    if (!conflict || !conflict->canUseMergeTool() || m_busy) {
        return;
    }
    // The tool marks the file as resolved itself when the user saves.
    FailureTexts::show(m_message, KMessageWidget::Information, i18nc("@info", "The merge tool is open. Save the result there and close it."));
    runOnSelected(ExternalTools::mergeTool(conflict->rawPath, m_tools), QString());
}

void ConflictsDialog::markResolved()
{
    const ConflictEntry *conflict = selected();
    if (conflict && !m_busy) {
        runOnSelected(ConflictOperations::markResolved(conflict->rawPath), QString());
    }
}

void ConflictsDialog::keepFile()
{
    const ConflictEntry *conflict = selected();
    if (conflict && conflict->canKeep() && !m_busy) {
        runOnSelected(ConflictOperations::markResolved(conflict->rawPath), QString());
    }
}

void ConflictsDialog::removeFile()
{
    const ConflictEntry *conflict = selected();
    if (conflict && !m_busy) {
        runOnSelected(ConflictOperations::remove(conflict->rawPath), QString());
    }
}

void ConflictsDialog::finishMerge()
{
    if (!canFinish()) {
        return;
    }
    m_busy = true;
    updateButtons();
    const bool rebase = m_rebase;
    GitJob *job = m_runner->run(m_root, rebase ? ConflictOperations::continueRebase() : ConflictOperations::finishMerge());
    connect(job, &GitJob::finished, this, [this, rebase](GitJob *finished) {
        m_busy = false;
        Q_EMIT repositoryChanged();
        if (rebase && !finished->wasDeclined() && pendingOperation(m_gitDir) == PendingOperation::Rebase) {
            // The next commit of the rebase stopped too: its conflicts come next.
            FailureTexts::show(m_message, KMessageWidget::Information, i18nc("@info", "One more commit was reapplied and has conflicts of its own. Resolve them, then continue."));
            reload();
            return;
        }
        if (finished->succeeded()) {
            accept();
            return;
        }
        if (finished->wasDeclined()) {
            updateButtons();
            return;
        }
        const GitResult failed = finished->lastResult();
        FailureTexts::show(m_message, KMessageWidget::Error, FailureTexts::forFailure(classifyFailure(failed)), QString::fromUtf8(failed.standardError));
        reload();
    });
}

void ConflictsDialog::abortMerge(bool confirmed)
{
    if (m_busy || !m_merging) {
        return;
    }
    if (!confirmed) {
        const auto answer = KMessageBox::warningContinueCancel(
            this,
            m_rebase ? i18nc("@info",
                             "Canceling the rebase brings the repository back to how it was before receiving, with your commits as they were. "
                             "The server's changes are not applied now; you can receive them again later.")
                     : i18nc("@info",
                             "Canceling the merge brings the repository back to how it was before receiving. "
                             "The server's changes are not applied now; you can receive them again later."),
            m_rebase ? i18nc("@title:window", "Cancel Rebase?") : i18nc("@title:window", "Cancel Merge?"),
            m_rebase ? KGuiItem(i18nc("@action:button", "Cancel Rebase"), QStringLiteral("dialog-cancel"))
                     : KGuiItem(i18nc("@action:button", "Cancel Merge"), QStringLiteral("dialog-cancel")),
            KGuiItem(i18nc("@action:button", "Keep Resolving"), QStringLiteral("go-previous")));
        if (answer != KMessageBox::Continue) {
            return;
        }
    }
    m_busy = true;
    updateButtons();
    GitJob *job = m_runner->run(m_root, m_rebase ? ConflictOperations::abortRebase() : ConflictOperations::abortMerge());
    connect(job, &GitJob::finished, this, [this](GitJob *finished) {
        m_busy = false;
        Q_EMIT repositoryChanged();
        if (finished->succeeded()) {
            accept();
            return;
        }
        if (finished->wasDeclined()) {
            updateButtons();
            return;
        }
        const GitResult failed = finished->lastResult();
        FailureTexts::show(m_message, KMessageWidget::Error, FailureTexts::forFailure(classifyFailure(failed)), QString::fromUtf8(failed.standardError));
        reload();
    });
}

bool ConflictsDialog::isBusy() const
{
    return m_busy;
}

bool ConflictsDialog::isRebase() const
{
    return m_rebase;
}

QStringList ConflictsDialog::conflictedPaths() const
{
    QStringList paths;
    for (const ConflictEntry &conflict : m_conflicts) {
        paths << conflict.path;
    }
    return paths;
}

QString ConflictsDialog::messageText() const
{
    return m_message->isHidden() ? QString() : m_message->text();
}

void ConflictsDialog::selectPath(const QString &path)
{
    for (int i = 0; i < m_list->topLevelItemCount(); ++i) {
        m_list->topLevelItem(i)->setSelected(m_list->topLevelItem(i)->text(0) == path);
    }
    updateButtons();
}

} // namespace Waypoint

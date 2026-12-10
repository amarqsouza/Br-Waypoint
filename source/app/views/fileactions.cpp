#include "fileactions.h"

#include "runner/commandreview.h"
#include "operations/staging.h"
#include "window/advancedmode.h"
#include "window/terminal.h"

#include "dialogs/trash.h"
#include "operations/discard.h"
#include "operations/externaltools.h"
#include "operations/gitfailure.h"
#include "operations/gitignore.h"
#include "operations/statusoperation.h"
#include "runner/gitrunner.h"
#include "views/foldercontext.h"

#include <KDirOperator>
#include <KFileItem>
#include <KFileItemActions>
#include <KFileItemListProperties>
#include <KGuiItem>
#include <KLocalizedString>
#include <KMessageBox>
#include <KStandardGuiItem>

#include <QAction>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QMenu>

namespace Waypoint
{

FileActions::FileActions(GitRunner *runner, FolderContext *context, KDirOperator *dirOperator, QWidget *window)
    : QObject(dirOperator)
    , m_runner(runner)
    , m_context(context)
    , m_window(window)
    , m_openWith(new KFileItemActions(this))
{
    m_openWith->setParentWidget(window);
    connect(dirOperator, &KDirOperator::contextMenuAboutToShow, this, &FileActions::aboutToShowMenu);
}

QString FileActions::relativePath(const QString &path) const
{
    return m_context ? m_context->relativePathOf(path) : QString();
}

void FileActions::report(bool ok, const QString &message, const QString &details)
{
    if (!ok && m_window) {
        if (details.isEmpty()) {
            KMessageBox::error(m_window, message);
        } else {
            KMessageBox::detailedError(m_window, message, details);
        }
    }
    Q_EMIT finished(ok, message);
}

void FileActions::aboutToShowMenu(const KFileItem &item, QMenu *menu)
{
    if (item.isNull() || !menu) {
        return;
    }
    QAction *first = menu->actions().value(0);

    // "Abrir com…" from KDE, at the top (seção 6.2).
    m_openWith->setItemListProperties(KFileItemListProperties(KFileItemList{item}));
    m_openWith->insertOpenWithActionsTo(first, menu, QStringList());

    // "Abrir terminal aqui" (seção 6.2): in the folder, or in the folder of the file.
    if (item.isLocalFile()) {
        const QString folder = item.isDir() ? item.localPath() : QFileInfo(item.localPath()).absolutePath();
        auto *terminal = new QAction(QIcon::fromTheme(QStringLiteral("utilities-terminal")), i18nc("@action:inmenu", "Open Terminal Here"), menu);
        connect(terminal, &QAction::triggered, this, [this, folder] {
            openTerminal(folder, m_window);
        });
        menu->insertAction(first, terminal);
    }

    if (!item.isLocalFile() || !m_context || !m_context->context().isRepository()) {
        return;
    }
    const QString path = item.localPath();
    const QString relative = relativePath(path);
    if (relative.isNull() || relative.isEmpty()) {
        return;
    }
    const bool isDirectory = item.isDir();
    const std::optional<FileMark> mark = m_context->markFor(path, isDirectory);
    const bool ignored = mark && mark->state == FileState::Ignored && !mark->emptyFolder;
    const bool changed = mark && !ignored && !mark->emptyFolder;

    auto *git = new QMenu(i18nc("@title:menu", "Git"), menu);
    git->setIcon(QIcon::fromTheme(QStringLiteral("folder-git")));

    if (!isDirectory) {
        QAction *compare = git->addAction(QIcon::fromTheme(QStringLiteral("document-compare")), i18nc("@action:inmenu", "Compare with the Previous Version"));
        compare->setEnabled(mark && mark->state == FileState::Modified);
        connect(compare, &QAction::triggered, this, [this, path] {
            compareWithLastCommit(path);
        });
    }

    QAction *history = git->addAction(QIcon::fromTheme(QStringLiteral("view-history")),
                                      isDirectory ? i18nc("@action:inmenu", "History of This Folder") : i18nc("@action:inmenu", "History of This File"));
    connect(history, &QAction::triggered, this, [this, relative, isDirectory] {
        Q_EMIT historyRequested(relative, !isDirectory);
    });

    if (!isDirectory) {
        QAction *restore = git->addAction(QIcon::fromTheme(QStringLiteral("document-revert")), i18nc("@action:inmenu", "Restore a Previous Version…"));
        connect(restore, &QAction::triggered, this, [this, relative] {
            Q_EMIT historyRequested(relative, true);
        });
    }

    git->addSeparator();
    QAction *discard = git->addAction(QIcon::fromTheme(QStringLiteral("edit-undo")), i18nc("@action:inmenu", "Discard Changes…"));
    discard->setEnabled(changed);
    connect(discard, &QAction::triggered, this, [this, path] {
        discardChanges(path);
    });

    // Advanced mode: the staging area, file by file (seção 6.4).
    if (AdvancedMode::instance()->isOn()) {
        QAction *stage = git->addAction(QIcon::fromTheme(QStringLiteral("list-add")), i18nc("@action:inmenu advanced mode", "Stage (git add)"));
        stage->setEnabled(changed);
        connect(stage, &QAction::triggered, this, [this, relative] {
            changeStaging(relative, true);
        });
        QAction *unstage = git->addAction(QIcon::fromTheme(QStringLiteral("list-remove")), i18nc("@action:inmenu advanced mode", "Unstage (git reset)"));
        unstage->setEnabled(changed);
        connect(unstage, &QAction::triggered, this, [this, relative] {
            changeStaging(relative, false);
        });
    }

    // "Ignorar" (seção 7.8): this path, or every file with the same extension.
    auto *ignoreMenu = git->addMenu(QIcon::fromTheme(QStringLiteral("view-hidden")), i18nc("@title:menu", "Ignore"));
    ignoreMenu->setEnabled(!ignored);
    QAction *ignoreThis = ignoreMenu->addAction(isDirectory ? i18nc("@action:inmenu", "This Folder") : i18nc("@action:inmenu", "This File"));
    connect(ignoreThis, &QAction::triggered, this, [this, path, isDirectory] {
        askAndIgnore(path, isDirectory, IgnoreScope::ThisPath);
    });
    const QString extensionPattern = isDirectory ? QString() : GitIgnore::patternForExtension(relative);
    if (!extensionPattern.isEmpty()) {
        QAction *ignoreExtension = ignoreMenu->addAction(i18nc("@action:inmenu pattern such as *.log", "All Files Like %1", extensionPattern));
        connect(ignoreExtension, &QAction::triggered, this, [this, path] {
            askAndIgnore(path, false, IgnoreScope::Extension);
        });
    }

    if (isDirectory && mark && mark->emptyFolder) {
        git->addSeparator();
        QAction *keep = git->addAction(QIcon::fromTheme(QStringLiteral("folder-new")), i18nc("@action:inmenu", "Keep This Folder in the Repository"));
        keep->setToolTip(i18nc("@info:tooltip", "Creates an empty .gitkeep file in it, so the folder is sent"));
        connect(keep, &QAction::triggered, this, [this, path] {
            keepEmptyFolder(path);
        });
    }

    menu->insertMenu(first, git);
    menu->insertSeparator(first);
}

void FileActions::compareWithLastCommit(const QString &path)
{
    if (!m_runner || !m_context) {
        return;
    }
    const QString root = m_context->context().root;
    const QByteArray relative = QFile::encodeName(relativePath(path));
    GitJob *job = m_runner->run(root, ExternalTools::configQuery());
    connect(job, &GitJob::finished, this, [this, root, relative](GitJob *query) {
        const ExternalTools::Configured tools = ExternalTools::parseConfig(query->lastResult());
        GitJob *compare = m_runner->run(root, ExternalTools::compareWithLastCommit(relative, tools));
        connect(compare, &GitJob::finished, this, [this](GitJob *finished) {
            if (finished->succeeded()) {
                Q_EMIT this->finished(true, QString());
                return;
            }
            GitResult failed = finished->lastResult();
            failed.ok = false;
            report(false,
                   classifyFailure(failed) == GitFailure::ToolMissing
                       ? i18nc("@info", "The merge and comparison tool is not installed. Install the package “kdiff3”.")
                       : i18nc("@info", "The comparison could not be opened."),
                   QString::fromUtf8(failed.standardError));
        });
    });
}

void FileActions::discardChanges(const QString &path, bool confirmed)
{
    if (!m_runner || !m_context || !m_context->context().isRepository()) {
        return;
    }
    const QString relative = relativePath(path);
    if (relative.isEmpty()) {
        return;
    }
    if (!confirmed) {
        // P8: work is lost only with a confirmation, and even then it goes to the Trash.
        const auto answer = KMessageBox::warningContinueCancel(m_window,
                                                               i18nc("@info file or folder name",
                                                                     "Discard the changes of “%1”? The current content goes to the Trash, "
                                                                     "from where it can be recovered, and the files go back to how they were in the last commit.",
                                                                     relative),
                                                               i18nc("@title:window", "Discard Changes"),
                                                               KGuiItem(i18nc("@action:button", "Discard"), QStringLiteral("edit-undo")),
                                                               KStandardGuiItem::cancel(),
                                                               QString(),
                                                               KMessageBox::Dangerous);
        if (answer != KMessageBox::Continue) {
            return;
        }
    }

    // A fresh status, so the plan matches the disk now.
    const QString root = m_context->context().root;
    GitJob *job = m_runner->run(root, StatusOperation::command());
    connect(job, &GitJob::finished, this, [this, root, relative](GitJob *finished) {
        const RepositoryStatus status = StatusOperation::parse(finished->lastResult());
        if (!status.valid) {
            report(false, i18nc("@info", "Could not read the state of the files."), QString::fromUtf8(finished->lastResult().standardError));
            return;
        }
        const DiscardPlan plan = DiscardOperation::plan(root, DiscardOperation::entriesUnder(status, relative), !status.branch.initial);
        if (plan.isEmpty()) {
            report(plan.skipped.isEmpty(),
                   plan.skipped.isEmpty() ? i18nc("@info", "There is nothing to discard here.")
                                          : i18nc("@info", "Files in conflict are resolved in the conflicts screen, not discarded here."));
            return;
        }
        // "Ver comando" (P7) before the Trash: giving up there must leave every file in place.
        QList<GitCommand> commands;
        QStringList lines;
        if (!plan.toTrash.isEmpty()) {
            lines << i18nc("@info shell comment, keep the # at the start", "# The current content goes to the KDE Trash first:");
            for (const QString &path : plan.toTrash) {
                lines << QStringLiteral("#   ") + QDir(root).relativeFilePath(path);
            }
        }
        for (const GitCommand &command : DiscardOperation::restoreCommands(plan)) {
            commands << command.approved();
            lines << command.displayString(root);
        }
        if (commands.isEmpty()) {
            discard(root, plan, commands);
            return;
        }
        CommandReview::ask(lines, root, [this, root, plan, commands](bool run) {
            if (run) {
                discard(root, plan, commands);
            }
        });
    });
}

void FileActions::discard(const QString &root, const DiscardPlan &plan, const QList<GitCommand> &commands)
{
    {
        moveToTrash(plan.toTrash, m_window, [this, root, commands](bool ok, const QString &error) {
            if (!ok) {
                report(false, i18nc("@info", "The files could not be moved to the Trash, so nothing was discarded."), error);
                return;
            }
            if (commands.isEmpty()) {
                Q_EMIT repositoryChanged();
                report(true, i18nc("@info", "Changes discarded. The previous content is in the Trash."));
                return;
            }
            GitJob *restore = m_runner->run(root, commands);
            connect(restore, &GitJob::finished, this, [this](GitJob *done) {
                Q_EMIT repositoryChanged();
                if (done->succeeded()) {
                    report(true, i18nc("@info", "Changes discarded. The previous content is in the Trash."));
                } else {
                    report(false,
                           i18nc("@info", "The files went to the Trash, but git could not bring back the recorded version."),
                           QString::fromUtf8(done->lastResult().standardError));
                }
            });
        });
    }
}

void FileActions::changeStaging(const QString &relative, bool stage)
{
    if (!m_runner || !m_context || !m_context->context().isRepository()) {
        return;
    }
    const QList<QByteArray> paths{QFile::encodeName(relative)};
    GitJob *job = m_runner->run(m_context->context().root, stage ? StagingOperation::stage(paths) : StagingOperation::unstage(paths));
    connect(job, &GitJob::finished, this, [this, relative, stage](GitJob *finished) {
        Q_EMIT repositoryChanged();
        if (finished->wasDeclined()) {
            return;
        }
        if (finished->succeeded()) {
            report(true, stage ? i18nc("@info file name", "%1 is in the staging area.", relative) : i18nc("@info file name", "%1 left the staging area.", relative));
        } else {
            report(false, i18nc("@info", "Git could not change the staging area."), QString::fromUtf8(finished->lastResult().standardError));
        }
    });
}

void FileActions::askAndIgnore(const QString &path, bool isDirectory, IgnoreScope scope)
{
    if (!m_runner || !m_context) {
        return;
    }
    if (scope == IgnoreScope::Extension) {
        ignore(path, isDirectory, scope, false);
        return;
    }
    // Already tracked? Ignoring only affects new files, so offer to stop tracking (seção 7.8).
    const QString root = m_context->context().root;
    GitJob *job = m_runner->run(root, GitIgnore::trackedQuery(QFile::encodeName(relativePath(path))));
    connect(job, &GitJob::finished, this, [this, path, isDirectory](GitJob *finished) {
        const bool tracked = finished->succeeded() && !finished->lastResult().standardOutput.isEmpty();
        bool stopTracking = false;
        if (tracked) {
            const auto answer = KMessageBox::questionTwoActionsCancel(
                m_window,
                i18nc("@info file or folder name",
                      "Git already keeps “%1”, and ignoring only works for new files. Also stop keeping it in the repository? "
                      "It stays on your computer; the next send removes it from the server.",
                      relativePath(path)),
                i18nc("@title:window", "Ignore"),
                KGuiItem(i18nc("@action:button", "Stop Keeping It"), QStringLiteral("list-remove")),
                KGuiItem(i18nc("@action:button", "Only Ignore"), QStringLiteral("view-hidden")));
            if (answer == KMessageBox::Cancel) {
                return;
            }
            stopTracking = answer == KMessageBox::PrimaryAction;
        }
        ignore(path, isDirectory, IgnoreScope::ThisPath, stopTracking);
    });
}

void FileActions::ignore(const QString &path, bool isDirectory, IgnoreScope scope, bool stopTracking)
{
    if (!m_runner || !m_context || !m_context->context().isRepository()) {
        return;
    }
    const QString root = m_context->context().root;
    const QString relative = relativePath(path);
    const QString pattern = scope == IgnoreScope::Extension ? GitIgnore::patternForExtension(relative) : GitIgnore::patternForPath(relative, isDirectory);
    if (pattern.isEmpty()) {
        report(false, i18nc("@info", "This name cannot be written in a .gitignore file."));
        return;
    }
    QString error;
    if (!GitIgnore::append(root + QStringLiteral("/.gitignore"), pattern, &error)) {
        report(false, i18nc("@info", "The .gitignore file could not be changed."), error);
        return;
    }
    if (!stopTracking) {
        Q_EMIT repositoryChanged();
        report(true, i18nc("@info pattern", "Added %1 to .gitignore.", pattern));
        return;
    }
    GitJob *job = m_runner->run(root, GitIgnore::stopTrackingCommand(QFile::encodeName(relative)));
    connect(job, &GitJob::finished, this, [this, pattern](GitJob *finished) {
        Q_EMIT repositoryChanged();
        if (finished->succeeded() || finished->wasDeclined()) {
            report(true, i18nc("@info pattern", "Added %1 to .gitignore.", pattern));
        } else {
            report(false, i18nc("@info", "The .gitignore file was changed, but git could not stop keeping the file."), QString::fromUtf8(finished->lastResult().standardError));
        }
    });
}

void FileActions::keepEmptyFolder(const QString &path)
{
    // An empty .gitkeep: a file, so git has something to keep in the folder (seção 6.3).
    QFile keep(path + QStringLiteral("/.gitkeep"));
    if (!keep.open(QIODevice::WriteOnly | QIODevice::NewOnly) && !keep.exists()) {
        report(false, i18nc("@info", "The .gitkeep file could not be created."), keep.errorString());
        return;
    }
    keep.close();
    Q_EMIT repositoryChanged();
    report(true, i18nc("@info", "The folder now has a .gitkeep file and will be sent."));
}

} // namespace Waypoint

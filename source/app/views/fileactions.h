#pragma once

#include "operations/discard.h"
#include "runner/gitcommand.h"

#include <QObject>
#include <QPointer>
#include <QString>

class KDirOperator;
class KFileItem;
class KFileItemActions;
class QMenu;
class QWidget;

namespace Waypoint
{

class FolderContext;
class GitRunner;

/**
 * The right-click menu on a file or folder (specs.md, seção 6.2): "Abrir
 * com…" from KDE, then the Git actions of the repository: compare with the
 * previous version, history, restore a previous version, discard changes
 * (to the Trash), ignore, and keep an empty folder (seção 6.3). The usual
 * file actions (new folder, rename, move, copy, delete) come from KIO.
 */
class FileActions : public QObject
{
    Q_OBJECT

public:
    enum class IgnoreScope {
        ThisPath,
        Extension,
    };

    FileActions(GitRunner *runner, FolderContext *context, KDirOperator *dirOperator, QWidget *window);

    /// The actions, also for the tests. Paths are absolute.
    void compareWithLastCommit(const QString &path);
    /// @p confirmed skips the question.
    void discardChanges(const QString &path, bool confirmed = false);
    /// @p stopTracking: also `git rm --cached` when git tracks the path.
    void ignore(const QString &path, bool isDirectory, IgnoreScope scope, bool stopTracking = false);
    void keepEmptyFolder(const QString &path);
    /// Advanced mode: `git add` / `git reset` of one path (seção 6.4).
    void changeStaging(const QString &relative, bool stage);

    /// Path relative to the repository root, or empty when outside.
    QString relativePath(const QString &path) const;

Q_SIGNALS:
    /// "Histórico deste arquivo" / "Restaurar uma versão anterior…".
    void historyRequested(const QString &relativePath, bool isFile);
    /// Something changed: the tab reads the state again.
    void repositoryChanged();
    /// The outcome of an action, for the tests and the window.
    void finished(bool ok, const QString &message);

private:
    void aboutToShowMenu(const KFileItem &item, QMenu *menu);
    void askAndIgnore(const QString &path, bool isDirectory, IgnoreScope scope);
    /// After "Ver comando": the Trash first, then git (P8).
    void discard(const QString &root, const DiscardPlan &plan, const QList<GitCommand> &commands);
    void report(bool ok, const QString &message, const QString &details = QString());

    QPointer<GitRunner> m_runner;
    QPointer<FolderContext> m_context;
    QPointer<QWidget> m_window;
    KFileItemActions *m_openWith = nullptr;
};

} // namespace Waypoint

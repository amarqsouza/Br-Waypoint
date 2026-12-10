#pragma once

#include "parsers/statusparser.h"
#include "runner/gitcommand.h"

#include <QList>
#include <QStringList>

namespace Waypoint
{

/**
 * "Descartar alterações" (specs.md, P8 e seção 7.7): nothing is deleted for
 * good. The current content goes to the KDE Trash first, from where it can
 * be recovered; then git brings back the last recorded version.
 *
 * The app moves the files to the Trash (KIO); only if that works does it run
 * restoreCommands().
 */
struct DiscardPlan {
    /// Absolute paths to move to the Trash: new files, and the current
    /// content of changed ones.
    QStringList toTrash;
    /// Paths (as git wrote them) to bring back from the last commit.
    QList<QByteArray> toRestore;
    /// Entries that cannot be discarded here (conflicts, submodules).
    QStringList skipped;
    /// No commit yet: there is no recorded version to go back to.
    bool noCommits = false;

    bool isEmpty() const
    {
        return toTrash.isEmpty() && toRestore.isEmpty();
    }
};

class DiscardOperation
{
public:
    /// @p entries: the status entries to discard (for a folder, every one under it).
    static DiscardPlan plan(const QString &repositoryRoot, const QList<StatusEntry> &entries, bool repositoryHasCommits);
    /// `git restore --staged --worktree -- <paths>`, after the Trash.
    static QList<GitCommand> restoreCommands(const DiscardPlan &plan);
    /// Entries under @p relativePath (a file, or a folder and everything in it).
    static QList<StatusEntry> entriesUnder(const RepositoryStatus &status, const QString &relativePath);
};

} // namespace Waypoint

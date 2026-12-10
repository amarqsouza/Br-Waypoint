#pragma once

#include "parsers/statusparser.h"
#include "runner/gitcommand.h"

#include <QList>

namespace Waypoint
{

/** A file in conflict after "Receber" (specs.md, seção 7.4). */
struct ConflictEntry {
    enum class Kind {
        BothModified, ///< UU
        BothAdded, ///< AA
        DeletedByUs, ///< DU: removed here, changed on the server
        DeletedByThem, ///< UD: changed here, removed on the server
        BothDeleted, ///< DD
        AddedByUs, ///< AU
        AddedByThem, ///< UA
    };

    Kind kind = Kind::BothModified;
    QString path;
    QByteArray rawPath;
    bool symlink = false;

    /// Both sides have content to merge: the merge tool can open it. For a
    /// removal or a symbolic link, git mergetool would ask on a terminal, so
    /// the screen offers "Manter" / "Remover" instead.
    bool canUseMergeTool() const;
    /// "Manter o arquivo" makes sense (some version exists on disk).
    bool canKeep() const;
};

QList<ConflictEntry> conflictsFrom(const RepositoryStatus &status);

/** What waits to be finished in a repository (seções 6.4 e 7.4). */
enum class PendingOperation {
    None,
    /// .git/MERGE_HEAD: a merge stopped with conflicts.
    Merge,
    /// .git/rebase-merge or rebase-apply: a rebase (advanced mode) stopped.
    Rebase,
};

/// Read from the files of @p gitDir (the absolute git directory of the work tree).
PendingOperation pendingOperation(const QString &gitDir);

class ConflictOperations
{
public:
    /// "Marcar como resolvido" and "Manter o arquivo": `git add -- <file>`.
    static GitCommand markResolved(const QByteArray &rawPath);
    /// "Remover o arquivo": `git rm -- <file>`.
    static GitCommand remove(const QByteArray &rawPath);
    /// "Concluir mesclagem": `git commit --no-edit`, with git's own message.
    static GitCommand finishMerge();
    /// "Cancelar mesclagem": `git merge --abort`.
    static GitCommand abortMerge();
    /// "Continuar rebase": `git rebase --continue`, keeping each description (no editor).
    static GitCommand continueRebase();
    /// "Cancelar rebase": `git rebase --abort`, back to before receiving.
    static GitCommand abortRebase();
    /// `git rev-parse --absolute-git-dir`, for pendingOperation().
    static GitCommand gitDirQuery();
};

} // namespace Waypoint

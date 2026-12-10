#include "conflicts.h"

#include <QFileInfo>

namespace Waypoint
{

bool ConflictEntry::canUseMergeTool() const
{
    return !symlink && (kind == Kind::BothModified || kind == Kind::BothAdded);
}

bool ConflictEntry::canKeep() const
{
    return kind != Kind::BothDeleted;
}

QList<ConflictEntry> conflictsFrom(const RepositoryStatus &status)
{
    QList<ConflictEntry> conflicts;
    for (const StatusEntry &entry : status.entries) {
        if (!entry.isConflicted()) {
            continue;
        }
        ConflictEntry conflict;
        conflict.path = entry.path;
        conflict.rawPath = entry.rawPath;
        conflict.symlink = entry.symlink;
        QByteArray xy;
        xy.append(entry.index).append(entry.workTree);
        if (xy == "AA") {
            conflict.kind = ConflictEntry::Kind::BothAdded;
        } else if (xy == "DU") {
            conflict.kind = ConflictEntry::Kind::DeletedByUs;
        } else if (xy == "UD") {
            conflict.kind = ConflictEntry::Kind::DeletedByThem;
        } else if (xy == "DD") {
            conflict.kind = ConflictEntry::Kind::BothDeleted;
        } else if (xy == "AU") {
            conflict.kind = ConflictEntry::Kind::AddedByUs;
        } else if (xy == "UA") {
            conflict.kind = ConflictEntry::Kind::AddedByThem;
        } else {
            conflict.kind = ConflictEntry::Kind::BothModified;
        }
        conflicts << conflict;
    }
    return conflicts;
}

GitCommand ConflictOperations::markResolved(const QByteArray &rawPath)
{
    return GitCommand::user({QStringLiteral("--literal-pathspecs"), QStringLiteral("add"), QStringLiteral("--"), QString::fromUtf8(rawPath)}).writing();
}

GitCommand ConflictOperations::remove(const QByteArray &rawPath)
{
    return GitCommand::user({QStringLiteral("--literal-pathspecs"), QStringLiteral("rm"), QStringLiteral("-q"), QStringLiteral("--"), QString::fromUtf8(rawPath)}).writing();
}

GitCommand ConflictOperations::finishMerge()
{
    return GitCommand::user({QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("--no-edit")}).writing();
}

GitCommand ConflictOperations::abortMerge()
{
    return GitCommand::user({QStringLiteral("merge"), QStringLiteral("--abort")}).writing();
}

PendingOperation pendingOperation(const QString &gitDir)
{
    if (gitDir.isEmpty()) {
        return PendingOperation::None;
    }
    if (QFileInfo::exists(gitDir + QStringLiteral("/rebase-merge")) || QFileInfo::exists(gitDir + QStringLiteral("/rebase-apply"))) {
        return PendingOperation::Rebase;
    }
    if (QFileInfo::exists(gitDir + QStringLiteral("/MERGE_HEAD"))) {
        return PendingOperation::Merge;
    }
    return PendingOperation::None;
}

GitCommand ConflictOperations::continueRebase()
{
    return GitCommand::user({QStringLiteral("rebase"), QStringLiteral("--continue")}).writing();
}

GitCommand ConflictOperations::abortRebase()
{
    return GitCommand::user({QStringLiteral("rebase"), QStringLiteral("--abort")}).writing();
}

GitCommand ConflictOperations::gitDirQuery()
{
    return GitCommand::automatic({QStringLiteral("rev-parse"), QStringLiteral("--absolute-git-dir")});
}

} // namespace Waypoint

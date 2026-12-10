#include "discard.h"

#include <QFileInfo>

namespace Waypoint
{

DiscardPlan DiscardOperation::plan(const QString &repositoryRoot, const QList<StatusEntry> &entries, bool repositoryHasCommits)
{
    DiscardPlan plan;
    plan.noCommits = !repositoryHasCommits;
    for (const StatusEntry &entry : entries) {
        if (entry.isIgnored()) {
            continue;
        }
        if (entry.isConflicted() || entry.submodule) {
            plan.skipped << entry.path;
            continue;
        }
        QString relative = entry.path;
        if (relative.endsWith(QLatin1Char('/'))) {
            relative.chop(1);
        }
        const QString absolute = repositoryRoot + QLatin1Char('/') + relative;
        const QFileInfo onDisk(absolute);
        const bool exists = onDisk.exists() || onDisk.isSymLink();

        if (entry.isUntracked()) {
            // Never recorded: the file itself goes to the Trash.
            if (exists) {
                plan.toTrash << absolute;
            }
            continue;
        }
        if (exists) {
            plan.toTrash << absolute;
        }
        if (!repositoryHasCommits) {
            // Nothing recorded to go back to: the file leaves the staging area only.
            plan.toRestore << entry.rawPath;
            continue;
        }
        plan.toRestore << entry.rawPath;
        if (!entry.rawOriginalPath.isEmpty()) {
            plan.toRestore << entry.rawOriginalPath; // a rename: the old file comes back too
        }
    }
    plan.toTrash.removeDuplicates();
    return plan;
}

QList<GitCommand> DiscardOperation::restoreCommands(const DiscardPlan &plan)
{
    if (plan.toRestore.isEmpty()) {
        return {};
    }
    QByteArray pathspecs;
    for (const QByteArray &path : plan.toRestore) {
        pathspecs += path;
        pathspecs += '\0';
    }
    // In a repository without commits there is no HEAD to restore from:
    // `git rm --cached` takes the files out of the staging area instead.
    if (plan.noCommits) {
        return {GitCommand::user({QStringLiteral("--literal-pathspecs"),
                                  QStringLiteral("rm"),
                                  QStringLiteral("--cached"),
                                  QStringLiteral("-r"),
                                  QStringLiteral("-q"),
                                  QStringLiteral("--ignore-unmatch"),
                                  QStringLiteral("--pathspec-from-file=-"),
                                  QStringLiteral("--pathspec-file-nul")})
                    .withInput(pathspecs)
                    .writing()};
    }
    return {GitCommand::user({QStringLiteral("--literal-pathspecs"),
                              QStringLiteral("restore"),
                              QStringLiteral("--staged"),
                              QStringLiteral("--worktree"),
                              QStringLiteral("--pathspec-from-file=-"),
                              QStringLiteral("--pathspec-file-nul")})
                .withInput(pathspecs)
                .writing()};
}

QList<StatusEntry> DiscardOperation::entriesUnder(const RepositoryStatus &status, const QString &relativePath)
{
    QString prefix = relativePath;
    while (prefix.endsWith(QLatin1Char('/'))) {
        prefix.chop(1);
    }
    QList<StatusEntry> entries;
    for (const StatusEntry &entry : status.entries) {
        QString path = entry.path;
        if (path.endsWith(QLatin1Char('/'))) {
            path.chop(1);
        }
        if (prefix.isEmpty() || path == prefix || path.startsWith(prefix + QLatin1Char('/'))
            || (!entry.originalPath.isEmpty() && (entry.originalPath == prefix || entry.originalPath.startsWith(prefix + QLatin1Char('/'))))) {
            entries << entry;
        }
    }
    return entries;
}

} // namespace Waypoint

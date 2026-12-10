#pragma once

#include "parsers/logparser.h"
#include "runner/gitcommand.h"

#include <QHash>
#include <QList>

namespace Waypoint
{

/** A file changed by a commit. */
struct CommitFile {
    /// 'A', 'M', 'D', 'R', 'C', 'T'...
    char status = 'M';
    QString path;
    QByteArray rawPath;
    /// For a rename or copy: the previous path.
    QString oldPath;
    QByteArray rawOldPath;
};

/** A commit of the history, with the files it changed. */
struct HistoryEntry {
    CommitInfo commit;
    QList<CommitFile> files;

    bool isMerge() const
    {
        return commit.parents.size() > 1;
    }
};

/**
 * The history (specs.md, seção 7.5), loaded in pages so a large repository
 * does not hang: one `git log` with the commits' fields and another, with
 * the same arguments, with the files of each commit (-z --name-status). A
 * merge lists no files.
 */
class HistoryOperation
{
public:
    static constexpr int pageSize = 100;

    /// @p path limits the history to one file or folder; files are followed across renames.
    static QList<GitCommand> pageCommands(int skip, const QString &path = QString(), bool isFile = false);
    static QList<HistoryEntry> parsePage(const GitResult &commits, const GitResult &files);

    /// Files of each commit, by hash, from `git log -z --format=%x00%H --name-status`.
    static QHash<QString, QList<CommitFile>> parseFileLists(const QByteArray &output);

    /**
     * "Restaurar esta versão do arquivo" (seção 7.7): the file as it was in
     * @p commit. The result is a pending change, which can still be discarded.
     */
    static GitCommand restoreCommand(const QString &commit, const QByteArray &rawPath);
};

} // namespace Waypoint

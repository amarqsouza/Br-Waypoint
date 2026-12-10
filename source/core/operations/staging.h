#pragma once

#include "runner/gitcommand.h"

#include <QByteArray>
#include <QList>

namespace Waypoint
{

/**
 * The explicit staging area of the advanced mode (specs.md, seção 6.4):
 * prepare and unprepare files one by one. The paths go on the standard
 * input, NUL-separated, as in CommitOperation.
 */
class StagingOperation
{
public:
    /// "Preparar": `git add -A` of the paths, removals included.
    static GitCommand stage(const QList<QByteArray> &paths);
    /// "Despreparar": `git reset -q` of the paths; works before the first commit and for untracked files.
    static GitCommand unstage(const QList<QByteArray> &paths);
};

} // namespace Waypoint

#pragma once

#include "runner/gitcommand.h"

#include <QString>

namespace Waypoint
{

/**
 * "Ignorar" (specs.md, seção 7.8): a line added to the .gitignore at the root
 * of the repository. Reads and writes that file only; runs no program.
 */
class GitIgnore
{
public:
    /// "/path" for exactly this file, "/path/" for this folder; special characters escaped.
    /// Empty when the name cannot be written in a .gitignore (a line break).
    static QString patternForPath(const QString &relativePath, bool isDirectory);
    /// "*.ext" for every file with the same extension; empty when there is none.
    static QString patternForExtension(const QString &fileName);
    static QString escape(const QString &text);

    /// Adds @p pattern as a line of @p gitignorePath (created if needed),
    /// unless it is already there.
    static bool append(const QString &gitignorePath, const QString &pattern, QString *error = nullptr);

    /// Whether git tracks something at @p rawPath: exit 0 with output means yes.
    static GitCommand trackedQuery(const QByteArray &rawPath);
    /// `git rm --cached`: git stops tracking it, and the file stays on disk.
    static GitCommand stopTrackingCommand(const QByteArray &rawPath);
};

} // namespace Waypoint

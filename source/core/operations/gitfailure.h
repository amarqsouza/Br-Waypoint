#pragma once

#include "runner/gitcommand.h"

#include <QString>

namespace Waypoint
{

/**
 * Why a git command failed, for the messages of specs.md, seção 9. Read
 * from the exit code and from stable markers of git's output, which is in
 * English because of LC_ALL=C.UTF-8 (seção 5.2). Free text is read only
 * where git has no machine format.
 */
enum class GitFailure {
    None,
    /// Another program holds index.lock: never delete it, just try again later.
    IndexLocked,
    DubiousOwnership,
    /// The server refused a file over its size limit (GitHub: 100 MB).
    LargeFileRefused,
    /// The repository does not exist on the server, or the user has no access to it.
    RepositoryNotFound,
    AuthenticationFailed,
    /// No network, or the server cannot be reached.
    NetworkUnreachable,
    /// The selection holds no change any more.
    NothingToCommit,
    IdentityUnknown,
    /// The external merge or comparison tool is not installed.
    ToolMissing,
    /// Anything else: show git's own message in "Detalhes".
    Other,
};

GitFailure classifyFailure(const GitResult &result);

/// For LargeFileRefused: the file the server named, when it did.
QString refusedFilePath(const QByteArray &standardError);

/// The lines the server sent ("remote: ..."), without the prefix.
QString serverMessage(const QByteArray &standardError);

} // namespace Waypoint

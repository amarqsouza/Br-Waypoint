#include "staging.h"

#include "operations/commitoperation.h"

namespace Waypoint
{

GitCommand StagingOperation::stage(const QList<QByteArray> &paths)
{
    return GitCommand::user({QStringLiteral("--literal-pathspecs"),
                             QStringLiteral("add"),
                             QStringLiteral("-A"),
                             QStringLiteral("--pathspec-from-file=-"),
                             QStringLiteral("--pathspec-file-nul")})
        .withInput(CommitOperation::pathspecInput(paths))
        .writing();
}

GitCommand StagingOperation::unstage(const QList<QByteArray> &paths)
{
    return GitCommand::user({QStringLiteral("--literal-pathspecs"),
                             QStringLiteral("reset"),
                             QStringLiteral("-q"),
                             QStringLiteral("--pathspec-from-file=-"),
                             QStringLiteral("--pathspec-file-nul")})
        .withInput(CommitOperation::pathspecInput(paths))
        .writing();
}

} // namespace Waypoint

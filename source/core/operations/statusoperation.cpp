#include "statusoperation.h"

namespace Waypoint
{

GitCommand StatusOperation::command()
{
    return command(Options{});
}

GitCommand StatusOperation::command(const Options &options)
{
    QStringList arguments{
        QStringLiteral("status"),
        QStringLiteral("--porcelain=v2"),
        QStringLiteral("--branch"),
        QStringLiteral("-z"),
        options.untrackedAll ? QStringLiteral("--untracked-files=all") : QStringLiteral("--untracked-files=normal"),
    };
    if (options.includeIgnored) {
        arguments << QStringLiteral("--ignored=matching");
    }
    if (options.origin == GitCommand::Origin::Automatic) {
        arguments << QStringLiteral("--ignore-submodules=dirty");
    }

    GitCommand command;
    command.arguments = arguments;
    command.origin = options.origin;
    command.readsFileContents = true;
    return command;
}

RepositoryStatus StatusOperation::parse(const GitResult &result)
{
    if (!result.ok) {
        return {};
    }
    return parseStatusPorcelainV2(result.standardOutput);
}

} // namespace Waypoint

#pragma once

#include "parsers/statusparser.h"
#include "runner/gitcommand.h"

namespace Waypoint
{

/**
 * State of the files of a repository: `git status --porcelain=v2 --branch -z`.
 *
 * The automatic variant (background status, specs.md, P9) also skips the
 * work tree of submodules (--ignore-submodules=dirty): otherwise git would
 * run inside each submodule with that submodule's configuration. The state
 * of a submodule is read when the user enters it.
 */
class StatusOperation
{
public:
    struct Options {
        GitCommand::Origin origin = GitCommand::Origin::Automatic;
        /// Also list ignored paths; an ignored folder is listed once, not its contents.
        bool includeIgnored = true;
        /// List every untracked file, instead of an untracked folder once
        /// (the file list of the "Enviar" dialog).
        bool untrackedAll = false;
    };

    static GitCommand command(const Options &options);
    static GitCommand command();
    /// An invalid status (valid == false) when the command failed.
    static RepositoryStatus parse(const GitResult &result);
};

} // namespace Waypoint

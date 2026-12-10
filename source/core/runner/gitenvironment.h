#pragma once

#include <QByteArray>
#include <QProcessEnvironment>
#include <QStringList>

namespace Waypoint
{

/**
 * Environment of every git process (specs.md, seção 5.2):
 *  - LC_ALL=C.UTF-8, without LANGUAGE: output that can be parsed;
 *  - GIT_TERMINAL_PROMPT=0: git never asks on a terminal;
 *  - GIT_ASKPASS/SSH_ASKPASS=ksshaskpass, SSH_ASKPASS_REQUIRE=prefer (seção 8);
 *  - GIT_EDITOR=":" and GIT_MERGE_AUTOEDIT=no: git never opens an editor;
 *  - GIT_OPTIONAL_LOCKS=0 for automatic commands;
 *  - no variables that point git at another repository or inject
 *    configuration, such as those a git hook would leave behind.
 */
QProcessEnvironment gitEnvironment(const QProcessEnvironment &base, bool automatic);

/**
 * P9: from the output of `git config --null --show-scope --get-regexp ^filter\.`,
 * the names of the filters that the repository itself defines (local or
 * worktree scope, including files it includes). Filters of the user's own
 * configuration (global, system) are trusted and keep running.
 */
QStringList repositoryFilterNames(const QByteArray &configOutput);

/// The `-c` options that turn the given filters into no-ops.
QStringList filterNeutralizingOptions(const QStringList &filterNames);

/// The query whose output repositoryFilterNames() reads.
QStringList filterQueryArguments();

} // namespace Waypoint

#pragma once

#include <QByteArray>
#include <QStringList>
#include <QVersionNumber>

namespace Waypoint
{

/**
 * Lowest Git version the app accepts: the highest one required by the
 * commands it runs (specs.md, seção 5.2). `git init -b` needs 2.28,
 * `git add --pathspec-from-file` 2.25, `git restore` 2.23 and
 * `--porcelain=v2` 2.11.
 */
inline const QVersionNumber minimumGitVersion{2, 28, 0};

/**
 * Parses the output of `git --version`, such as "git version 2.47.3".
 * Returns a null version when the output is not recognized.
 */
QVersionNumber parseGitVersion(const QByteArray &output);

/** True when @p version is known and not older than minimumGitVersion. */
bool isSupportedGitVersion(const QVersionNumber &version);

/** Arguments of the initial check, run without a repository: `git --version`. */
QStringList gitVersionArguments();

} // namespace Waypoint

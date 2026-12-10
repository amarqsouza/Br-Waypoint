#pragma once

#include <QString>
#include <QStringList>

#include <atomic>

namespace Waypoint
{

/**
 * Looks for repositories under @p folder, down to @p depth levels below it
 * (specs.md, seção 6.1, "Procurar repositórios em uma pasta…"). A folder is
 * a repository when it has a `.git` folder or file. It does not look inside
 * the repositories it finds, nor in hidden folders, nor through symbolic
 * links. Reads the file system only; runs no program.
 *
 * Meant for a worker thread: @p cancel stops it early.
 */
QStringList findRepositories(const QString &folder, int depth, const std::atomic<bool> *cancel = nullptr);

} // namespace Waypoint

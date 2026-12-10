#pragma once

#include <QString>
#include <QStringList>

#include <functional>

class QWidget;

namespace Waypoint
{

/**
 * Moves files to the KDE Trash (KIO::trash), from where they can be
 * recovered (specs.md, P8): Br Waypoint never deletes anything for good.
 * @p done gets false and KIO's message when the Trash refused.
 */
void moveToTrash(const QStringList &paths, QWidget *window, std::function<void(bool ok, const QString &error)> done);

} // namespace Waypoint

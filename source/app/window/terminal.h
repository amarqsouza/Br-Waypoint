#pragma once

#include <QString>

class QWidget;

namespace Waypoint
{

/**
 * "Abrir terminal aqui" (specs.md, seção 7.9): the default terminal of KDE
 * (KTerminalLauncherJob) in @p folder.
 */
void openTerminal(const QString &folder, QWidget *window);

} // namespace Waypoint

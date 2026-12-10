#include "terminal.h"

#include <KIO/JobUiDelegateFactory>
#include <KTerminalLauncherJob>

#include <QFileInfo>
#include <QWidget>

namespace Waypoint
{

void openTerminal(const QString &folder, QWidget *window)
{
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
        return;
    }
    auto *job = new KTerminalLauncherJob(QString(), window);
    job->setWorkingDirectory(folder);
    job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, window));
    job->start();
}

} // namespace Waypoint

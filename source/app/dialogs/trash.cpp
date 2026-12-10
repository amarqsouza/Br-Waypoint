#include "trash.h"

#include <KIO/CopyJob>
#include <KJobWidgets>

#include <QList>
#include <QUrl>

namespace Waypoint
{

void moveToTrash(const QStringList &paths, QWidget *window, std::function<void(bool, const QString &)> done)
{
    if (paths.isEmpty()) {
        done(true, QString());
        return;
    }
    QList<QUrl> urls;
    for (const QString &path : paths) {
        urls << QUrl::fromLocalFile(path);
    }
    KIO::CopyJob *job = KIO::trash(urls);
    if (window) {
        KJobWidgets::setWindow(job, window);
    }
    QObject::connect(job, &KJob::result, job, [done = std::move(done)](KJob *finished) {
        done(finished->error() == 0, finished->errorString());
    });
    job->start();
}

} // namespace Waypoint

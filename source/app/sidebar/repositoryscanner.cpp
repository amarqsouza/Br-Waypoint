#include "repositoryscanner.h"

#include <QCollator>
#include <QDir>
#include <QFileInfo>
#include <QQueue>

#include <algorithm>

namespace Waypoint
{

namespace
{
bool isRepository(const QString &path)
{
    const QFileInfo dotGit(path + QStringLiteral("/.git"));
    return dotGit.exists() && (dotGit.isDir() || dotGit.isFile());
}
} // namespace

QStringList findRepositories(const QString &folder, int depth, const std::atomic<bool> *cancel)
{
    QStringList found;
    const QFileInfo start(folder);
    if (!start.isDir()) {
        return found;
    }

    // Breadth first, so shallow repositories come before deep ones.
    QQueue<QPair<QString, int>> pending;
    pending.enqueue({start.canonicalFilePath(), 0});
    while (!pending.isEmpty()) {
        if (cancel && cancel->load()) {
            break;
        }
        const auto [path, level] = pending.dequeue();
        if (isRepository(path)) {
            found.append(path);
            continue; // not inside a repository
        }
        if (level >= depth) {
            continue;
        }
        const QFileInfoList children = QDir(path).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
        for (const QFileInfo &child : children) {
            pending.enqueue({child.absoluteFilePath(), level + 1});
        }
    }

    QCollator collator;
    collator.setNumericMode(true);
    std::sort(found.begin(), found.end(), [&collator](const QString &a, const QString &b) {
        return collator.compare(a, b) < 0;
    });
    return found;
}

} // namespace Waypoint

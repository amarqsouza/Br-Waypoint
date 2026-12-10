#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace Waypoint
{

/** One commit ("registro") of the history. */
struct CommitInfo {
    QString hash;
    QStringList parents;
    QString authorName;
    QString authorEmail;
    QDateTime authorDate;
    /// First line of the description (title).
    QString subject;
    /// The rest of the description, without trailing blank lines.
    QString body;
};

/**
 * Arguments of `git log` in the format that parseLog() reads: fields
 * separated by NUL and commits separated by NUL (-z). A commit message never
 * contains NUL, so the split is exact.
 *
 * @param skip and @param count load the history in pages (specs.md, seção 7.5).
 * @param path limits it to one file; @param follow keeps following it across renames.
 */
QStringList logArguments(int skip, int count, const QString &path = QString(), bool follow = false);

QList<CommitInfo> parseLog(const QByteArray &output);

} // namespace Waypoint

#include "history.h"

#include <QFile>
#include <QRegularExpression>

namespace Waypoint
{

QList<GitCommand> HistoryOperation::pageCommands(int skip, const QString &path, bool isFile)
{
    const bool follow = !path.isEmpty() && isFile;
    QStringList files{QStringLiteral("log"),
                      QStringLiteral("-z"),
                      QStringLiteral("--no-show-signature"),
                      QStringLiteral("--format=%x00%H"),
                      QStringLiteral("--name-status"),
                      QStringLiteral("-M"),
                      QStringLiteral("--skip=%1").arg(skip),
                      QStringLiteral("--max-count=%1").arg(pageSize)};
    if (follow) {
        files << QStringLiteral("--follow");
    }
    if (!path.isEmpty()) {
        files << QStringLiteral("--") << path;
    }
    // The history is read when the user asks, but it reads no file content:
    // automatic commands, without locks.
    return {GitCommand::automatic(QStringList{QStringLiteral("--literal-pathspecs")} + logArguments(skip, pageSize, path, follow)),
            GitCommand::automatic(QStringList{QStringLiteral("--literal-pathspecs")} + files)};
}

QHash<QString, QList<CommitFile>> HistoryOperation::parseFileLists(const QByteArray &output)
{
    // NUL <hash> NUL LF <status> NUL <path> NUL [<new path> NUL] ... NUL <hash> ...
    // A commit starts after an empty field; paths are never empty.
    static const QRegularExpression hashPattern(QStringLiteral("^[0-9a-f]{40,64}$"));
    QHash<QString, QList<CommitFile>> lists;
    const QList<QByteArray> fields = output.split('\0');
    QString current;
    bool expectHash = true;
    for (qsizetype i = 0; i < fields.size(); ++i) {
        QByteArray field = fields.at(i);
        if (field.isEmpty()) {
            expectHash = true;
            continue;
        }
        if (expectHash) {
            expectHash = false;
            const QString candidate = QString::fromLatin1(field);
            if (hashPattern.match(candidate).hasMatch()) {
                current = candidate;
                lists.insert(current, {});
                continue;
            }
        }
        if (current.isEmpty()) {
            continue;
        }
        while (field.startsWith('\n')) {
            field.remove(0, 1);
        }
        if (field.isEmpty()) {
            continue;
        }
        CommitFile file;
        file.status = field.at(0);
        const bool twoPaths = file.status == 'R' || file.status == 'C';
        if (i + 1 >= fields.size()) {
            break;
        }
        if (twoPaths) {
            if (i + 2 >= fields.size()) {
                break;
            }
            file.rawOldPath = fields.at(i + 1);
            file.oldPath = QFile::decodeName(file.rawOldPath);
            file.rawPath = fields.at(i + 2);
            i += 2;
        } else {
            file.rawPath = fields.at(i + 1);
            i += 1;
        }
        file.path = QFile::decodeName(file.rawPath);
        lists[current].append(file);
    }
    return lists;
}

QList<HistoryEntry> HistoryOperation::parsePage(const GitResult &commits, const GitResult &files)
{
    const QList<CommitInfo> infos = parseLog(commits.standardOutput);
    const QHash<QString, QList<CommitFile>> lists = parseFileLists(files.standardOutput);
    QList<HistoryEntry> entries;
    entries.reserve(infos.size());
    for (const CommitInfo &info : infos) {
        entries.append({info, lists.value(info.hash)});
    }
    return entries;
}

GitCommand HistoryOperation::restoreCommand(const QString &commit, const QByteArray &rawPath)
{
    return GitCommand::user(
               {QStringLiteral("--literal-pathspecs"), QStringLiteral("restore"), QStringLiteral("--source=") + commit, QStringLiteral("--"), QFile::decodeName(rawPath)})
        .writing();
}

} // namespace Waypoint

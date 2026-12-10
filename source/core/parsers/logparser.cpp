#include "logparser.h"

namespace Waypoint
{

namespace
{
// hash, parents, author name, author email, author date, subject, body
constexpr int fieldCount = 7;

QString trimTrailingWhitespace(const QString &text)
{
    qsizetype end = text.size();
    while (end > 0 && text.at(end - 1).isSpace()) {
        --end;
    }
    return text.left(end);
}
} // namespace

QStringList logArguments(int skip, int count, const QString &path, bool follow)
{
    QStringList arguments{
        QStringLiteral("log"),
        QStringLiteral("-z"),
        QStringLiteral("--no-show-signature"),
        QStringLiteral("--format=%H%x00%P%x00%an%x00%ae%x00%at%x00%s%x00%b"),
        QStringLiteral("--skip=%1").arg(skip),
        QStringLiteral("--max-count=%1").arg(count),
    };
    if (follow) {
        arguments << QStringLiteral("--follow");
    }
    if (!path.isEmpty()) {
        arguments << QStringLiteral("--") << path;
    }
    return arguments;
}

QList<CommitInfo> parseLog(const QByteArray &output)
{
    QList<CommitInfo> commits;
    if (output.isEmpty()) {
        return commits;
    }

    QList<QByteArray> fields = output.split('\0');
    // -z may end the output with a NUL, which leaves one empty field behind.
    if (fields.size() % fieldCount == 1 && fields.constLast().isEmpty()) {
        fields.removeLast();
    }

    for (qsizetype i = 0; i + fieldCount <= fields.size(); i += fieldCount) {
        CommitInfo commit;
        commit.hash = QString::fromLatin1(fields.at(i));
        const QByteArray parents = fields.at(i + 1).trimmed();
        if (!parents.isEmpty()) {
            for (const QByteArray &parent : parents.split(' ')) {
                commit.parents.append(QString::fromLatin1(parent));
            }
        }
        commit.authorName = QString::fromUtf8(fields.at(i + 2));
        commit.authorEmail = QString::fromUtf8(fields.at(i + 3));
        commit.authorDate = QDateTime::fromSecsSinceEpoch(fields.at(i + 4).toLongLong());
        commit.subject = QString::fromUtf8(fields.at(i + 5));
        commit.body = trimTrailingWhitespace(QString::fromUtf8(fields.at(i + 6)));
        commits.append(commit);
    }
    return commits;
}

} // namespace Waypoint

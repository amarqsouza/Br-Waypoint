#include "gitignore.h"

#include <QFile>
#include <QSaveFile>

namespace Waypoint
{

QString GitIgnore::escape(const QString &text)
{
    QString escaped;
    for (const QChar c : text) {
        // Wildcards and the escape character itself.
        if (c == QLatin1Char('*') || c == QLatin1Char('?') || c == QLatin1Char('[') || c == QLatin1Char('\\')) {
            escaped += QLatin1Char('\\');
        }
        escaped += c;
    }
    // Trailing spaces are dropped by git unless escaped.
    qsizetype end = escaped.size();
    QString tail;
    while (end > 0 && escaped.at(end - 1) == QLatin1Char(' ')) {
        tail += QStringLiteral("\\ ");
        --end;
    }
    return escaped.left(end) + tail;
}

QString GitIgnore::patternForPath(const QString &relativePath, bool isDirectory)
{
    QString path = relativePath;
    while (path.endsWith(QLatin1Char('/'))) {
        path.chop(1);
    }
    if (path.isEmpty() || path.contains(QLatin1Char('\n')) || path.contains(QLatin1Char('\r'))) {
        return {};
    }
    // The leading "/" anchors it at the root: this path only, not any file of the same name.
    return QLatin1Char('/') + escape(path) + (isDirectory ? QStringLiteral("/") : QString());
}

QString GitIgnore::patternForExtension(const QString &fileName)
{
    const QString name = fileName.section(QLatin1Char('/'), -1);
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot == name.size() - 1 || name.contains(QLatin1Char('\n'))) {
        return {};
    }
    return QStringLiteral("*.") + escape(name.mid(dot + 1));
}

bool GitIgnore::append(const QString &gitignorePath, const QString &pattern, QString *error)
{
    if (pattern.isEmpty()) {
        if (error) {
            *error = QStringLiteral("empty pattern");
        }
        return false;
    }
    QByteArray content;
    QFile current(gitignorePath);
    if (current.exists()) {
        if (!current.open(QIODevice::ReadOnly)) {
            if (error) {
                *error = current.errorString();
            }
            return false;
        }
        content = current.readAll();
        current.close();
    }
    const QByteArray line = pattern.toUtf8();
    for (const QByteArray &existing : content.split('\n')) {
        if (existing.trimmed() == line) {
            return true; // already there
        }
    }
    if (!content.isEmpty() && !content.endsWith('\n')) {
        content += '\n';
    }
    content += line + '\n';

    // Written whole or not at all.
    QSaveFile file(gitignorePath);
    if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size() || !file.commit()) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    return true;
}

GitCommand GitIgnore::trackedQuery(const QByteArray &rawPath)
{
    return GitCommand::automatic({QStringLiteral("--literal-pathspecs"), QStringLiteral("ls-files"), QStringLiteral("-z"), QStringLiteral("--"), QFile::decodeName(rawPath)});
}

GitCommand GitIgnore::stopTrackingCommand(const QByteArray &rawPath)
{
    // -f: without it git refuses when the staged version differs from both the
    // file and the last commit (a file changed again after staging, or after
    // undoing the first commit). --cached only touches the index: the file on
    // disk stays exactly as it is.
    return GitCommand::user({QStringLiteral("--literal-pathspecs"),
                             QStringLiteral("rm"),
                             QStringLiteral("--cached"),
                             QStringLiteral("-f"),
                             QStringLiteral("-r"),
                             QStringLiteral("-q"),
                             QStringLiteral("--"),
                             QFile::decodeName(rawPath)})
        .writing();
}

} // namespace Waypoint

#include "identities.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

namespace Waypoint
{

namespace
{
QString includeKey(const QString &folder)
{
    // The trailing "/" makes it match the folder and everything under it.
    QString clean = QDir::cleanPath(folder);
    if (!clean.endsWith(QLatin1Char('/'))) {
        clean += QLatin1Char('/');
    }
    return QStringLiteral("includeIf.gitdir:%1.path").arg(clean);
}
} // namespace

GitCommand Identities::readGlobal()
{
    return GitCommand::automatic({QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--get-regexp"), QStringLiteral("^user\\.(name|email)$")})
        .accepting({0, 1});
}

Identity Identities::parseIdentity(const GitResult &result)
{
    return IdentityOperation::parse(result, QProcessEnvironment());
}

QList<GitCommand> Identities::writeGlobal(const Identity &identity)
{
    return IdentityOperation::writeGlobalCommands(identity);
}

GitCommand Identities::listFolderIdentities()
{
    return GitCommand::automatic(
               {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--null"), QStringLiteral("--get-regexp"), QStringLiteral("^includeif\\.gitdir:.*\\.path$")})
        .accepting({0, 1});
}

QList<FolderIdentity> Identities::parseFolderIdentities(const GitResult &result)
{
    // <key> LF <value> NUL; the key keeps the folder's case: "includeif.gitdir:/home/a/Work/.path".
    QList<FolderIdentity> entries;
    for (const QByteArray &record : result.standardOutput.split('\0')) {
        const qsizetype newline = record.indexOf('\n');
        if (newline <= 0) {
            continue;
        }
        const QString key = QString::fromUtf8(record.left(newline));
        const QString value = QString::fromUtf8(record.mid(newline + 1));
        const QLatin1StringView prefix("includeif.gitdir:");
        const QLatin1StringView suffix(".path");
        if (!key.startsWith(prefix, Qt::CaseInsensitive) || !key.endsWith(suffix, Qt::CaseInsensitive)) {
            continue;
        }
        QString folder = key.mid(prefix.size(), key.size() - prefix.size() - suffix.size());
        while (folder.size() > 1 && folder.endsWith(QLatin1Char('/'))) {
            folder.chop(1);
        }
        FolderIdentity entry;
        entry.folder = folder;
        entry.file = value;
        entries << entry;
    }
    return entries;
}

GitCommand Identities::readFile(const QString &file)
{
    return GitCommand::automatic({QStringLiteral("config"), QStringLiteral("--file"), file, QStringLiteral("--get-regexp"), QStringLiteral("^user\\.(name|email)$")})
        .accepting({0, 1});
}

QList<GitCommand> Identities::writeFolderIdentity(const FolderIdentity &entry)
{
    return {
        GitCommand::user({QStringLiteral("config"), QStringLiteral("--file"), entry.file, QStringLiteral("--"), QStringLiteral("user.name"), entry.identity.name.trimmed()})
            .writing(),
        GitCommand::user({QStringLiteral("config"), QStringLiteral("--file"), entry.file, QStringLiteral("--"), QStringLiteral("user.email"), entry.identity.email.trimmed()})
            .writing(),
        GitCommand::user({QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--"), includeKey(entry.folder), entry.file}).writing(),
    };
}

bool Identities::prepareFile(const QString &file)
{
    return QDir().mkpath(QFileInfo(file).absolutePath());
}

GitCommand Identities::removeFolderIdentity(const QString &folder)
{
    // Exit 5: the entry was already gone.
    return GitCommand::user({QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--unset-all"), QStringLiteral("--"), includeKey(folder)})
        .writing()
        .accepting({0, 5});
}

QString Identities::suggestedFile(const QString &folder, const QString &homePath)
{
    QString name = QFileInfo(QDir::cleanPath(folder)).fileName().toLower();
    static const QRegularExpression unsafe(QStringLiteral("[^a-z0-9._-]+"));
    name.replace(unsafe, QStringLiteral("-"));
    if (name.isEmpty() || name == QLatin1String("-")) {
        name = QStringLiteral("pasta");
    }
    const QString directory = homePath + QStringLiteral("/.config/git");
    QString candidate = QStringLiteral("%1/identity-%2.gitconfig").arg(directory, name);
    for (int n = 2; QFileInfo::exists(candidate); ++n) {
        candidate = QStringLiteral("%1/identity-%2-%3.gitconfig").arg(directory, name).arg(n);
    }
    return candidate;
}

} // namespace Waypoint

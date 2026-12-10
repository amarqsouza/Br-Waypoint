#include "repositorysetup.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>

namespace Waypoint
{

GitCommand InitOperation::command()
{
    return GitCommand::user({QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("main")}).writing();
}

bool InitOperation::isProtectedFolder(const QString &path, const QString &homePath)
{
    const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    const QString home = QDir::cleanPath(homePath);
    if (clean == QLatin1String("/") || clean == home) {
        return true;
    }
    static const QStringList systemFolders{
        QStringLiteral("/bin"),
        QStringLiteral("/boot"),
        QStringLiteral("/dev"),
        QStringLiteral("/etc"),
        QStringLiteral("/home"),
        QStringLiteral("/lib"),
        QStringLiteral("/lib64"),
        QStringLiteral("/media"),
        QStringLiteral("/mnt"),
        QStringLiteral("/opt"),
        QStringLiteral("/proc"),
        QStringLiteral("/root"),
        QStringLiteral("/run"),
        QStringLiteral("/sbin"),
        QStringLiteral("/srv"),
        QStringLiteral("/sys"),
        QStringLiteral("/usr"),
        QStringLiteral("/var"),
    };
    for (const QString &system : systemFolders) {
        if (clean == system) {
            return true;
        }
        // Inside the system tree (but /home/<user>/..., /media/<user>/... are the user's).
        if (clean.startsWith(system + QLatin1Char('/')) && system != QLatin1String("/home") && system != QLatin1String("/media")
            && system != QLatin1String("/mnt") && system != QLatin1String("/srv") && system != QLatin1String("/opt")) {
            return true;
        }
    }
    return false;
}

GitCommand CloneOperation::command(const QString &address, const QString &folderName)
{
    return GitCommand::user({QStringLiteral("clone"), QStringLiteral("--progress"), QStringLiteral("--"), address, folderName}).writing().withProgress();
}

bool CloneOperation::canCloneInto(const QString &path)
{
    const QFileInfo info(path);
    if (!info.exists()) {
        return true;
    }
    return info.isDir() && QDir(path).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
}

GitCommand RemoteOperations::list()
{
    return GitCommand::automatic({QStringLiteral("remote")});
}

QStringList RemoteOperations::parseList(const GitResult &result)
{
    QStringList remotes;
    for (const QByteArray &line : result.standardOutput.split('\n')) {
        if (!line.trimmed().isEmpty()) {
            remotes << QString::fromUtf8(line.trimmed());
        }
    }
    return remotes;
}

GitCommand RemoteOperations::getUrl(const QString &remote)
{
    return GitCommand::automatic({QStringLiteral("remote"), QStringLiteral("get-url"), QStringLiteral("--"), remote});
}

GitCommand RemoteOperations::add(const QString &remote, const QString &address)
{
    return GitCommand::user({QStringLiteral("remote"), QStringLiteral("add"), remote, QStringLiteral("--"), address}).writing();
}

GitCommand RemoteOperations::setUrl(const QString &remote, const QString &address)
{
    return GitCommand::user({QStringLiteral("remote"), QStringLiteral("set-url"), remote, QStringLiteral("--"), address}).writing();
}

GitCommand RemoteOperations::connectionTest(const QString &address)
{
    return GitCommand::user({QStringLiteral("ls-remote"), QStringLiteral("--heads"), QStringLiteral("--"), address});
}

bool RemoteOperations::serverHasContent(const GitResult &result)
{
    return result.ok && !result.standardOutput.trimmed().isEmpty();
}

bool OwnServer::isValidHost(const QString &host)
{
    // [user@]host, nothing that ssh could read as an option or a second word.
    static const QRegularExpression pattern(QStringLiteral("^([A-Za-z0-9._-]+@)?[A-Za-z0-9][A-Za-z0-9.-]*$"));
    return pattern.match(host).hasMatch();
}

bool OwnServer::isValidPath(const QString &path)
{
    if (path.isEmpty() || path.startsWith(QLatin1Char('-'))) {
        return false;
    }
    for (const QChar c : path) {
        if (c.unicode() < 0x20 || c.unicode() == 0x7f) {
            return false;
        }
    }
    return true;
}

QString OwnServer::shellQuote(const QString &text)
{
    QString quoted = text;
    quoted.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + quoted + QLatin1Char('\'');
}

QStringList OwnServer::sshArguments(const QString &host, const QString &path)
{
    // The remote command is one quoted string for the server's shell.
    return {QStringLiteral("--"), host, QStringLiteral("git init --bare -q -- %1").arg(shellQuote(path))};
}

QString OwnServer::address(const QString &host, const QString &path)
{
    return host + QLatin1Char(':') + path;
}

QString ServicePages::gitHubNewRepository(const QString &name)
{
    return QStringLiteral("https://github.com/new?name=%1&visibility=private").arg(QString::fromLatin1(QUrl::toPercentEncoding(name)));
}

QString ServicePages::gitLabNewProject()
{
    return QStringLiteral("https://gitlab.com/projects/new");
}

QString ServicePages::tokenPage(const QString &service)
{
    if (service == QLatin1String("gitlab")) {
        return QStringLiteral("https://gitlab.com/-/user_settings/personal_access_tokens");
    }
    return QStringLiteral("https://github.com/settings/personal-access-tokens/new");
}

} // namespace Waypoint

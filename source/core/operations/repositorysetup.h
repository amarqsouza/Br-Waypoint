#pragma once

#include "runner/gitcommand.h"

#include <QString>
#include <QStringList>

namespace Waypoint
{

/** "Iniciar repositório aqui" (specs.md, seção 7.2.1). */
class InitOperation
{
public:
    /// `git init -b main`, run in the folder itself.
    static GitCommand command();
    /**
     * The home folder, the root and the system folders: a repository there
     * would show and offer to send everything under it. Refused in the
     * standard mode.
     */
    static bool isProtectedFolder(const QString &path, const QString &homePath);
};

/** "Clonar aqui" (seção 7.2.2). */
class CloneOperation
{
public:
    /// `git clone --progress -- <address> <folder>`, run in the parent folder.
    static GitCommand command(const QString &address, const QString &folderName);
    /// The folder can receive a clone: it does not exist yet, or is empty.
    static bool canCloneInto(const QString &path);
};

/** The server (remote) of a repository (seção 7.2.4, passos 5 e 6). */
class RemoteOperations
{
public:
    static GitCommand list();
    static QStringList parseList(const GitResult &result);
    static GitCommand getUrl(const QString &remote);
    static GitCommand add(const QString &remote, const QString &address);
    static GitCommand setUrl(const QString &remote, const QString &address);

    /// `git ls-remote --heads -- <address>`: the first contact with the server.
    static GitCommand connectionTest(const QString &address);
    /// After a successful connectionTest: does the server already have branches?
    static bool serverHasContent(const GitResult &result);
};

/**
 * "Servidor próprio" (seção 7.2.4): `ssh -- <host> git init --bare <path>`.
 * ssh joins the remote command into a string for the server's shell, so the
 * path is validated and quoted; the host is validated so it cannot become an
 * option of ssh (e.g. "-oProxyCommand=...").
 */
class OwnServer
{
public:
    static bool isValidHost(const QString &host);
    static bool isValidPath(const QString &path);
    static QString shellQuote(const QString &text);
    static QStringList sshArguments(const QString &host, const QString &path);
    /// The address to connect to afterwards: host:path.
    static QString address(const QString &host, const QString &path);
};

/** Pages of GitHub and GitLab opened in the browser (seções 7.2.4 e 8.2). */
class ServicePages
{
public:
    /**
     * GitHub's form for a new repository, filled with @p name and private
     * visibility (parameters documented by GitHub; seção 16, item 16).
     */
    static QString gitHubNewRepository(const QString &name);
    static QString gitLabNewProject();
    /// Where a token for HTTPS is created.
    static QString tokenPage(const QString &service);
};

} // namespace Waypoint

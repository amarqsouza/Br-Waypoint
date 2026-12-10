#pragma once

#include "operations/identity.h"
#include "runner/gitcommand.h"

#include <QList>
#include <QString>

namespace Waypoint
{

/** A different name and e-mail for one folder (specs.md, seção 8.1). */
struct FolderIdentity {
    /// The folder, absolute, without a trailing slash.
    QString folder;
    /// The file with user.name and user.email, included by ~/.gitconfig.
    QString file;
    Identity identity;
};

/**
 * The "Identidades" screen edits only Git's own files (seção 8.1): the
 * global name and e-mail in ~/.gitconfig and, for other folders,
 * `includeIf "gitdir:<pasta>/"` entries pointing to a file with another name
 * and e-mail. No database of its own.
 */
class Identities
{
public:
    static GitCommand readGlobal();
    static Identity parseIdentity(const GitResult &result);
    static QList<GitCommand> writeGlobal(const Identity &identity);

    /// The includeIf "gitdir:" entries of ~/.gitconfig, NUL-separated.
    static GitCommand listFolderIdentities();
    /// Folder and file of each entry; the identity itself is read with readFile().
    static QList<FolderIdentity> parseFolderIdentities(const GitResult &result);
    static GitCommand readFile(const QString &file);

    /// Writes the identity to @p file and points ~/.gitconfig to it for @p folder.
    /// Call prepareFile() first: git does not create the file's folder.
    static QList<GitCommand> writeFolderIdentity(const FolderIdentity &entry);
    /// Creates the folder of @p file (~/.config/git on a new system).
    static bool prepareFile(const QString &file);
    /// Removes the includeIf entry; the identity file itself is left as is.
    static GitCommand removeFolderIdentity(const QString &folder);

    /// ~/.config/git/identity-<folder name>.gitconfig, not yet used.
    static QString suggestedFile(const QString &folder, const QString &homePath);
};

} // namespace Waypoint

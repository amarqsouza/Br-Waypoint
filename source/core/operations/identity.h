#pragma once

#include "runner/gitcommand.h"

#include <QProcessEnvironment>
#include <QString>

namespace Waypoint
{

/** Name and e-mail that go into each commit (specs.md, seção 8.1). */
struct Identity {
    QString name;
    QString email;

    bool isComplete() const
    {
        return !name.isEmpty() && !email.isEmpty();
    }
};

class IdentityOperation
{
public:
    /// Reads user.name and user.email as git sees them in the repository
    /// (global, includeIf and local configuration).
    static GitCommand readCommand();
    /// Also counts GIT_AUTHOR_NAME / GIT_AUTHOR_EMAIL from @p environment.
    static Identity parse(const GitResult &result, const QProcessEnvironment &environment = QProcessEnvironment::systemEnvironment());

    /// Writes the identity to the global configuration (~/.gitconfig), like
    /// the first-use assistant (decided on 10/12/2026, specs.md, seção 7.3).
    static QList<GitCommand> writeGlobalCommands(const Identity &identity);

    static bool isValidName(const QString &name);
    static bool isValidEmail(const QString &email);
};

} // namespace Waypoint

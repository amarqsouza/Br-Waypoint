#include "identity.h"

#include <QRegularExpression>

namespace Waypoint
{

GitCommand IdentityOperation::readCommand()
{
    // Exit code 1 when neither is set.
    return GitCommand::automatic({QStringLiteral("config"), QStringLiteral("--get-regexp"), QStringLiteral("^user\\.(name|email)$")}).accepting({0, 1});
}

Identity IdentityOperation::parse(const GitResult &result, const QProcessEnvironment &environment)
{
    Identity identity;
    if (result.ok) {
        // "<key> <value>" per line; the last one wins, as in git.
        const QList<QByteArray> lines = result.standardOutput.split('\n');
        for (const QByteArray &line : lines) {
            const qsizetype space = line.indexOf(' ');
            if (space <= 0) {
                continue;
            }
            const QByteArray key = line.left(space);
            const QString value = QString::fromUtf8(line.mid(space + 1)).trimmed();
            if (key == "user.name") {
                identity.name = value;
            } else if (key == "user.email") {
                identity.email = value;
            }
        }
    }
    // The environment overrides the configuration, as in git.
    if (environment.contains(QStringLiteral("GIT_AUTHOR_NAME"))) {
        identity.name = environment.value(QStringLiteral("GIT_AUTHOR_NAME"));
    }
    if (environment.contains(QStringLiteral("GIT_AUTHOR_EMAIL"))) {
        identity.email = environment.value(QStringLiteral("GIT_AUTHOR_EMAIL"));
    }
    return identity;
}

QList<GitCommand> IdentityOperation::writeGlobalCommands(const Identity &identity)
{
    // "--" so a name that starts with "-" is a value, not an option.
    return {
        GitCommand::user({QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--"), QStringLiteral("user.name"), identity.name.trimmed()})
            .writing(),
        GitCommand::user({QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--"), QStringLiteral("user.email"), identity.email.trimmed()})
            .writing(),
    };
}

bool IdentityOperation::isValidName(const QString &name)
{
    const QString trimmed = name.trimmed();
    return !trimmed.isEmpty() && !trimmed.contains(QLatin1Char('\n')) && !trimmed.contains(QLatin1Char('<')) && !trimmed.contains(QLatin1Char('>'));
}

bool IdentityOperation::isValidEmail(const QString &email)
{
    static const QRegularExpression pattern(QStringLiteral("^[^@\\s<>]+@[^@\\s<>]+$"));
    return pattern.match(email.trimmed()).hasMatch();
}

} // namespace Waypoint

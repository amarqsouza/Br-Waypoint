#include "gitcommand.h"

#include <QRegularExpression>

namespace Waypoint
{

GitCommand GitCommand::user(const QStringList &arguments)
{
    GitCommand command;
    command.arguments = arguments;
    command.origin = Origin::User;
    return command;
}

GitCommand GitCommand::automatic(const QStringList &arguments)
{
    GitCommand command;
    command.arguments = arguments;
    command.origin = Origin::Automatic;
    return command;
}

GitCommand GitCommand::withInput(const QByteArray &input) const
{
    GitCommand copy = *this;
    copy.standardInput = input;
    return copy;
}

GitCommand GitCommand::writing() const
{
    GitCommand copy = *this;
    copy.writes = true;
    return copy;
}

GitCommand GitCommand::readingFileContents() const
{
    GitCommand copy = *this;
    copy.readsFileContents = true;
    return copy;
}

GitCommand GitCommand::withProgress() const
{
    GitCommand copy = *this;
    copy.reportsProgress = true;
    return copy;
}

GitCommand GitCommand::accepting(const QList<int> &exitCodes) const
{
    GitCommand copy = *this;
    copy.acceptedExitCodes = exitCodes;
    return copy;
}

bool GitCommand::isAutomatic() const
{
    return origin == Origin::Automatic;
}

bool GitCommand::accepts(int exitCode) const
{
    return acceptedExitCodes.contains(exitCode);
}

QString GitCommand::subcommand() const
{
    for (qsizetype i = 0; i < arguments.size(); ++i) {
        const QString &argument = arguments.at(i);
        if (argument == QLatin1String("-c") || argument == QLatin1String("-C")) {
            ++i; // its value
            continue;
        }
        if (!argument.startsWith(QLatin1Char('-'))) {
            return argument;
        }
    }
    return {};
}

GitCommand GitCommand::approved() const
{
    GitCommand copy = *this;
    copy.reviewed = true;
    return copy;
}

bool GitCommand::needsReview() const
{
    if (isAutomatic() || reviewed) {
        return false;
    }
    if (writes) {
        return true;
    }
    static const QStringList network{QStringLiteral("fetch"), QStringLiteral("push"), QStringLiteral("pull"), QStringLiteral("ls-remote"), QStringLiteral("clone")};
    return network.contains(subcommand());
}

QString GitCommand::displayString(const QString &repositoryRoot) const
{
    QStringList parts{QStringLiteral("git")};
    if (!repositoryRoot.isEmpty()) {
        parts << QStringLiteral("-C") << shellQuote(repositoryRoot);
    }
    for (const QString &argument : arguments) {
        parts << shellQuote(maskCredentials(argument));
    }
    return parts.join(QLatin1Char(' '));
}

QString shellQuote(const QString &argument)
{
    static const QRegularExpression safe(QStringLiteral("^[A-Za-z0-9_./:=@%+,^-]+$"));
    if (!argument.isEmpty() && safe.match(argument).hasMatch()) {
        return argument;
    }
    QString quoted = argument;
    quoted.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + quoted + QLatin1Char('\'');
}

QString maskCredentials(const QString &text)
{
    // scheme://user[:password]@host → scheme://***@host, for http and https only:
    // in ssh:// and user@host:path the user (such as "git") is not a secret.
    static const QRegularExpression userInfo(QStringLiteral("\\b(https?://)[^/@\\s]+@"), QRegularExpression::CaseInsensitiveOption);
    QString masked = text;
    masked.replace(userInfo, QStringLiteral("\\1***@"));
    return masked;
}

} // namespace Waypoint

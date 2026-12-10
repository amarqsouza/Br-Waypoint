#include "commitoperation.h"

namespace Waypoint
{

namespace
{
QString withoutTrailingWhitespace(const QString &text)
{
    qsizetype end = text.size();
    while (end > 0 && text.at(end - 1).isSpace()) {
        --end;
    }
    return text.left(end);
}
} // namespace

QByteArray CommitOperation::pathspecInput(const QList<QByteArray> &paths)
{
    QByteArray input;
    for (const QByteArray &path : paths) {
        input += path;
        input += '\0';
    }
    return input;
}

QByteArray CommitOperation::messageInput(const QString &message)
{
    return withoutTrailingWhitespace(message).toUtf8() + '\n';
}

QString CommitOperation::title(const QString &message)
{
    return message.section(QLatin1Char('\n'), 0, 0).trimmed();
}

QList<GitCommand> CommitOperation::commands(const Input &input)
{
    QList<GitCommand> commands;
    if (input.mode == Mode::Standard) {
        // Unstage everything first, so the commit holds exactly the selection.
        if (input.initial) {
            commands << GitCommand::user({QStringLiteral("read-tree"), QStringLiteral("--empty")}).writing();
        } else {
            commands << GitCommand::user({QStringLiteral("reset"), QStringLiteral("-q")}).writing();
        }
        // The list goes on the standard input, NUL-separated: no limit on the
        // command line and no trouble with odd names. --literal-pathspecs:
        // a file named "*.txt" or ":x" is that file, not a pattern.
        commands << GitCommand::user({QStringLiteral("--literal-pathspecs"),
                                      QStringLiteral("add"),
                                      QStringLiteral("-A"),
                                      QStringLiteral("--pathspec-from-file=-"),
                                      QStringLiteral("--pathspec-file-nul")})
                        .withInput(pathspecInput(input.paths))
                        .writing();
    }
    commands << GitCommand::user({QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-F"), QStringLiteral("-")})
                    .withInput(messageInput(input.message))
                    .writing();
    return commands;
}

GitCommand AmendMessageOperation::command(const QString &message)
{
    return GitCommand::user({QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("--amend"), QStringLiteral("--only"), QStringLiteral("-F"), QStringLiteral("-")})
        .withInput(CommitOperation::messageInput(message))
        .writing();
}

GitCommand UndoLastCommitOperation::parentCheckCommand()
{
    return GitCommand::automatic({QStringLiteral("rev-parse"), QStringLiteral("--verify"), QStringLiteral("-q"), QStringLiteral("HEAD~1")}).accepting({0, 1});
}

GitCommand UndoLastCommitOperation::command(bool hasParent)
{
    if (hasParent) {
        return GitCommand::user({QStringLiteral("reset"), QStringLiteral("--soft"), QStringLiteral("HEAD~1")}).writing();
    }
    return GitCommand::user({QStringLiteral("update-ref"), QStringLiteral("-d"), QStringLiteral("HEAD")}).writing();
}

GitCommand SentCheck::command()
{
    return GitCommand::automatic(
        {QStringLiteral("for-each-ref"), QStringLiteral("--contains"), QStringLiteral("HEAD"), QStringLiteral("--format=%(refname)"), QStringLiteral("refs/remotes")});
}

bool SentCheck::isOnServer(const GitResult &result)
{
    return result.ok && !result.standardOutput.trimmed().isEmpty();
}

} // namespace Waypoint

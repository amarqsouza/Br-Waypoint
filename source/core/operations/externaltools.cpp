#include "externaltools.h"

namespace Waypoint
{

QString ExternalTools::defaultTool()
{
    return QStringLiteral("kdiff3");
}

QString ExternalTools::emptyTree()
{
    return QStringLiteral("4b825dc642cb6eb9a060e54bf8d69288fbee4904");
}

GitCommand ExternalTools::configQuery()
{
    return GitCommand::automatic({QStringLiteral("config"), QStringLiteral("--get-regexp"), QStringLiteral("^(merge|diff)\\.tool$")}).accepting({0, 1});
}

ExternalTools::Configured ExternalTools::parseConfig(const GitResult &result)
{
    Configured configured;
    for (const QByteArray &line : result.standardOutput.split('\n')) {
        const qsizetype space = line.indexOf(' ');
        if (space <= 0) {
            continue;
        }
        const QString value = QString::fromUtf8(line.mid(space + 1)).trimmed();
        if (line.startsWith("merge.tool ")) {
            configured.mergeTool = value;
        } else if (line.startsWith("diff.tool ")) {
            configured.diffTool = value;
        }
    }
    return configured;
}

GitCommand ExternalTools::mergeTool(const QByteArray &rawPath, const Configured &configured)
{
    // --literal-pathspecs: a file named "*.txt" is that file (it reaches the commands git mergetool runs).
    QStringList arguments{QStringLiteral("--literal-pathspecs"), QStringLiteral("-c"), QStringLiteral("mergetool.keepBackup=false"), QStringLiteral("mergetool"), QStringLiteral("--no-prompt")};
    if (configured.mergeTool.isEmpty()) {
        arguments << QStringLiteral("--tool=") + defaultTool();
    }
    arguments << QStringLiteral("--") << QString::fromUtf8(rawPath);
    // The tool's own exit code: 1 when the user closed it without saving.
    return GitCommand::user(arguments).writing().accepting({0, 1});
}

GitCommand ExternalTools::compareWithLastCommit(const QByteArray &rawPath, const Configured &configured)
{
    QStringList arguments{QStringLiteral("--literal-pathspecs"), QStringLiteral("difftool"), QStringLiteral("--no-prompt")};
    // git falls back from diff.tool to merge.tool by itself.
    if (configured.diffTool.isEmpty() && configured.mergeTool.isEmpty()) {
        arguments << QStringLiteral("--tool=") + defaultTool();
    }
    arguments << QStringLiteral("HEAD") << QStringLiteral("--") << QString::fromUtf8(rawPath);
    return GitCommand::user(arguments).accepting({0, 1});
}

GitCommand ExternalTools::compareInCommit(const QString &parent, const QString &commit, const QList<QByteArray> &rawPaths, const Configured &configured)
{
    QStringList arguments{QStringLiteral("--literal-pathspecs"), QStringLiteral("difftool"), QStringLiteral("--no-prompt"), QStringLiteral("-M")};
    if (configured.diffTool.isEmpty() && configured.mergeTool.isEmpty()) {
        arguments << QStringLiteral("--tool=") + defaultTool();
    }
    arguments << (parent.isEmpty() ? emptyTree() : parent) << commit << QStringLiteral("--");
    for (const QByteArray &path : rawPaths) {
        arguments << QString::fromUtf8(path);
    }
    return GitCommand::user(arguments).accepting({0, 1});
}

} // namespace Waypoint

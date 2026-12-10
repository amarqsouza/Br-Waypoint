#pragma once

#include "runner/gitcommand.h"

#include <QString>

namespace Waypoint
{

/**
 * The external merge and comparison tool (specs.md, seções 7.4 e 7.6). The
 * one the user configured in git (merge.tool, diff.tool) is respected;
 * otherwise KDiff3 (seção 16, item 3, approved on 10/12/2026).
 */
class ExternalTools
{
public:
    static QString defaultTool();

    /// Reads merge.tool and diff.tool; exit code 1 when neither is set.
    static GitCommand configQuery();
    struct Configured {
        QString mergeTool;
        QString diffTool;
    };
    static Configured parseConfig(const GitResult &result);

    /**
     * "Abrir na ferramenta de mesclagem": git mergetool for one file. No
     * question on a terminal (--no-prompt, standard input closed), and no
     * ".orig" backup left behind, which would show up as a new file.
     */
    static GitCommand mergeTool(const QByteArray &rawPath, const Configured &configured);

    /// "Comparar com a versão anterior": the file on disk against the last commit.
    static GitCommand compareWithLastCommit(const QByteArray &rawPath, const Configured &configured);
    /// "Comparar" in the history: the file as changed by a commit. A root commit compares with nothing.
    static GitCommand compareInCommit(const QString &parent, const QString &commit, const QList<QByteArray> &rawPaths, const Configured &configured);

    /// The tree of an empty commit, to compare a first commit with.
    static QString emptyTree();
};

} // namespace Waypoint

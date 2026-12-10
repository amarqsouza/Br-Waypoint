#pragma once

#include "runner/gitcommand.h"

#include <QByteArray>
#include <QList>
#include <QString>

namespace Waypoint
{

/**
 * "Avançar" of the step 1 of "Enviar" (specs.md, seção 7.3): records exactly
 * the checked files, removals included, with the description on the
 * standard input (`git commit -F -`).
 */
class CommitOperation
{
public:
    enum class Mode {
        /// The staging area is implicit: whatever was staged outside the
        /// selection (by another program, for instance) is unstaged first.
        Standard,
        /// Advanced mode (seção 6.4): the staging area is committed as it is.
        Advanced,
    };

    struct Input {
        /// Paths relative to the root, as git wrote them (StatusEntry::rawPath).
        /// For a rename, both the new and the old path.
        QList<QByteArray> paths;
        QString message;
        Mode mode = Mode::Standard;
        /// The repository has no commit yet (no HEAD).
        bool initial = false;
    };

    static QList<GitCommand> commands(const Input &input);

    /// The paths separated by NUL, for --pathspec-from-file=- --pathspec-file-nul.
    static QByteArray pathspecInput(const QList<QByteArray> &paths);
    /// The text as typed, without trailing spaces, ending with one newline.
    static QByteArray messageInput(const QString &message);
    /// First line of a description: the title, required.
    static QString title(const QString &message);
};

/** "Corrigir descrição": a new description for the last commit, and nothing else. */
class AmendMessageOperation
{
public:
    /// `--only` with no paths keeps out anything already staged.
    static GitCommand command(const QString &message);
};

/** "Desfazer último registro" (seção 7.7): its changes go back to pending. */
class UndoLastCommitOperation
{
public:
    /// Exit 0 when the last commit has a parent.
    static GitCommand parentCheckCommand();
    /// `git reset --soft HEAD~1`, or `git update-ref -d HEAD` for the first commit.
    static GitCommand command(bool hasParent);
};

/** Whether the last commit is already on a server: then it can no longer be changed. */
class SentCheck
{
public:
    static GitCommand command();
    static bool isOnServer(const GitResult &result);
};

} // namespace Waypoint

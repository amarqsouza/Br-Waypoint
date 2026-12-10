#pragma once

#include <QByteArray>
#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>

namespace Waypoint
{

/**
 * One invocation of the system `git` binary (specs.md, P1 and P5): a list of
 * arguments, never a string read by a shell. GitRunner adds `-C <root>` and,
 * for automatic commands, the safety options of P9.
 */
struct GitCommand {
    enum class Origin {
        /// Started by a click of the user.
        User,
        /// Run by the app on its own (background status, repository
        /// detection): must not execute anything configured by the repository (P9).
        Automatic,
    };

    QStringList arguments;
    /// Sent on the standard input, then the input is closed. Git never waits for input.
    QByteArray standardInput;
    Origin origin = Origin::User;
    /// Writes to the repository: at most one writing job runs per repository.
    bool writes = false;
    /// Reads file contents from the work tree (status, diff), which can run
    /// the repository's filters; automatic commands then neutralize them (P9).
    bool readsFileContents = false;
    /// Asks for `--progress`-style output on the standard error, parsed by GitJob::progress().
    bool reportsProgress = false;
    /// Exit codes that count as success, e.g. {0, 1} for `git check-ignore`.
    QList<int> acceptedExitCodes{0};
    /// Already shown in "Ver comando" by the caller (a flow that moves files to the Trash first).
    bool reviewed = false;

    static GitCommand user(const QStringList &arguments);
    static GitCommand automatic(const QStringList &arguments);

    GitCommand withInput(const QByteArray &input) const;
    GitCommand writing() const;
    GitCommand readingFileContents() const;
    GitCommand withProgress() const;
    GitCommand accepting(const QList<int> &exitCodes) const;
    GitCommand approved() const;

    bool isAutomatic() const;
    bool accepts(int exitCode) const;
    /// The git subcommand ("commit", "fetch"...), skipping global options such as -c.
    QString subcommand() const;
    /**
     * "Ver comando" stops before it (P7): an action of the user that writes
     * to the repository or talks to a server. Reading commands do not stop.
     */
    bool needsReview() const;

    /**
     * The command as shown by "Ver comando" and the command log (P7): quoted
     * for a POSIX shell, ready to copy, with credentials in URLs masked (P3).
     */
    QString displayString(const QString &repositoryRoot) const;
};

struct GitResult {
    /// False when the git binary could not be started at all.
    bool started = false;
    bool canceled = false;
    bool crashed = false;
    int exitCode = -1;
    /// True when started, not canceled or crashed, and the exit code is accepted.
    bool ok = false;
    QByteArray standardOutput;
    QByteArray standardError;
    /// Every argument passed to the program, including -C and -c.
    QStringList executedArguments;
};

/// Quotes @p argument for a POSIX shell when needed.
QString shellQuote(const QString &argument);

/// Replaces the user and password of http(s) URLs in @p text by "***" (specs.md, seção 7.2.3).
QString maskCredentials(const QString &text);

} // namespace Waypoint

Q_DECLARE_METATYPE(Waypoint::GitCommand)
Q_DECLARE_METATYPE(Waypoint::GitResult)

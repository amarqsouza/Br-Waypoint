#pragma once

#include "runner/gitcommand.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

namespace Waypoint
{

/** One process run in this session (specs.md, P7 e seção 7.9). */
struct CommandLogEntry {
    QDateTime time;
    /// The repository (or folder) it ran in; empty for commands outside any.
    QString folder;
    /// The command as the user would type it, credentials masked (P3).
    QString commandLine;
    /// Every argument that was really passed, -c safety options included (P9).
    QString executedLine;
    /// Run by the app on its own, not by a click.
    bool automatic = false;
    bool started = false;
    bool canceled = false;
    int exitCode = -1;
    bool ok = false;
    /// Standard output and error, masked and shortened.
    QString output;
    /// Bytes given on the standard input (the description of a commit, a list of paths).
    qsizetype inputBytes = 0;
};

/**
 * The command log of the session: everything git (and ssh, ssh-keygen) ran,
 * with its exit code and output. Kept in memory only, never written to disk,
 * and with credentials masked (P3). The oldest entries go away after
 * maximumEntries.
 */
class CommandLog : public QObject
{
    Q_OBJECT

public:
    static constexpr int maximumEntries = 1000;
    static constexpr qsizetype maximumOutputBytes = 64 * 1024;

    static CommandLog *instance();

    void recordGit(const QString &folder, const GitCommand &command, const GitResult &result);
    /// For other programs (ssh, ssh-keygen). @p withOutput false keeps the output out.
    void recordProgram(const QString &folder, const QString &program, const QStringList &arguments, const GitResult &result, bool automatic = false, bool withOutput = true);

    int count() const;
    CommandLogEntry entry(int index) const;
    void clear();

    /// The output as shown: NULs as line breaks, credentials masked, shortened.
    static QString displayOutput(const QByteArray &standardOutput, const QByteArray &standardError);

Q_SIGNALS:
    /// An entry was appended at index count() - 1.
    void entryAdded();
    /// @p count entries were removed from the start.
    void entriesRemoved(int count);
    void cleared();

private:
    explicit CommandLog(QObject *parent = nullptr);
    void append(const CommandLogEntry &entry);

    QList<CommandLogEntry> m_entries;
};

} // namespace Waypoint

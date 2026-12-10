#include "commandlog.h"

namespace Waypoint
{

namespace
{
QString quotedLine(const QString &program, const QStringList &arguments)
{
    QStringList parts{program};
    for (const QString &argument : arguments) {
        parts << shellQuote(maskCredentials(argument));
    }
    return parts.join(QLatin1Char(' '));
}
} // namespace

CommandLog::CommandLog(QObject *parent)
    : QObject(parent)
{
}

CommandLog *CommandLog::instance()
{
    // One per process: the log of the session.
    static CommandLog log;
    return &log;
}

QString CommandLog::displayOutput(const QByteArray &standardOutput, const QByteArray &standardError)
{
    QByteArray bytes = standardOutput;
    if (!standardError.isEmpty()) {
        if (!bytes.isEmpty() && !bytes.endsWith('\n')) {
            bytes += '\n';
        }
        bytes += standardError;
    }
    bool shortened = false;
    if (bytes.size() > maximumOutputBytes) {
        bytes.truncate(maximumOutputBytes);
        shortened = true;
    }
    bytes.replace('\0', '\n');
    QString text = maskCredentials(QString::fromUtf8(bytes));
    if (shortened) {
        text += QStringLiteral("\n…");
    }
    return text;
}

void CommandLog::recordGit(const QString &folder, const GitCommand &command, const GitResult &result)
{
    CommandLogEntry entry;
    entry.time = QDateTime::currentDateTime();
    entry.folder = folder;
    entry.commandLine = command.displayString(folder);
    entry.executedLine = quotedLine(QStringLiteral("git"), result.executedArguments);
    entry.automatic = command.isAutomatic();
    entry.started = result.started;
    entry.canceled = result.canceled;
    entry.exitCode = result.exitCode;
    entry.ok = result.ok;
    entry.output = displayOutput(result.standardOutput, result.standardError);
    entry.inputBytes = command.standardInput.size();
    append(entry);
}

void CommandLog::recordProgram(const QString &folder,
                               const QString &program,
                               const QStringList &arguments,
                               const GitResult &result,
                               bool automatic,
                               bool withOutput)
{
    CommandLogEntry entry;
    entry.time = QDateTime::currentDateTime();
    entry.folder = folder;
    entry.commandLine = quotedLine(program, arguments);
    entry.executedLine = entry.commandLine;
    entry.automatic = automatic;
    entry.started = result.started;
    entry.canceled = result.canceled;
    entry.exitCode = result.exitCode;
    entry.ok = result.ok;
    if (withOutput) {
        entry.output = displayOutput(result.standardOutput, result.standardError);
    }
    append(entry);
}

void CommandLog::append(const CommandLogEntry &entry)
{
    m_entries.append(entry);
    Q_EMIT entryAdded();
    if (m_entries.size() > maximumEntries) {
        const int extra = static_cast<int>(m_entries.size()) - maximumEntries;
        m_entries.remove(0, extra);
        Q_EMIT entriesRemoved(extra);
    }
}

int CommandLog::count() const
{
    return static_cast<int>(m_entries.size());
}

CommandLogEntry CommandLog::entry(int index) const
{
    return m_entries.value(index);
}

void CommandLog::clear()
{
    m_entries.clear();
    Q_EMIT cleared();
}

} // namespace Waypoint

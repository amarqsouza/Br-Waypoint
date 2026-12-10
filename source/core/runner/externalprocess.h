#pragma once

#include "runner/gitcommand.h"

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QStringList>

namespace Waypoint
{

/**
 * Runs a program other than git (ssh, ssh-keygen) the same careful way as
 * GitRunner: arguments as a list, never through a shell (P5), standard input
 * closed, and the environment of gitEnvironment(), so ksshaskpass answers any
 * question (seção 8.2). It stops at "Ver comando" and goes to the command log
 * (P7). Starts on the next turn of the event loop, so signals can be
 * connected after start(). Deletes itself after finished().
 */
class ExternalProcess : public QObject
{
    Q_OBJECT

public:
    static ExternalProcess *start(const QString &program, const QStringList &arguments, QObject *parent, const QByteArray &input = QByteArray());

    void cancel();

Q_SIGNALS:
    void finished(const Waypoint::GitResult &result);

private:
    ExternalProcess(QObject *parent);
    void launch();
    void processFinished(int exitCode, QProcess::ExitStatus status);
    void done(const GitResult &result);

    QProcess *m_process = nullptr;
    QString m_program;
    QStringList m_arguments;
    QByteArray m_input;
    bool m_canceled = false;
    bool m_done = false;
};

} // namespace Waypoint

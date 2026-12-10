#include "externalprocess.h"

#include "runner/commandlog.h"
#include "runner/commandreview.h"
#include "runner/gitenvironment.h"

#include <QTimer>

namespace Waypoint
{

ExternalProcess::ExternalProcess(QObject *parent)
    : QObject(parent)
{
}

ExternalProcess *ExternalProcess::start(const QString &program, const QStringList &arguments, QObject *parent, const QByteArray &input)
{
    auto *external = new ExternalProcess(parent);
    external->m_program = program;
    external->m_arguments = arguments;
    external->m_input = input;
    QTimer::singleShot(0, external, [external] {
        // "Ver comando" (P7): every program run on a click is shown first.
        CommandReview *review = CommandReview::current();
        if (!review) {
            external->launch();
            return;
        }
        QStringList line{external->m_program};
        for (const QString &argument : std::as_const(external->m_arguments)) {
            line << shellQuote(maskCredentials(argument));
        }
        const QPointer<ExternalProcess> self(external);
        review->review({line.join(QLatin1Char(' '))}, QString(), [self](bool run) {
            if (!self || self->m_done) {
                return;
            }
            if (run && !self->m_canceled) {
                self->launch();
                return;
            }
            GitResult result;
            result.canceled = true;
            self->done(result);
        });
    });
    return external;
}

void ExternalProcess::launch()
{
    m_process = new QProcess(this);
    m_process->setProcessEnvironment(gitEnvironment(QProcessEnvironment::systemEnvironment(), false));
    connect(m_process, &QProcess::finished, this, &ExternalProcess::processFinished);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) {
            return;
        }
        GitResult result;
        result.started = false;
        result.standardError = m_process->errorString().toUtf8();
        result.executedArguments = m_arguments;
        done(result);
    });
    m_process->start(m_program, m_arguments);
    if (!m_input.isEmpty()) {
        m_process->write(m_input);
    }
    m_process->closeWriteChannel();
}

void ExternalProcess::cancel()
{
    m_canceled = true;
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->terminate();
    }
}

void ExternalProcess::processFinished(int exitCode, QProcess::ExitStatus status)
{
    GitResult result;
    result.started = true;
    result.exitCode = exitCode;
    result.crashed = status == QProcess::CrashExit;
    result.canceled = m_canceled;
    result.standardOutput = m_process->readAllStandardOutput();
    result.standardError = m_process->readAllStandardError();
    result.executedArguments = m_arguments;
    result.ok = !result.crashed && !result.canceled && exitCode == 0;
    done(result);
}

void ExternalProcess::done(const GitResult &result)
{
    if (m_done) {
        return;
    }
    m_done = true;
    if (result.started || !result.canceled) {
        CommandLog::instance()->recordProgram(QString(), m_program, m_arguments, result);
    }
    Q_EMIT finished(result);
    deleteLater();
}

} // namespace Waypoint

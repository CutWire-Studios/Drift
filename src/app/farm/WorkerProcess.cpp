#include "app/farm/WorkerProcess.h"

#include "core/base/Json.h"

#include <QDebug>

#include <QCoreApplication>

namespace drift::farm {

WorkerProcess::WorkerProcess(QObject *parent) : QObject(parent) {}

WorkerProcess::~WorkerProcess()
{
    if (m_process) {
        m_process->disconnect(this);
        send({QStringLiteral("quit"), std::nullopt});
        m_process->closeWriteChannel();
        if (!m_process->waitForFinished(3000)) {
            m_process->kill();
            m_process->waitForFinished(1000);
        }
    }
}

void WorkerProcess::send(const wire::WorkerCommand &command)
{
    if (m_process && m_process->state() == QProcess::Running)
        m_process->write(drift::json::write(command) + '\n');
}

void WorkerProcess::run(const RenderTask &task)
{
    if (!m_process) {
        m_process = new QProcess(this);
        m_process->setProgram(QCoreApplication::applicationFilePath());
        m_process->setArguments({QStringLiteral("--headless"), QStringLiteral("--worker")});
        m_process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
        connect(m_process, &QProcess::readyReadStandardOutput, this, &WorkerProcess::onOutput);
        connect(m_process, &QProcess::finished, this, &WorkerProcess::onExit);
        connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                onExit();
        });
        m_process->start();
    }
    m_busy = true;
    send({QStringLiteral("run"), task});
}

void WorkerProcess::cancel()
{
    send({QStringLiteral("cancel"), std::nullopt});
}

void WorkerProcess::onOutput()
{
    m_buffer += m_process->readAllStandardOutput();
    int newline;
    while ((newline = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(newline);
        m_buffer.remove(0, newline + 1);
        const auto message = drift::json::read<wire::WorkerEvent>(line);
        if (!message) {
            qWarning() << "WorkerProcess: unreadable worker output:" << message.error();
            continue;
        }
        if (message->event == QLatin1String("progress")) {
            emit progress(message->fraction.value_or(0));
        } else if (message->event == QLatin1String("done")) {
            TaskResult result;
            result.ok = message->ok.value_or(false);
            result.error = message->error.value_or(QString());
            result.frames = static_cast<qint64>(message->frames.value_or(0));
            result.outputPath = message->outputPath.value_or(QString());
            m_busy = false;
            emit finished(result);
        }
    }
}

void WorkerProcess::onExit()
{
    QProcess *process = m_process;
    m_process = nullptr;
    m_buffer.clear();
    if (process)
        process->deleteLater();
    if (m_busy) {
        m_busy = false;
        TaskResult result;
        result.error = QStringLiteral("The render worker process exited unexpectedly");
        emit finished(result);
    }
}

} // namespace drift::farm

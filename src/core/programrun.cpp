#include "core/programrun.h"

#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QTimer>
#include <utility>

namespace hyprconfig::core {

ProgramRun::ProgramRun(ProgramCall call, QObject *parent)
    : QObject(parent), m_call(std::move(call)), m_timer(new QTimer(this))
{
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, [this] {
        // This thread can be busy for longer than the program takes, for example while the window
        // loads. A program that has ended by now ended in time: nobody had looked yet.
        if (m_process != nullptr) {
            m_process->waitForFinished(0);
        }
        if (m_process != nullptr) {
            finish({});
        }
    });
}

ProgramRun::~ProgramRun()
{
    if (m_process != nullptr) {
        // No signal of the dying process may reach this half-destroyed object.
        m_process->disconnect(this);
        m_process->kill();
    }
}

void ProgramRun::start()
{
    if (m_started) {
        return;
    }
    m_started = true;

    // Never started: a relative path would be looked up in PATH or the working directory.
    if (m_call.program.isEmpty() || !QDir::isAbsolutePath(m_call.program) ||
        !QFileInfo::exists(m_call.program)) {
        finish({.end = ProgramEnd::Missing, .output = {}});
        return;
    }

    // Owned by this object as its Qt parent; finish() hands it to deleteLater().
    m_process = new QProcess(this); // NOLINT(cppcoreguidelines-owning-memory)
    m_process->setProgram(m_call.program);
    m_process->setArguments(m_call.arguments);
    m_process->setStandardInputFile(QProcess::nullDevice());
    m_process->setStandardErrorFile(QProcess::nullDevice());
    m_process->setProcessChannelMode(QProcess::SeparateChannels);

    connect(m_process, &QProcess::readyReadStandardOutput, this, &ProgramRun::onReadyRead);
    connect(m_process, &QProcess::finished, this,
            [this](int exitCode, QProcess::ExitStatus exitStatus) {
                onProcessFinished(exitCode, static_cast<int>(exitStatus));
            });
    connect(m_process, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) { onErrorOccurred(static_cast<int>(error)); });

    m_timer->start(m_call.timeout);
    m_process->start(QIODevice::ReadOnly);
}

void ProgramRun::onReadyRead()
{
    if (m_process == nullptr) {
        return;
    }
    const QByteArray chunk = m_process->readAllStandardOutput();
    if (m_output.size() + static_cast<std::size_t>(chunk.size()) > m_call.maxOutputBytes) {
        finish({});
        return;
    }
    m_output.append(chunk.constData(), static_cast<std::size_t>(chunk.size()));
}

void ProgramRun::onProcessFinished(int exitCode, int exitStatus)
{
    if (m_process == nullptr) {
        return;
    }
    onReadyRead(); // whatever is still buffered
    if (m_process == nullptr) {
        return; // the output was too long
    }
    if (exitStatus != static_cast<int>(QProcess::NormalExit) || exitCode != 0) {
        finish({});
        return;
    }
    finish({.end = ProgramEnd::Done, .output = std::move(m_output)});
}

void ProgramRun::onErrorOccurred(int error)
{
    // Crashed and the other errors are followed by finished(), which handles them. A program
    // that exists but cannot be started (not executable, wrong format) never finishes.
    if (m_process != nullptr && error == static_cast<int>(QProcess::FailedToStart)) {
        finish({});
    }
}

void ProgramRun::finish(ProgramResult result)
{
    m_timer->stop();
    if (m_process != nullptr) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->deleteLater();
        m_process = nullptr;
    }
    // Always later, so finished() never comes from inside start() or from a QProcess signal.
    QMetaObject::invokeMethod(
        this, [this, result = std::move(result)] { emit finished(result); }, Qt::QueuedConnection);
}

} // namespace hyprconfig::core

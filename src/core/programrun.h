#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <QObject>
#include <QString>
#include <QStringList>
#include <string>

class QProcess;
class QTimer;

// Runs one of the few programs HyprConfig may start, such as `hyprctl`. Nothing else in the core
// or the modules starts a program.
//
// This is a security boundary (CLAUDE.md, security rule 5):
// - The program is an absolute path that only main() chooses. It never comes from user settings, a
//   schema, a data file or an environment variable, so nothing outside the code can make HyprConfig
//   start another program. It is never looked up in PATH.
// - The arguments are fixed text in the code of the caller. All that may be added to it are names
//   that the caller has checked, one or several. They are passed as a list, never through a shell.
// - The standard input is empty and the standard error is thrown away.
// - The run time and the size of the output are limited. Past either limit the program is killed,
//   and its output is not used. One that had already ended when this thread, busy until then,
//   looked at the time counts as in time.
// - The output is data from another program. The caller only compares or parses it, and never puts
//   it in a message or a log as it is.
namespace hyprconfig::core {

struct ProgramCall
{
    QString program; // absolute
    QStringList arguments;
    std::chrono::milliseconds timeout{0};
    std::size_t maxOutputBytes = 0;
};

enum class ProgramEnd : std::uint8_t
{
    Done,    // it ended by itself with exit code 0
    Missing, // never started: the path is empty or relative, or there is no such file
    Failed,  // anything else: it did not start, crashed, gave another exit code or passed a limit
};

struct ProgramResult
{
    ProgramEnd end = ProgramEnd::Failed;
    std::string output; // the standard output; only with Done
};

// One run of one program. It lives in the thread that created it and never blocks it. Destroying it
// kills the program.
class ProgramRun : public QObject
{
    Q_OBJECT

  public:
    explicit ProgramRun(ProgramCall call, QObject *parent = nullptr);
    ProgramRun(const ProgramRun &) = delete;
    ProgramRun &operator=(const ProgramRun &) = delete;
    ProgramRun(ProgramRun &&) = delete;
    ProgramRun &operator=(ProgramRun &&) = delete;
    ~ProgramRun() override;

    // Starts the program. Only the first call does anything.
    void start();

  signals:
    // The result: exactly once, and never from inside start().
    void finished(const hyprconfig::core::ProgramResult &result);

  private:
    void onReadyRead();
    void onProcessFinished(int exitCode, int exitStatus);
    void onErrorOccurred(int error);
    void finish(ProgramResult result);

    ProgramCall m_call;
    QProcess *m_process = nullptr; // child of this object while the program runs
    QTimer *m_timer = nullptr;     // child of this object
    std::string m_output;
    bool m_started = false;
};

} // namespace hyprconfig::core

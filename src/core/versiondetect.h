#pragma once

#include "core/schemasyntax.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <QByteArray>
#include <QObject>
#include <QString>
#include <string>
#include <string_view>

class QProcess;
class QTimer;

// Detects the installed version of a target (issue #13; docs/contracts/ui-bridge.md §5.2,
// docs/contracts/schema-format.md §11.1).
//
// Starting a program is a security boundary (CLAUDE.md, security rule 5):
// - The program is an absolute path given to the constructor, with no default. Only main()
//   chooses it. It never comes from user settings, a schema, a data file or an environment
//   variable read here, so nothing outside the code can make HyprConfig start another program.
// - The arguments are fixed in this file, one list per kind of target. No caller can add any.
// - The program is started with an argument list (QProcess), never through a shell, and never
//   looked up in PATH. Its standard input is empty and its standard error is thrown away.
// - Its output is read up to a limit and its run time is limited. Past either limit the
//   process is killed and the version counts as not detected.
// - Its output is data. It is only parsed, never run, and only a short plain version text is
//   kept from it.
//
// Newer versions of Caelestia have no such program. They have a small file with the version, and
// its path follows the same rule: an absolute path that only main() chooses. It is read up to the
// same limit, and its text is data too.
namespace hyprconfig::core::version {

// The most bytes read from the program's standard output, or from the version file.
inline constexpr std::size_t kMaxOutputBytes = std::size_t{64} * 1024;

// The longest reported version text kept for display (ui-bridge §5.2, reportedVersion).
inline constexpr std::size_t kMaxReportedLength = 128;

// How long the program may run by default.
inline constexpr std::chrono::milliseconds kDefaultTimeout{3000};

enum class Failure : std::uint8_t
{
    None,         // a version was detected
    NotInstalled, // there is no version file and no file at the program's path
    NotDetected,  // one of them exists, but no version could be read from it
};

struct Result
{
    Failure failure = Failure::NotDetected;
    // The version used for matching. Set exactly when failure is None.
    std::optional<schema::Version> version;
    // The version text as the target reported it, for display and bug reports. Plain printable
    // ASCII, at most kMaxReportedLength bytes. May be set even when no version could be made
    // from it; empty when the program gave nothing usable.
    std::string reported;
    // Who built the program, as it says itself, for bug reports: `AUR (package:
    // caelestia-shell-git)` tells a -git build from the release with the same version. Same
    // limits as `reported`. Never used for matching. Empty when the target does not say.
    std::string distributor;
};

// Turns the version text a target reports into MAJOR.MINOR.PATCH (schema contract §11.1):
// exactly a version as parseVersion() reads it, optionally followed by `-` or `+` and anything
// after it (for example `0.57.0-rc1` or `2.6.0+local`, which give 0.57.0 and 2.6.0). Anything
// else, such as a leading `v` or two parts only, gives nothing.
[[nodiscard]] std::optional<schema::Version> versionFromReported(std::string_view text);

// Reads the output of `hyprctl -j version`: a JSON object whose `version` member is a string.
// Hyprland sets that string from its VERSION file, e.g. `0.56.2`.
[[nodiscard]] Result parseHyprctlVersion(std::string_view output);

// Reads the output of Caelestia's version helper with `-t`: four lines, the project name
// (`caelestia-shell`), the version, the git revision and the distributor. Only the first two
// decide the version; the distributor is kept for bug reports when it is there.
[[nodiscard]] Result parseCaelestiaVersion(std::string_view output);

// Reads the version file of Caelestia, which replaced that helper after 2.6.0
// (docs/caelestia-module.md §8.2): `Version=` and `Distributor=` lines under `[Component]`, as
// Caelestia writes them. Other lines and sections are ignored. A second `Version=` line, or one
// that does not end in a newline because the file was cut short, gives no version.
[[nodiscard]] Result parseCaelestiaVersionFile(std::string_view text);

// Which target a Detector looks for, and so what it reads, which arguments the program gets and
// which parser it uses.
enum class Kind : std::uint8_t
{
    // hyprctl, arguments `-j version`; needs the running Hyprland.
    Hyprland,
    // The version file, /usr/share/caelestia/components/caelestia-shell.ini. Only when there is
    // none (2.6.0 and older): /usr/lib/caelestia/version, argument `-t`.
    Caelestia,
};

// Finds one target's version once and reports the result. Asynchronous: start() returns at once
// and finished() follows later, exactly once per start(), never from inside start(). Lives in the
// thread that created it.
class Detector : public QObject
{
    Q_OBJECT

  public:
    // `program` must be an absolute path. A relative or empty one is never started: the result
    // is then NotInstalled.
    // `versionFile` is only for Caelestia, and must be an absolute path too; a relative or empty
    // one counts as missing. When the file exists, the program is never started, even if no
    // version can be read from the file.
    Detector(Kind kind, QString program, QString versionFile = {}, QObject *parent = nullptr);
    Detector(const Detector &) = delete;
    Detector &operator=(const Detector &) = delete;
    Detector(Detector &&) = delete;
    Detector &operator=(Detector &&) = delete;
    ~Detector() override;

    // The longest the program may run. Must be set before start(). For tests.
    void setTimeout(std::chrono::milliseconds timeout);

    // Reads the file or starts the program. Does nothing while a run is in progress.
    void start();

    [[nodiscard]] bool isRunning() const { return m_running; }

  signals:
    void finished(const hyprconfig::core::version::Result &result);

  private:
    // The result from the version file, or nothing when there is no file to read.
    [[nodiscard]] std::optional<Result> readVersionFile() const;
    void onReadyRead();
    void onProcessFinished(int exitCode, int exitStatus);
    void onErrorOccurred(int error);
    void onTimeout();
    void finish(Result result);

    Kind m_kind;
    QString m_program;
    QString m_versionFile;
    std::chrono::milliseconds m_timeout = kDefaultTimeout;
    QProcess *m_process = nullptr; // child of this object while a run is in progress
    QTimer *m_timer = nullptr;     // child of this object
    QByteArray m_output;
    bool m_running = false;
};

} // namespace hyprconfig::core::version

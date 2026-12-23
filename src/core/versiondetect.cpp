#include "core/versiondetect.h"

#include "core/json.h"

#include <algorithm>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTimer>
#include <utility>
#include <variant>

namespace hyprconfig::core::version {

namespace {

// The JSON of `hyprctl -j version` is one flat object with one array (`flags`).
constexpr json::Limits kHyprctlJsonLimits{.maxBytes = kMaxOutputBytes, .maxDepth = 4};

constexpr std::string_view kCaelestiaProjectName = "caelestia-shell";

// Whether `text` can be shown as reported version text: 1 to kMaxReportedLength bytes of
// printable ASCII (0x20 to 0x7E). Anything else is never kept.
bool isReportable(std::string_view text)
{
    return !text.empty() && text.size() <= kMaxReportedLength &&
           std::ranges::all_of(text, [](char c) { return c >= 0x20 && c <= 0x7E; });
}

// The result for a reported version text.
Result resultFor(std::string_view reported)
{
    Result result;
    if (!isReportable(reported)) {
        return result;
    }
    result.reported = std::string(reported);
    result.version = versionFromReported(reported);
    if (result.version) {
        result.failure = Failure::None;
    }
    return result;
}

// The distributor from the lines after the version: the git revision, then the distributor.
// Empty when that line is missing, unfinished or not plain text.
std::string distributorFrom(std::string_view lines)
{
    const auto revisionEnd = lines.find('\n');
    if (revisionEnd == std::string_view::npos) {
        return {};
    }
    lines.remove_prefix(revisionEnd + 1);
    const auto end = lines.find('\n');
    if (end == std::string_view::npos || !isReportable(lines.substr(0, end))) {
        return {};
    }
    return std::string(lines.substr(0, end));
}

// Takes the next line off `text`, without its newline. Nothing when no newline is left, so text
// that was cut short is never taken for a whole line.
std::optional<std::string_view> takeLine(std::string_view &text)
{
    const auto end = text.find('\n');
    if (end == std::string_view::npos) {
        return std::nullopt;
    }
    const auto line = text.substr(0, end);
    text.remove_prefix(end + 1);
    return line;
}

Result notDetected()
{
    return Result{};
}

Result notInstalled()
{
    Result result;
    result.failure = Failure::NotInstalled;
    return result;
}

// The fixed arguments for each kind of target. Never taken from anywhere else.
QStringList argumentsFor(Kind kind)
{
    switch (kind) {
    case Kind::Hyprland:
        return {QStringLiteral("-j"), QStringLiteral("version")};
    case Kind::Caelestia:
        return {QStringLiteral("-t")};
    }
    return {};
}

} // namespace

std::optional<schema::Version> versionFromReported(std::string_view text)
{
    const auto end = text.find_first_of("-+");
    if (end != std::string_view::npos && end + 1 == text.size()) {
        return std::nullopt; // a `-` or `+` with nothing after it
    }
    return schema::parseVersion(text.substr(0, end));
}

Result parseHyprctlVersion(std::string_view output)
{
    auto parsed = json::parse(output, kHyprctlJsonLimits);
    const auto *root = std::get_if<json::Value>(&parsed);
    if (root == nullptr || root->kind() != json::Kind::Object) {
        return notDetected();
    }
    const json::Value *version = root->find("version");
    if (version == nullptr || version->kind() != json::Kind::String) {
        return notDetected();
    }
    return resultFor(version->string());
}

Result parseCaelestiaVersion(std::string_view output)
{
    const auto firstEnd = output.find('\n');
    if (firstEnd == std::string_view::npos || output.substr(0, firstEnd) != kCaelestiaProjectName) {
        return notDetected();
    }
    const auto rest = output.substr(firstEnd + 1);
    const auto secondEnd = rest.find('\n');
    if (secondEnd == std::string_view::npos) {
        return notDetected();
    }
    Result result = resultFor(rest.substr(0, secondEnd));
    result.distributor = distributorFrom(rest.substr(secondEnd + 1));
    return result;
}

Result parseCaelestiaVersionFile(std::string_view text)
{
    constexpr std::string_view kVersion = "Version=";
    constexpr std::string_view kDistributor = "Distributor=";

    bool inComponent = false;
    std::optional<std::string_view> version;
    std::string_view distributor;
    while (const auto line = takeLine(text)) {
        if (line->starts_with('[')) {
            inComponent = *line == "[Component]";
        } else if (inComponent && line->starts_with(kVersion)) {
            if (version) {
                return notDetected();
            }
            version = line->substr(kVersion.size());
        } else if (inComponent && line->starts_with(kDistributor)) {
            distributor = line->substr(kDistributor.size());
        }
    }
    if (!version) {
        return notDetected();
    }
    Result result = resultFor(*version);
    if (isReportable(distributor)) {
        result.distributor = std::string(distributor);
    }
    return result;
}

Detector::Detector(Kind kind, QString program, QString versionFile, QObject *parent)
    : QObject(parent), m_kind(kind), m_program(std::move(program)),
      m_versionFile(std::move(versionFile)), m_timer(new QTimer(this))
{
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, &Detector::onTimeout);
}

Detector::~Detector()
{
    if (m_process != nullptr) {
        // No signal of the dying process may reach this half-destroyed object.
        m_process->disconnect(this);
        m_process->kill();
    }
}

void Detector::setTimeout(std::chrono::milliseconds timeout)
{
    m_timeout = timeout;
}

void Detector::start()
{
    if (m_running) {
        return;
    }
    m_running = true;
    m_output.clear();

    if (std::optional<Result> fromFile = readVersionFile()) {
        finish(std::move(*fromFile));
        return;
    }

    // Never started: a relative path would be looked up in PATH or the working directory.
    if (m_program.isEmpty() || !QDir::isAbsolutePath(m_program)) {
        finish(notInstalled());
        return;
    }
    if (!QFileInfo::exists(m_program)) {
        finish(notInstalled());
        return;
    }

    // Owned by this object as its Qt parent; finish() hands it to deleteLater().
    m_process = new QProcess(this); // NOLINT(cppcoreguidelines-owning-memory)
    m_process->setProgram(m_program);
    m_process->setArguments(argumentsFor(m_kind));
    m_process->setStandardInputFile(QProcess::nullDevice());
    m_process->setStandardErrorFile(QProcess::nullDevice());
    m_process->setProcessChannelMode(QProcess::SeparateChannels);

    connect(m_process, &QProcess::readyReadStandardOutput, this, &Detector::onReadyRead);
    connect(m_process, &QProcess::finished, this,
            [this](int exitCode, QProcess::ExitStatus exitStatus) {
                onProcessFinished(exitCode, static_cast<int>(exitStatus));
            });
    connect(m_process, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) { onErrorOccurred(static_cast<int>(error)); });

    m_timer->start(m_timeout);
    m_process->start(QIODevice::ReadOnly);
}

std::optional<Result> Detector::readVersionFile() const
{
    if (m_kind != Kind::Caelestia || !QDir::isAbsolutePath(m_versionFile)) {
        return std::nullopt;
    }
    const auto text =
        json::readFile(QFile::encodeName(m_versionFile).toStdString(), kMaxOutputBytes);
    if (const auto *failure = std::get_if<json::ReadError>(&text)) {
        if (failure->code == json::ReadErrorCode::NotFound) {
            return std::nullopt;
        }
        return notDetected();
    }
    return parseCaelestiaVersionFile(std::get<std::string>(text));
}

void Detector::onReadyRead()
{
    if (m_process == nullptr) {
        return;
    }
    const QByteArray chunk = m_process->readAllStandardOutput();
    if (static_cast<std::size_t>(m_output.size()) + static_cast<std::size_t>(chunk.size()) >
        kMaxOutputBytes) {
        finish(notDetected());
        return;
    }
    m_output.append(chunk);
}

void Detector::onProcessFinished(int exitCode, int exitStatus)
{
    if (m_process == nullptr) {
        return;
    }
    onReadyRead(); // whatever is still buffered
    if (m_process == nullptr) {
        return; // the output was too long
    }
    if (exitStatus != static_cast<int>(QProcess::NormalExit) || exitCode != 0) {
        finish(notDetected());
        return;
    }
    const std::string_view output(m_output.constData(), static_cast<std::size_t>(m_output.size()));
    finish(m_kind == Kind::Hyprland ? parseHyprctlVersion(output) : parseCaelestiaVersion(output));
}

void Detector::onErrorOccurred(int error)
{
    // Crashed and the other errors are followed by finished(), which handles them. A program
    // that exists but cannot be started (not executable, wrong format) never finishes.
    if (m_process != nullptr && error == static_cast<int>(QProcess::FailedToStart)) {
        finish(notDetected());
    }
}

void Detector::onTimeout()
{
    if (m_process != nullptr) {
        finish(notDetected());
    }
}

void Detector::finish(Result result)
{
    m_timer->stop();
    if (m_process != nullptr) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->deleteLater();
        m_process = nullptr;
    }
    m_output.clear();
    // Always later, so finished() never comes from inside start() or from a QProcess signal.
    QMetaObject::invokeMethod(
        this,
        [this, result = std::move(result)] {
            m_running = false;
            emit finished(result);
        },
        Qt::QueuedConnection);
}

} // namespace hyprconfig::core::version

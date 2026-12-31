#include "modules/hyprland/hyprlandmodule.h"

#include "core/programrun.h"
#include "modules/hyprland/configtext.h"
#include "modules/hyprland/hyprland.h"
#include "modules/hyprland/listcalls.h"
#include "modules/hyprland/optionquery.h"
#include "modules/hyprland/readycommands.h"
#include "modules/hyprland/trialrequest.h"

#include <cstdint>
#include <QFile>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <string_view>
#include <system_error>
#include <utility>

namespace hyprconfig::modules::hyprland {

namespace {

core::ModuleInfo makeInfo(const std::filesystem::path &configFolder,
                          const std::filesystem::path &hyprctl)
{
    const core::LocationFile file{
        .path = configFolder / "hypr" / "hyprconfig.lua",
        .fileName = {},
        .owner = core::FileOwner::HyprConfig,
    };
    return {
        .id = kId,
        .name = kName,
        .versionCheck =
            {
                .kind = core::version::Kind::Hyprland,
                .program = hyprctl,
                .versionFile = {},
            },
        .locations = locations(),
        // One for each location: the same file.
        .files = {file, file},
        .hasOutsideConfig = true,
    };
}

// Whether Hyprland said that it did what it was asked to. The exit code is not enough: `hyprctl`
// also ends with 0 when Hyprland answers that something is wrong.
bool saysDone(const core::ProgramResult &result)
{
    std::string_view answer = result.output;
    while (answer.ends_with('\n')) {
        answer.remove_suffix(1);
    }
    return result.end == core::ProgramEnd::Done && answer == "ok";
}

} // namespace

HyprlandModule::HyprlandModule(const std::filesystem::path &configFolder,
                               const std::filesystem::path &hyprctl, QObject *parent)
    : Module(parent), m_info(makeInfo(configFolder, hyprctl)),
      m_caelestiaUserFile(configFolder / "caelestia" / "hypr-user.lua"),
      m_queryLimit(new QTimer(this))
{
    m_queryLimit->setSingleShot(true);
    m_queryLimit->setInterval(core::kOutsideTimeLimit);
    connect(m_queryLimit, &QTimer::timeout, this, [this] { m_query.reset(); });
}

HyprlandModule::~HyprlandModule() = default;

void HyprlandModule::setReloadTimeout(std::chrono::milliseconds timeout)
{
    m_reloadTimeout = timeout;
}

void HyprlandModule::setOutsideTimeLimit(std::chrono::milliseconds limit)
{
    m_queryLimit->setInterval(limit);
}

std::optional<std::string> HyprlandModule::render(const std::filesystem::path &path,
                                                  std::span<const core::StoredValue> values) const
{
    if (path != m_info.files.front().path) {
        return std::nullopt;
    }
    return configText(values);
}

std::vector<std::optional<core::RenderedItem>>
HyprlandModule::itemsAt(const std::filesystem::path &path,
                        std::span<const core::StoredValue> values,
                        std::span<const std::size_t> lines) const
{
    std::vector<std::optional<core::RenderedItem>> items(lines.size());
    const auto made = path == m_info.files.front().path ? configLines(values) : std::nullopt;
    for (std::size_t i = 0; made.has_value() && i < lines.size(); ++i) {
        if (lines[i] > 0 && lines[i] <= made->size()) {
            items[i] = (*made)[lines[i] - 1].from;
        }
    }
    return items;
}

bool HyprlandModule::isListed(std::span<const std::string> path,
                              const core::json::Value &item) const
{
    return isListedByHyprland(path, item);
}

bool HyprlandModule::worksOnLockScreen(std::span<const std::string> path,
                                       const core::json::Value &item) const
{
    return runsOnLockScreen(path, item);
}

std::span<const core::ReadyCommand> HyprlandModule::readyCommands() const
{
    return hyprland::readyCommands();
}

void HyprlandModule::apply(const core::SaveReport &report)
{
    m_query.reset(); // its answer would be about the files from before

    const auto answer = [this, number = report.number](core::ReloadResult reload) {
        emit applied({.number = number, .reload = reload, .needRestart = {}, .notices = {}});
    };

    if (report.files.empty() && !report.needsReload) {
        QMetaObject::invokeMethod(
            this, [answer] { answer(core::ReloadResult::NotNeeded); }, Qt::QueuedConnection);
        return;
    }

    ask({QStringLiteral("reload")}, [answer](bool done) {
        answer(done ? core::ReloadResult::Done : core::ReloadResult::Failed);
    });
}

void HyprlandModule::ask(const QStringList &arguments, const std::function<void(bool done)> &tell)
{
    // One for each call, so each gets its own answer, whatever happened to the one before. Owned by
    // this object as its Qt parent until then.
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
    auto *run = new core::ProgramRun(
        {
            .program = QFile::decodeName(m_info.versionCheck.program.c_str()),
            .arguments = arguments,
            .timeout = m_reloadTimeout,
            .maxOutputBytes = kMaxReloadOutputBytes,
        },
        this);
    connect(run, &core::ProgramRun::finished, this, [run, tell](const core::ProgramResult &result) {
        run->deleteLater();
        tell(saysDone(result));
    });
    run->start();
}

void HyprlandModule::tryValues(const core::Trial &trial)
{
    m_query.reset(); // its answer would be about other values
    const std::optional<std::string> request = trialRequest(trial.values);
    if (!request.has_value() || request->empty()) {
        // Without a call there is nothing to send, and nothing that can go wrong.
        QMetaObject::invokeMethod(
            this,
            [this, number = trial.number, ok = request.has_value()] { emit tried(number, ok); },
            Qt::QueuedConnection);
        return;
    }
    ask({QStringLiteral("eval"), QString::fromStdString(*request)},
        [this, number = trial.number](bool done) { emit tried(number, done); });
}

void HyprlandModule::endTrial(std::uint64_t number)
{
    m_query.reset();
    ask({QStringLiteral("reload")}, [this, number](bool done) { emit trialEnded(number, done); });
}

void HyprlandModule::askOutside(const core::OutsideQuestion &question)
{
    m_query = std::make_unique<OptionQuery>(
        question, QFile::decodeName(m_info.versionCheck.program.c_str()), kQueryTimeout);
    connect(m_query.get(), &OptionQuery::finished, this, [this](core::OutsideAnswer answer) {
        std::error_code error;
        if (std::filesystem::exists(m_caelestiaUserFile, error)) {
            answer.userConfig = core::OutsideAnswer::UserConfig::CaelestiaDotfiles;
        }
        emit outsideAnswered(answer);
    });
    m_queryLimit->start();
    m_query->start();
}

} // namespace hyprconfig::modules::hyprland

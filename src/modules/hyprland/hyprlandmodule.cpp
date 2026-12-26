#include "modules/hyprland/hyprlandmodule.h"

#include "core/programrun.h"
#include "modules/hyprland/configtext.h"
#include "modules/hyprland/hyprland.h"
#include "modules/hyprland/optionquery.h"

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
        .files =
            {
                {
                    .path = configFolder / "hypr" / "hyprconfig.lua",
                    .fileName = {},
                    .owner = core::FileOwner::HyprConfig,
                },
            },
        .hasOutsideConfig = true,
    };
}

// Whether Hyprland said that it reloaded. The exit code is not enough: `hyprctl` also ends with 0
// when Hyprland answers that it does not know the request.
bool isReloaded(const core::ProgramResult &result)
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

    // One for each report, so each gets its own answer, whatever happened to the one before. Owned
    // by this object as its Qt parent until then.
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
    auto *run = new core::ProgramRun(
        {
            .program = QFile::decodeName(m_info.versionCheck.program.c_str()),
            .arguments = {QStringLiteral("reload")},
            .timeout = m_reloadTimeout,
            .maxOutputBytes = kMaxReloadOutputBytes,
        },
        this);
    connect(run, &core::ProgramRun::finished, this,
            [run, answer](const core::ProgramResult &result) {
                run->deleteLater();
                answer(isReloaded(result) ? core::ReloadResult::Done : core::ReloadResult::Failed);
            });
    run->start();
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

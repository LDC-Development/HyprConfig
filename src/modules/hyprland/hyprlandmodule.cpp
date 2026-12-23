#include "modules/hyprland/hyprlandmodule.h"

#include "core/programrun.h"
#include "modules/hyprland/configtext.h"
#include "modules/hyprland/hyprland.h"

#include <cstdint>
#include <QFile>
#include <QString>
#include <QStringList>
#include <string_view>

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
    : Module(parent), m_info(makeInfo(configFolder, hyprctl))
{
}

void HyprlandModule::setReloadTimeout(std::chrono::milliseconds timeout)
{
    m_reloadTimeout = timeout;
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

} // namespace hyprconfig::modules::hyprland

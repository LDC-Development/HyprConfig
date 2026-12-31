#pragma once

#include "core/module.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <QObject>
#include <QStringList>
#include <span>
#include <string>

class QTimer;

namespace hyprconfig::modules::hyprland {

class OptionQuery;

// How long `hyprctl reload` may take. Hyprland stops the user's config after 1.5 seconds, and the
// core gives up on a module after 5 (core/modulecall.h), so the module answers before that.
inline constexpr std::chrono::milliseconds kReloadTimeout{4000};

// The most that is read from it. The answer is one word, or some lines about what went wrong.
inline constexpr std::size_t kMaxReloadOutputBytes = std::size_t{4} * 1024;

// Hyprland, as the core sees it (docs/contracts/module-interface.md, docs/hyprland-module.md). It
// has one file, `<config>/hypr/hyprconfig.lua`, which only HyprConfig writes.
//
// It never opens a file. Of the user's own config, it only looks whether Caelestia's hypr-user.lua
// is there. The only program it starts is `hyprctl`: with the one argument `reload`, with `eval`
// and the text of trialRequest() (modules/hyprland/trialrequest.h), or as in OptionQuery
// (modules/hyprland/optionquery.h).
class HyprlandModule : public core::Module
{
    Q_OBJECT

  public:
    // The user's config folder and the program `hyprctl`, both absolute. Only main() chooses them.
    HyprlandModule(const std::filesystem::path &configFolder, const std::filesystem::path &hyprctl,
                   QObject *parent = nullptr);
    HyprlandModule(const HyprlandModule &) = delete;
    HyprlandModule &operator=(const HyprlandModule &) = delete;
    HyprlandModule(HyprlandModule &&) = delete;
    HyprlandModule &operator=(HyprlandModule &&) = delete;
    ~HyprlandModule() override;

    // Instead of kReloadTimeout, also for `hyprctl eval`. For tests.
    void setReloadTimeout(std::chrono::milliseconds timeout);
    // Instead of core::kOutsideTimeLimit. For tests.
    void setOutsideTimeLimit(std::chrono::milliseconds limit);

    [[nodiscard]] const core::ModuleInfo &info() const override { return m_info; }

    // The text of `hyprconfig.lua` (configText()). Nothing for any other path.
    [[nodiscard]] std::optional<std::string>
    render(const std::filesystem::path &path,
           std::span<const core::StoredValue> values) const override;

    // By configLines(), isListedByHyprland() and runsOnLockScreen().
    [[nodiscard]] std::vector<std::optional<core::RenderedItem>>
    itemsAt(const std::filesystem::path &path, std::span<const core::StoredValue> values,
            std::span<const std::size_t> lines) const override;
    [[nodiscard]] bool isListed(std::span<const std::string> path,
                                const core::json::Value &item) const override;
    [[nodiscard]] bool worksOnLockScreen(std::span<const std::string> path,
                                         const core::json::Value &item) const override;
    [[nodiscard]] std::span<const core::ReadyCommand> readyCommands() const override;

    // Asks Hyprland to reload when a file was written, whatever changed in it: Hyprland does not
    // always notice by itself (docs/hyprland-module.md §3).
    //
    // `Failed` when Hyprland did not say that it reloaded, for example because it is not running.
    void apply(const core::SaveReport &report) override;

    // Asks Hyprland which options are set (OptionQuery). Past core::kOutsideTimeLimit it stops, and
    // gives no answer: the core has gone on without it.
    void askOutside(const core::OutsideQuestion &question) override;

    // Has Hyprland make the calls of these values now, and then forget them: it loads its files
    // again.
    void tryValues(const core::Trial &trial) override;
    void endTrial(std::uint64_t number) override;

  private:
    // Runs `hyprctl` with these arguments, and tells whether Hyprland answered that it did it.
    void ask(const QStringList &arguments, const std::function<void(bool done)> &tell);

    core::ModuleInfo m_info;
    std::filesystem::path m_caelestiaUserFile; // the Caelestia dotfiles make it, and load it last
    std::unique_ptr<OptionQuery> m_query;      // the last one, which may still run
    QTimer *m_queryLimit = nullptr;            // stops m_query; child of this object
    std::chrono::milliseconds m_reloadTimeout = kReloadTimeout;
};

} // namespace hyprconfig::modules::hyprland

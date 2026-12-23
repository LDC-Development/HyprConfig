#pragma once

#include "core/module.h"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <QObject>
#include <span>
#include <string>

namespace hyprconfig::modules::hyprland {

// How long `hyprctl reload` may take. Hyprland stops the user's config after 1.5 seconds, and the
// core gives up on a module after 5 (core/modulecall.h), so the module answers before that.
inline constexpr std::chrono::milliseconds kReloadTimeout{4000};

// The most that is read from it. The answer is one word, or one line about what went wrong.
inline constexpr std::size_t kMaxReloadOutputBytes = std::size_t{4} * 1024;

// Hyprland, as the core sees it (docs/contracts/module-interface.md, docs/hyprland-module.md). It
// has one file, `<config>/hypr/hyprconfig.lua`, which only HyprConfig writes.
//
// It never opens a file, and never looks at the user's own config. The only program it starts is
// `hyprctl`, with the one argument `reload`.
class HyprlandModule : public core::Module
{
    Q_OBJECT

  public:
    // The user's config folder and the program `hyprctl`, both absolute. Only main() chooses them.
    HyprlandModule(const std::filesystem::path &configFolder, const std::filesystem::path &hyprctl,
                   QObject *parent = nullptr);

    // Instead of kReloadTimeout. For tests.
    void setReloadTimeout(std::chrono::milliseconds timeout);

    [[nodiscard]] const core::ModuleInfo &info() const override { return m_info; }

    // The text of `hyprconfig.lua` (configText()). Nothing for any other path.
    [[nodiscard]] std::optional<std::string>
    render(const std::filesystem::path &path,
           std::span<const core::StoredValue> values) const override;

    // Asks Hyprland to reload when a file was written, whatever changed in it: Hyprland does not
    // always notice by itself (docs/hyprland-module.md §3).
    //
    // `Failed` when Hyprland did not say that it reloaded, for example because it is not running.
    void apply(const core::SaveReport &report) override;

  private:
    core::ModuleInfo m_info;
    std::chrono::milliseconds m_reloadTimeout = kReloadTimeout;
};

} // namespace hyprconfig::modules::hyprland

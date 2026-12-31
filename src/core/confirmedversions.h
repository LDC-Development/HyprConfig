#pragma once

#include "core/schemasyntax.h"

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>

// The untested versions that the user decided to use anyway (docs/contracts/ui-bridge.md §5.2).
// They are kept in the app's own state, so the user is asked once for each version of a target.
namespace hyprconfig::core::version {

class ConfirmedVersions
{
  public:
    // `file` is where they are kept, in the app's state folder. What can't be read there is left
    // out: at worst, the user is asked again. A relative path, as when nobody knows where that
    // folder is, is never read or written: it would lead into the folder the app was started in.
    explicit ConfirmedVersions(std::filesystem::path file);

    [[nodiscard]] bool contains(std::string_view target, schema::Version version) const;

    // Adds a version of the target called `target` (schema-format.md §3), and writes the file. The
    // version counts as confirmed from now on, also when the file can't be written; the result is
    // then false.
    bool add(std::string_view target, schema::Version version);

  private:
    std::filesystem::path m_file;
    std::map<std::string, std::set<schema::Version>, std::less<>> m_versions; // by target
};

} // namespace hyprconfig::core::version

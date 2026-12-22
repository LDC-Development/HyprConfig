#pragma once

#include "core/issue.h"
#include "core/json.h"
#include "core/schemacatalog.h"
#include "core/schemasyntax.h"
#include "core/valueedit.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The values of a target's options: what the user's files hold, and what the user changed since,
// which stays in memory until it is saved (docs/contracts/ui-bridge.md §6.3 and §6.7,
// docs/contracts/schema-format.md §7).
//
// Not here: reading the files, saving, and what to do when a file changes meanwhile.
namespace hyprconfig::core::schema {

// A value that nothing changes. Whoever holds one keeps it alive, but for the `default` of an
// option, which belongs to the catalog.
using SharedValue = std::shared_ptr<const json::Value>;

// A value that the user's files set. `option` is an index in Catalog::options.
struct SavedValue
{
    std::size_t option = 0;
    std::string monitor; // empty for the global scope; the option has this scope
    json::Value value;   // as it was read, valid or not
};

// Where the value that applies comes from (§7).
enum class ValueSource : std::uint8_t
{
    Scope,   // set in the scope itself
    Global,  // a monitor inherits the global value
    Default, // the schema's `default`
    Target,  // the target works it out (`x-defaultFromTarget`)
};

struct EffectiveValue
{
    SharedValue value; // null only for ValueSource::Target
    ValueSource source = ValueSource::Default;
};

// Everywhere below, `option` is an index in Catalog::options, and `monitor` the name of the monitor
// whose values are meant, empty for the global scope.
class OptionValues
{
  public:
    // `catalog` describes `version`, the installed one, and must outlive this object. `saved` has
    // at most one value for each option and scope.
    OptionValues(const Catalog &catalog, Version version, std::vector<SavedValue> saved);
    OptionValues(const Catalog &&catalog, Version version, std::vector<SavedValue> saved) = delete;

    // The value set in a scope, with the user's changes, or null.
    [[nodiscard]] SharedValue value(std::size_t option, std::string_view monitor) const;
    // The value the files set in a scope, or null.
    [[nodiscard]] SharedValue saved(std::size_t option, std::string_view monitor) const;
    // Whether the files set the option in any scope.
    [[nodiscard]] bool isSaved(std::size_t option) const;
    // What applies in a scope, with the user's changes.
    [[nodiscard]] EffectiveValue effective(std::size_t option, std::string_view monitor) const;
    // The monitors that have a value of their own, sorted.
    [[nodiscard]] std::vector<std::string> monitorsWithValue(std::size_t option) const;

    // Whether the `x-when` of the option holds in a scope (§8); true when it has none.
    [[nodiscard]] bool hasEffect(std::size_t option, std::string_view monitor) const;

    // A change is modified until it is saved. One that gives back the saved value is none.
    [[nodiscard]] bool isModified(std::size_t option, std::string_view monitor) const;
    // The scopes where the option is modified: the global one (empty) first, then sorted.
    [[nodiscard]] std::vector<std::string> modifiedScopes(std::size_t option) const;
    // The options that are modified in some scope, in the order of the pages.
    [[nodiscard]] std::vector<std::size_t> modifiedOptions() const;

    // Why no part of the option can be changed in a scope, or nothing. What holds in every scope
    // comes first: NotAvailable, Command, ReadOnly, then NotInScope and UnsupportedMonitor.
    [[nodiscard]] std::optional<IssueCode> lockOf(std::size_t option,
                                                  std::string_view monitor) const;
    // Whether there is a value in the scope, and reset() removes it.
    [[nodiscard]] bool canReset(std::size_t option, std::string_view monitor) const;

    // The changes. Each returns why it was refused, and then nothing changed; empty when it is
    // done. Every issue has its `optionId`.

    // See applyEdit(). An option that is locked refuses every edit, with an empty path.
    [[nodiscard]] std::vector<Issue> edit(std::size_t option, std::string_view monitor,
                                          const ValueEdit &edit);
    // Removes the value from the scope. Refused for an option that holds a command anywhere, also
    // when the value does not set it (§13, rule 4). Without a value there is nothing to do.
    [[nodiscard]] std::vector<Issue> reset(std::size_t option, std::string_view monitor);

    // Drops the change to one option in one scope, and all of them. Always possible.
    void revert(std::size_t option, std::string_view monitor);
    void discard();

  private:
    // The values of an option in one scope. Both are the same object while nothing is modified, and
    // never both null.
    struct Values
    {
        SharedValue saved;
        SharedValue current;
    };
    using Scopes = std::map<std::string, Values, std::less<>>;

    [[nodiscard]] const Values *find(std::size_t option, std::string_view monitor) const;
    [[nodiscard]] std::vector<Issue> refused(std::size_t option, IssueCode code) const;
    void change(std::size_t option, std::string_view monitor, SharedValue value);

    const Catalog &m_catalog;
    Version m_version;
    std::vector<Scopes> m_options; // as in Catalog::options
};

} // namespace hyprconfig::core::schema

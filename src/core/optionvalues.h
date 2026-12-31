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
#include <utility>
#include <vector>

// The values of a target's options: what the user's files hold, and what the user changed since,
// which stays in memory until it is saved (docs/contracts/ui-bridge.md §6.3 and §6.7,
// docs/contracts/schema-format.md §7).
//
// Not here: reading the files, noticing that one changed, and saving.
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
    Outside, // set outside HyprConfig (ui-bridge §6.8)
    Default, // the schema's `default`
    Target,  // the target works it out (`x-defaultFromTarget`)
    Unknown, // not set here, and nobody can tell whether it is set outside
};

// Whether both are the same value, or both none.
[[nodiscard]] bool sameValue(const SharedValue &a, const SharedValue &b);

struct EffectiveValue
{
    // Null only for ValueSource::Target, and for Unknown when the target works the default out.
    // With Unknown, any other value is only the schema's `default`.
    SharedValue value;
    ValueSource source = ValueSource::Default;
};

// What sets an option outside HyprConfig (ui-bridge §6.8).
struct OutsideValue
{
    enum class State : std::uint8_t
    {
        Unknown,
        NotSet,
        Set,
        Joins, // what is there never takes the place of HyprConfig's value (ui-bridge §6.9)
    };

    State state = State::Unknown;
    // Valid, and null unless it is Set. With Joins, a list of what is set elsewhere, each thing
    // with only the fields that the target tells; null when it does not tell.
    SharedValue value;
};

// An option that the user and another program both changed, in one scope and to something else. The
// user's value is value(), and the one now in the file is saved().
struct ValueConflict
{
    std::size_t option = 0;
    std::string monitor; // empty for the global scope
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
    // What sets the option outside HyprConfig, whatever the scope and the user's changes. Unknown
    // while the files set it: the target then can't tell whose value it has. Always Joins for an
    // option that has it.
    [[nodiscard]] OutsideValue outside(std::size_t option) const;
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

    // Asked by lockOf(): whether the file that has the option in a scope can't be written.
    void setReadOnly(std::function<bool(std::size_t, std::string_view)> isReadOnly)
    {
        m_isReadOnly = std::move(isReadOnly);
    }
    // Why no part of the option can be changed in a scope, or nothing. What holds in every scope
    // comes first: NotAvailable, Command, ReadOnly, then NotInScope, UnsupportedMonitor and
    // FileReadOnly.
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

    // Another program changed the files (ui-bridge §10.2). updateSaved() takes what they hold now,
    // as the constructor does, and puts the user's changes back on top. A change stays as it is
    // where the other program changed nothing, and is over where it did the same. Where it did
    // something else, both values stay and wait for resolve().
    void updateSaved(std::vector<SavedValue> saved);
    // What waits for resolve(), in the order of the pages, and as in modifiedScopes() for each
    // option. Nothing may be saved meanwhile. A conflict is also over once the option is not
    // modified there any more.
    [[nodiscard]] std::vector<ValueConflict> conflicts() const;
    // Keeps the user's value as a change that is not saved, or takes the one from the file.
    //
    // The user's value can hold a command as it was before the other program changed it. Keeping it
    // would write the old command back, so it is refused (CommandInside) unless the commands of
    // both are the same (§13, rule 4). NoSuchConflict when there is no conflict there.
    [[nodiscard]] std::vector<Issue> resolve(std::size_t option, std::string_view monitor,
                                             bool keepMine);

    // What is set outside HyprConfig: one for each option of the catalog. Without this call,
    // nothing is. An option in a location that joins has to be Joins in every call.
    void setOutside(std::vector<OutsideValue> values);

  private:
    // The values of an option in one scope. Both are the same object while nothing is modified, and
    // never both null.
    struct Values
    {
        SharedValue saved;
        SharedValue current;
        bool conflict = false; // only while modified
    };
    using Scopes = std::map<std::string, Values, std::less<>>;

    void setSaved(std::vector<SavedValue> saved);
    [[nodiscard]] const Values *find(std::size_t option, std::string_view monitor) const;
    [[nodiscard]] std::vector<Issue> refused(std::size_t option, IssueCode code) const;
    // Sets the value of a scope. A conflict there goes on for as long as the scope is modified.
    void change(std::size_t option, std::string_view monitor, SharedValue value);

    const Catalog &m_catalog;
    Version m_version;
    std::vector<Scopes> m_options;                                   // as in Catalog::options
    std::function<bool(std::size_t, std::string_view)> m_isReadOnly; // may be empty
    std::vector<OutsideValue> m_outside; // the same, or empty when nothing is set outside
};

} // namespace hyprconfig::core::schema

#include "core/valuecheck.h"

#include "core/duplicates.h"
#include "core/groupfields.h"
#include "core/scalarcheck.h"
#include "core/scalarschema.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace hyprconfig::core::schema {

namespace {

using Kind = ValueSchema::Kind;

// The key of a map's entry, which an edit can change, unlike the name of a group's field.
struct EntryKey
{
    std::string_view key;
};

// A step of a path. A name or key is only copied for the issues that are returned.
using Step = std::variant<std::string_view, EntryKey, std::size_t>;

// What is wrong at a place. It is only the code where a field is missing.
struct Fault
{
    IssueCode code = IssueCode::WrongType;
    const json::Value *value = nullptr; // the value that is wrong
    const std::string *key = nullptr;   // the key that is wrong
    std::size_t excess = 0;             // how far a count is outside its bounds
};

struct Problem
{
    Fault fault;
    std::vector<Step> path;
};

// Whether both are null, or equal.
template <typename T> bool sameTarget(const T *a, const T *b)
{
    return a == nullptr || b == nullptr ? a == b : *a == *b;
}

// Whether `now` is the problem `old` of the value that an edit started from.
bool isStill(const Problem &now, const Problem &old)
{
    const auto sameStep = [](const Step &a, const Step &b) {
        const auto *field = std::get_if<std::string_view>(&a);
        return a.index() == b.index() &&
               (field == nullptr || *field == std::get<std::string_view>(b));
    };
    return now.fault.code == old.fault.code && now.fault.excess <= old.fault.excess &&
           std::ranges::equal(now.path, old.path, sameStep) &&
           sameTarget(now.fault.key, old.fault.key) && sameTarget(now.fault.value, old.fault.value);
}

// Walks a value next to its schema. The recursion is bounded by the schema's nesting limit, and the
// work by the size of the value: a group's fields are only walked to name the missing ones, which
// adds a problem or uses up an old one every time, and it stops at `limit` problems.
class Validator
{
  public:
    explicit Validator(std::size_t limit) : m_limit(limit) {}

    // Also checks what is in a list or map that holds too many.
    void lookIntoEverything() { m_everything = true; }
    // Leaves these out, each of them once.
    void leaveOut(std::vector<Problem> old) { m_old = std::move(old); }

    // NOLINTNEXTLINE(misc-no-recursion)
    void check(const ValueSchema &node, const json::Value &value)
    {
        const ValueSchema &schema = resolved(node);
        switch (schema.kind) {
        case Kind::Scalar:
            checkScalar(schema.scalar, value);
            return;
        case Kind::List:
            checkList(schema, value);
            return;
        case Kind::Group:
            checkGroup(schema, value);
            return;
        case Kind::Map:
            checkMap(schema, value);
            return;
        case Kind::Ref:
            break; // resolved() never returns one
        }
        report({.code = IssueCode::WrongType, .value = &value});
    }

    // They point into the schema and the value.
    [[nodiscard]] std::vector<Problem> takeProblems() { return std::move(m_problems); }

    [[nodiscard]] std::vector<Issue> issues() const
    {
        std::vector<Issue> issues;
        issues.reserve(m_problems.size());
        for (const Problem &problem : m_problems) {
            Issue issue{.code = problem.fault.code, .path = {}, .optionId = {}};
            issue.path.reserve(problem.path.size());
            for (const Step &step : problem.path) {
                if (const auto *index = std::get_if<std::size_t>(&step)) {
                    issue.path.emplace_back(*index);
                } else if (const auto *entry = std::get_if<EntryKey>(&step)) {
                    issue.path.emplace_back(std::string(entry->key));
                } else {
                    issue.path.emplace_back(std::string(std::get<std::string_view>(step)));
                }
            }
            issues.push_back(std::move(issue));
        }
        return issues;
    }

  private:
    [[nodiscard]] bool full() const { return m_problems.size() >= m_limit; }

    // Adds a problem at the current path. False when it is an old one.
    bool report(const Fault &fault)
    {
        if (full()) {
            return true;
        }
        Problem problem{.fault = fault, .path = m_path};
        const auto old = std::ranges::find_if(
            m_old, [&problem](const Problem &other) { return isStill(problem, other); });
        if (old != m_old.end()) {
            m_old.erase(old);
            return false;
        }
        m_problems.push_back(std::move(problem));
        return true;
    }

    void reportAt(Step step, const Fault &fault)
    {
        m_path.push_back(step);
        report(fault);
        m_path.pop_back();
    }

    // NOLINTNEXTLINE(misc-no-recursion)
    void checkAt(Step step, const ValueSchema &schema, const json::Value &value)
    {
        m_path.push_back(step);
        check(schema, value);
        m_path.pop_back();
    }

    // Reports a count outside its bounds. False when it is too large to look at the content.
    bool checkCount(std::size_t count, std::size_t low, std::size_t high, IssueCode tooFew,
                    IssueCode tooMany)
    {
        if (count > high) {
            const bool isNew = report({.code = tooMany, .excess = count - high});
            return m_everything || !isNew;
        }
        if (count < low) {
            report({.code = tooFew, .excess = low - count});
        }
        return true;
    }

    void checkScalar(const ScalarSchema &schema, const json::Value &value)
    {
        if (value.kind() == json::Kind::Array && listsArrayOfString(schema)) {
            checkStrings(schema, value.items());
        } else if (const std::optional<IssueCode> code = checkValue(schema, value)) {
            report({.code = *code, .value = &value});
        }
    }

    // An `array-of-string`. checkValue() knows these rules too, but not which item is at fault.
    void checkStrings(const ScalarSchema &schema, std::span<const json::Value> items)
    {
        if (!checkCount(items.size(), schema.minItems, schema.maxItems, IssueCode::TooFewItems,
                        IssueCode::TooManyItems)) {
            return;
        }
        for (std::size_t i = 0; i < items.size() && !full(); ++i) {
            if (items[i].kind() != json::Kind::String) {
                reportAt(i, {.code = IssueCode::WrongType, .value = &items[i]});
            } else if (const auto code = checkString(items[i].string(), schema.string)) {
                reportAt(i, {.code = *code, .value = &items[i]});
            }
        }
    }

    // NOLINTNEXTLINE(misc-no-recursion)
    void checkList(const ValueSchema &schema, const json::Value &value)
    {
        if (value.kind() != json::Kind::Array) {
            report({.code = IssueCode::WrongType, .value = &value});
            return;
        }
        const auto items = value.items();
        if (!checkCount(items.size(), schema.minItems, schema.maxItems, IssueCode::TooFewItems,
                        IssueCode::TooManyItems)) {
            return;
        }
        for (std::size_t i = 0; i < items.size() && !full(); ++i) {
            checkAt(i, *schema.items, items[i]);
        }
        if (full()) {
            return;
        }
        for (const std::size_t index :
             schema.uniqueItems ? duplicateItems(items) : repeatedItems(schema, items)) {
            reportAt(index, {.code = IssueCode::DuplicateItem, .value = &items[index]});
        }
    }

    // NOLINTNEXTLINE(misc-no-recursion)
    void checkGroup(const ValueSchema &schema, const json::Value &value)
    {
        if (value.kind() != json::Kind::Object) {
            report({.code = IssueCode::WrongType, .value = &value});
            return;
        }
        std::size_t requiredSeen = 0;
        for (const json::Member &member : value.members()) {
            if (full()) {
                return;
            }
            if (const Field *field = schema.findField(member.key)) {
                checkAt(std::string_view(field->name), *field->schema, member.value);
                requiredSeen += field->required ? 1 : 0;
            }
        }
        // Keys are unique, so each member seen is a different field.
        if (requiredSeen == schema.requiredFields) {
            return;
        }
        for (const Field &field : schema.fields) {
            if (full()) {
                return;
            }
            if (field.required && value.find(field.name) == nullptr) {
                reportAt(std::string_view(field.name), {.code = IssueCode::MissingField});
            }
        }
    }

    // NOLINTNEXTLINE(misc-no-recursion)
    void checkMap(const ValueSchema &schema, const json::Value &value)
    {
        if (value.kind() != json::Kind::Object) {
            report({.code = IssueCode::WrongType, .value = &value});
            return;
        }
        const auto entries = value.members();
        if (!checkCount(entries.size(), schema.minEntries, schema.maxEntries,
                        IssueCode::TooFewEntries, IssueCode::TooManyEntries)) {
            return;
        }
        for (const json::Member &entry : entries) {
            if (full()) {
                return;
            }
            const EntryKey step{entry.key};
            if (checkString(entry.key, schema.keys)) {
                reportAt(step, {.code = IssueCode::BadKey, .key = &entry.key});
            }
            checkAt(step, *schema.entries, entry.value);
        }
    }

    std::size_t m_limit;
    bool m_everything = false;
    std::vector<Problem> m_old;
    std::vector<Step> m_path;
    std::vector<Problem> m_problems;
};

// Adds the locks that `node` puts on itself and on every part below it. What is written next to a
// `$ref` and what its definition says both count, so neither can unlock the other.
void addLocks(SchemaPart &part, const ValueSchema &node)
{
    const ValueSchema &shape = resolved(node);
    // A scalar keeps its flags in `scalar`, any other kind in the node; the unused ones are false.
    part.readOnly = part.readOnly || node.readOnly || shape.readOnly || shape.scalar.readOnly;
    part.executes = part.executes || shape.executes || shape.scalar.executes;
}

} // namespace

std::vector<Issue> validateValue(const ValueSchema &schema, const json::Value &value)
{
    Validator validator(kMaxValueIssues);
    validator.check(schema, value);
    return validator.issues();
}

std::vector<Issue> validateChange(const ValueSchema &schema, const json::Value *before,
                                  const json::Value &value)
{
    Validator validator(kMaxValueIssues);
    if (before != nullptr) {
        Validator old(kMaxOldIssues);
        old.lookIntoEverything();
        old.check(schema, *before);
        validator.leaveOut(old.takeProblems());
    }
    validator.check(schema, value);
    return validator.issues();
}

SchemaPart schemaAt(const ValueSchema &schema, std::span<const ValuePathStep> path)
{
    SchemaPart part{.schema = &schema};
    addLocks(part, schema);
    for (const ValuePathStep &step : path) {
        const ValueSchema &node = resolved(*part.schema);
        const auto *key = std::get_if<std::string>(&step);
        if (part.stringItem) {
            return {}; // nothing is inside a string
        }
        if (key == nullptr && node.kind == Kind::List) {
            part.schema = node.items.get();
        } else if (key == nullptr && node.kind == Kind::Scalar && listsArrayOfString(node.scalar)) {
            part.stringItem = true; // still the same node, whose locks are already there
        } else if (key != nullptr && node.kind == Kind::Map) {
            part.schema = node.entries.get();
        } else if (key != nullptr && node.kind == Kind::Group) {
            const Field *field = node.findField(*key);
            if (field == nullptr) {
                return {};
            }
            part.schema = field->schema.get();
        } else {
            return {};
        }
        addLocks(part, *part.schema);
    }
    return part;
}

} // namespace hyprconfig::core::schema

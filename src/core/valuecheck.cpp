#include "core/valuecheck.h"

#include "core/duplicates.h"
#include "core/scalarcheck.h"
#include "core/scalarschema.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace hyprconfig::core::schema {

namespace {

using Kind = ValueSchema::Kind;

// Walks a value next to its schema. The recursion is bounded by the schema's nesting limit, and the
// work by the size of the value: a group's fields are only walked to name the missing ones, which
// adds a problem every time, and it stops at kMaxValueIssues.
class Validator
{
  public:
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
        report(IssueCode::WrongType);
    }

    [[nodiscard]] std::vector<Issue> takeIssues() { return std::move(m_issues); }

  private:
    // A step of the current path. A key is only copied when a problem is reported.
    using Step = std::variant<std::string_view, std::size_t>;

    [[nodiscard]] bool full() const { return m_issues.size() >= kMaxValueIssues; }

    void report(IssueCode code)
    {
        if (full()) {
            return;
        }
        Issue issue{.code = code, .path = {}, .optionId = {}};
        issue.path.reserve(m_path.size());
        for (const Step &step : m_path) {
            if (const auto *key = std::get_if<std::string_view>(&step)) {
                issue.path.emplace_back(std::string(*key));
            } else if (const auto *index = std::get_if<std::size_t>(&step)) {
                issue.path.emplace_back(*index);
            }
        }
        m_issues.push_back(std::move(issue));
    }

    void reportAt(Step step, IssueCode code)
    {
        m_path.push_back(step);
        report(code);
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
            report(tooMany);
            return false;
        }
        if (count < low) {
            report(tooFew);
        }
        return true;
    }

    void checkScalar(const ScalarSchema &schema, const json::Value &value)
    {
        if (value.kind() == json::Kind::Array && listsArrayOfString(schema)) {
            checkStrings(schema, value.items());
        } else if (const std::optional<IssueCode> code = checkValue(schema, value)) {
            report(*code);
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
                reportAt(i, IssueCode::WrongType);
            } else if (const auto code = checkString(items[i].string(), schema.string)) {
                reportAt(i, *code);
            }
        }
    }

    // NOLINTNEXTLINE(misc-no-recursion)
    void checkList(const ValueSchema &schema, const json::Value &value)
    {
        if (value.kind() != json::Kind::Array) {
            report(IssueCode::WrongType);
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
        if (schema.uniqueItems && !full()) {
            for (const std::size_t index : duplicateItems(items)) {
                reportAt(index, IssueCode::DuplicateItem);
            }
        }
    }

    // NOLINTNEXTLINE(misc-no-recursion)
    void checkGroup(const ValueSchema &schema, const json::Value &value)
    {
        if (value.kind() != json::Kind::Object) {
            report(IssueCode::WrongType);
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
                reportAt(std::string_view(field.name), IssueCode::MissingField);
            }
        }
    }

    // NOLINTNEXTLINE(misc-no-recursion)
    void checkMap(const ValueSchema &schema, const json::Value &value)
    {
        if (value.kind() != json::Kind::Object) {
            report(IssueCode::WrongType);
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
            const std::string_view key = entry.key;
            if (checkString(key, schema.keys)) {
                reportAt(key, IssueCode::BadKey);
            }
            checkAt(key, *schema.entries, entry.value);
        }
    }

    std::vector<Step> m_path;
    std::vector<Issue> m_issues;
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
    Validator validator;
    validator.check(schema, value);
    return validator.takeIssues();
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

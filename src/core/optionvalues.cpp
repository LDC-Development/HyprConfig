#include "core/optionvalues.h"

#include "core/optionrules.h"
#include "core/scalarcheck.h"
#include "core/schemastorage.h"
#include "core/valuecheck.h"
#include "core/valueschema.h"

#include <algorithm>
#include <iterator>
#include <utility>
#include <variant>

namespace hyprconfig::core::schema {

OptionValues::OptionValues(const Catalog &catalog, Version version, std::vector<SavedValue> saved)
    : m_catalog(catalog), m_version(version), m_options(catalog.options.size())
{
    for (SavedValue &entry : saved) {
        const auto value = std::make_shared<const json::Value>(std::move(entry.value));
        m_options[entry.option].insert_or_assign(std::move(entry.monitor),
                                                 Values{.saved = value, .current = value});
    }
}

SharedValue OptionValues::value(std::size_t option, std::string_view monitor) const
{
    const Values *values = find(option, monitor);
    return values != nullptr ? values->current : nullptr;
}

SharedValue OptionValues::saved(std::size_t option, std::string_view monitor) const
{
    const Values *values = find(option, monitor);
    return values != nullptr ? values->saved : nullptr;
}

bool OptionValues::isSaved(std::size_t option) const
{
    return std::ranges::any_of(m_options[option],
                               [](const auto &scope) { return scope.second.saved != nullptr; });
}

EffectiveValue OptionValues::effective(std::size_t option, std::string_view monitor) const
{
    if (SharedValue own = value(option, monitor)) {
        return {.value = std::move(own), .source = ValueSource::Scope};
    }
    if (SharedValue global = value(option, {})) {
        return {.value = std::move(global), .source = ValueSource::Global};
    }
    const Option &schema = m_catalog.options[option];
    if (schema.defaultFromTarget) {
        return {.value = nullptr, .source = ValueSource::Target};
    }
    // A pointer that owns nothing: the default belongs to the catalog.
    return {
        .value = SharedValue(SharedValue(), annotations(schema.value).defaultValue),
        .source = ValueSource::Default,
    };
}

std::vector<std::string> OptionValues::monitorsWithValue(std::size_t option) const
{
    std::vector<std::string> monitors;
    for (const auto &[monitor, values] : m_options[option]) {
        if (!monitor.empty() && values.current != nullptr) {
            monitors.push_back(monitor);
        }
    }
    return monitors;
}

bool OptionValues::hasEffect(std::size_t option, std::string_view monitor) const
{
    const std::optional<Condition> &when = m_catalog.options[option].when;
    // A condition never refers to an option whose default the target works out (§8), so there is
    // always a value. This object or the catalog keeps it.
    const auto effectiveValue = [this, monitor](std::size_t other) -> const json::Value & {
        return *effective(other, monitor).value;
    };
    return !when || conditionHolds(m_catalog, *when, effectiveValue);
}

bool OptionValues::isModified(std::size_t option, std::string_view monitor) const
{
    const Values *values = find(option, monitor);
    return values != nullptr && values->current != values->saved;
}

std::vector<std::string> OptionValues::modifiedScopes(std::size_t option) const
{
    std::vector<std::string> scopes;
    for (const auto &[monitor, values] : m_options[option]) {
        if (values.current != values.saved) {
            scopes.push_back(monitor);
        }
    }
    return scopes;
}

std::vector<std::size_t> OptionValues::modifiedOptions() const
{
    std::vector<std::size_t> modified;
    for (const Page &page : m_catalog.pages) {
        for (const Section &section : page.sections) {
            std::ranges::copy_if(
                section.options, std::back_inserter(modified),
                [this](std::size_t option) { return !modifiedScopes(option).empty(); });
        }
    }
    return modified;
}

std::optional<IssueCode> OptionValues::lockOf(std::size_t option, std::string_view monitor) const
{
    const Option &schema = m_catalog.options[option];
    if (!existsIn(schema, m_version)) {
        return IssueCode::NotAvailable;
    }
    const SchemaPart whole = schemaAt(schema.value, {});
    if (whole.executes) {
        return IssueCode::Command;
    }
    if (whole.readOnly) {
        return IssueCode::ReadOnly;
    }
    if (monitor.empty() ? !schema.global : !schema.monitor) {
        return IssueCode::NotInScope;
    }
    if (!monitor.empty() && !isMonitorName(monitor)) {
        return IssueCode::UnsupportedMonitor;
    }
    return std::nullopt;
}

bool OptionValues::canReset(std::size_t option, std::string_view monitor) const
{
    return value(option, monitor) != nullptr && !lockOf(option, monitor) &&
           !detail::ContentsReader().read(m_catalog.options[option].value).hasCommand;
}

std::vector<Issue> OptionValues::edit(std::size_t option, std::string_view monitor,
                                      const ValueEdit &edit)
{
    if (const std::optional<IssueCode> lock = lockOf(option, monitor)) {
        return refused(option, *lock);
    }
    const EffectiveValue now = effective(option, monitor);
    const CurrentValue current = now.source == ValueSource::Scope
                                     ? CurrentValue{.set = now.value.get()}
                                     : CurrentValue{.inherited = now.value.get()};
    auto result = applyEdit(m_catalog.options[option].value, current, edit);
    if (auto *issues = std::get_if<std::vector<Issue>>(&result)) {
        for (Issue &issue : *issues) {
            issue.optionId = m_catalog.options[option].id;
        }
        return std::move(*issues);
    }
    change(option, monitor,
           std::make_shared<const json::Value>(std::move(std::get<json::Value>(result))));
    return {};
}

std::vector<Issue> OptionValues::reset(std::size_t option, std::string_view monitor)
{
    if (const std::optional<IssueCode> lock = lockOf(option, monitor)) {
        return refused(option, *lock);
    }
    if (detail::ContentsReader().read(m_catalog.options[option].value).hasCommand) {
        return refused(option, IssueCode::CommandInside);
    }
    change(option, monitor, nullptr);
    return {};
}

void OptionValues::revert(std::size_t option, std::string_view monitor)
{
    change(option, monitor, saved(option, monitor));
}

void OptionValues::discard()
{
    for (Scopes &scopes : m_options) {
        std::erase_if(scopes, [](const auto &scope) { return scope.second.saved == nullptr; });
        for (auto &[monitor, values] : scopes) {
            values.current = values.saved;
        }
    }
}

const OptionValues::Values *OptionValues::find(std::size_t option, std::string_view monitor) const
{
    const auto found = m_options[option].find(monitor);
    return found != m_options[option].end() ? &found->second : nullptr;
}

std::vector<Issue> OptionValues::refused(std::size_t option, IssueCode code) const
{
    std::vector<Issue> issues;
    issues.push_back({.code = code, .path = {}, .optionId = m_catalog.options[option].id});
    return issues;
}

void OptionValues::change(std::size_t option, std::string_view monitor, SharedValue value)
{
    SharedValue before = saved(option, monitor);
    if (value != nullptr && before != nullptr &&
        givesBack(m_catalog.options[option].value, *before, *value)) {
        value = before;
    }
    Scopes &scopes = m_options[option];
    if (value == nullptr && before == nullptr) {
        if (const auto found = scopes.find(monitor); found != scopes.end()) {
            scopes.erase(found);
        }
        return;
    }
    scopes.insert_or_assign(std::string(monitor),
                            Values{.saved = std::move(before), .current = std::move(value)});
}

} // namespace hyprconfig::core::schema

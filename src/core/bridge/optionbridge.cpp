#include "core/bridge/optionbridge.h"

#include "core/bridge/pagebridge.h"
#include "core/bridge/qmlvalue.h"
#include "core/bridge/targetbridge.h"
#include "core/issue.h"
#include "core/optionrules.h"
#include "core/schemabindings.h"
#include "core/valuecheck.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hyprconfig::bridge {

namespace schema = core::schema;

namespace {

OptionBridge::LockReason toLockReason(std::optional<core::IssueCode> lock)
{
    if (!lock) {
        return OptionBridge::NotLocked;
    }
    switch (*lock) {
    case core::IssueCode::NotAvailable:
        return OptionBridge::NotAvailable;
    case core::IssueCode::Command:
        return OptionBridge::Command;
    case core::IssueCode::ReadOnly:
        return OptionBridge::ReadOnly;
    case core::IssueCode::FileReadOnly:
        return OptionBridge::FileReadOnly;
    default: // the target never takes the name of an unsupported monitor as its scope
        return OptionBridge::NotInScope;
    }
}

} // namespace

OptionBridge::OptionBridge(std::size_t index, const schema::Option &option,
                           const schema::Translation &translation, TargetBridge *target)
    : QObject(target), m_index(index), m_option(option),
      m_schema(option.value, {.at = option.id, .name = {}}, translation, this),
      m_keywords(toQStringList(schema::searchWords(option, translation))),
      m_disabledHint(toQString(translation.text(option.id, "whenHint", option.whenHint))),
      m_target(target)
{
    if (option.deprecation) {
        m_deprecationMessage =
            toQString(translation.text(option.id, "deprecation", option.deprecation->message));
    }
}

OptionBridge::State OptionBridge::update()
{
    const schema::OptionValues &values = m_target->values();
    const std::string scope = toText(m_target->scopeMonitor());
    const bool ready = m_target->status() == TargetBridge::Ready;
    State state{
        .value = values.value(m_index, scope),
        .saved = values.saved(m_index, scope),
        .effective = values.effective(m_index, scope),
        .outside = values.outside(m_index),
        .overriddenOn = toQStringList(values.monitorsWithValue(m_index)),
        .modifiedScopes = toQStringList(values.modifiedScopes(m_index)),
        .problems = {},
        .lockReason = ready ? toLockReason(values.lockOf(m_index, scope)) : TargetNotReady,
        .inScope = scope.empty() ? m_option.global : m_option.monitor,
        .isModified = values.isModified(m_index, scope),
        .resettable = ready && values.canReset(m_index, scope),
        .hidden = !schema::existsIn(m_option, m_target->version()) ||
                  (deprecated() && !values.isSaved(m_index)),
        .disabled = !values.hasEffect(m_index, scope),
    };
    if (state.value != nullptr) {
        state.problems = schema::validateValue(m_option.value, *state.value);
    }
    return std::exchange(m_state, std::move(state));
}

void OptionBridge::tellChanges(const State &before, const State &now)
{
    const auto tell = [this](bool changed, void (OptionBridge::*signal)()) {
        if (changed) {
            emit(this->*signal)();
        }
    };
    const auto set = [](const State &state) { return state.value != nullptr; };
    const auto ineffective = [&set](const State &state) { return set(state) && state.disabled; };
    tell(before.inScope != now.inScope, &OptionBridge::inScopeChanged);
    tell(set(before) != set(now), &OptionBridge::isSetChanged);
    tell(!schema::sameValue(before.value, now.value), &OptionBridge::valueChanged);
    tell(!schema::sameValue(before.effective.value, now.effective.value),
         &OptionBridge::effectiveValueChanged);
    tell(before.effective.source != now.effective.source, &OptionBridge::effectiveSourceChanged);
    tell(before.outside.state != now.outside.state, &OptionBridge::outsideChanged);
    tell(!schema::sameValue(outsideValueOf(before), outsideValueOf(now)),
         &OptionBridge::outsideValueChanged);
    tell(!schema::sameValue(itemsOutsideOf(before), itemsOutsideOf(now)),
         &OptionBridge::itemsOutsideChanged);
    tell(before.overriddenOn != now.overriddenOn, &OptionBridge::overriddenOnChanged);
    tell(!schema::sameValue(before.saved, now.saved), &OptionBridge::savedValueChanged);
    tell(before.isModified != now.isModified, &OptionBridge::isModifiedChanged);
    tell(before.modifiedScopes != now.modifiedScopes, &OptionBridge::modifiedScopesChanged);
    tell(before.lockReason != now.lockReason, &OptionBridge::lockReasonChanged);
    tell(before.resettable != now.resettable, &OptionBridge::resettableChanged);
    tell(before.hidden != now.hidden, &OptionBridge::hiddenChanged);
    tell(before.disabled != now.disabled, &OptionBridge::disabledChanged);
    tell(ineffective(before) != ineffective(now), &OptionBridge::ineffectiveChanged);
    tell(before.problems != now.problems, &OptionBridge::problemsChanged);
}

QString OptionBridge::id() const
{
    return toQString(m_option.id);
}

OptionPageBridge *OptionBridge::page() const
{
    return m_section != nullptr ? m_section->page() : nullptr;
}

QStringList OptionBridge::scopes() const
{
    QStringList scopes;
    if (m_option.global) {
        scopes.append(QStringLiteral("global"));
    }
    if (m_option.monitor) {
        scopes.append(QStringLiteral("monitor"));
    }
    return scopes;
}

OptionBridge::Apply OptionBridge::applyMode() const
{
    switch (m_option.apply) {
    case schema::ApplyMode::Live:
        return Live;
    case schema::ApplyMode::Reload:
        return Reload;
    case schema::ApplyMode::Restart:
        break;
    }
    return Restart;
}

OptionBridge *OptionBridge::replacement() const
{
    if (!m_option.deprecation || !m_option.deprecation->replacement) {
        return nullptr;
    }
    return m_target->optionAt(*m_option.deprecation->replacement);
}

QString OptionBridge::since() const
{
    return m_option.since ? toQString(*m_option.since) : QString();
}

QString OptionBridge::until() const
{
    return m_option.until ? toQString(*m_option.until) : QString();
}

bool OptionBridge::joins() const
{
    const std::optional<schema::Place> &place = m_target->bindingAt(m_index).global;
    return place.has_value() && place->joins;
}

OptionBridge::Source OptionBridge::effectiveSource() const
{
    switch (m_state.effective.source) {
    case schema::ValueSource::Scope:
        return FromScope;
    case schema::ValueSource::Global:
        return FromGlobal;
    case schema::ValueSource::Outside:
        return FromOutside;
    case schema::ValueSource::Default:
        return FromDefault;
    case schema::ValueSource::Target:
        return FromTarget;
    case schema::ValueSource::Unknown:
        break;
    }
    return NotSetHere;
}

OptionBridge::Outside OptionBridge::outside() const
{
    switch (m_state.outside.state) {
    case schema::OutsideValue::State::NotSet:
    case schema::OutsideValue::State::Joins:
        return NotSetOutside;
    case schema::OutsideValue::State::Set:
        return SetOutside;
    case schema::OutsideValue::State::Unknown:
        break;
    }
    return OutsideUnknown;
}

schema::SharedValue OptionBridge::outsideValueOf(const State &state)
{
    return state.outside.state == schema::OutsideValue::State::Set ? state.outside.value : nullptr;
}

schema::SharedValue OptionBridge::itemsOutsideOf(const State &state)
{
    return state.outside.state == schema::OutsideValue::State::Joins ? state.outside.value
                                                                     : nullptr;
}

QVariant OptionBridge::valueIn(const QString &monitor) const
{
    return forQml(m_target->values().value(m_index, toText(monitor)));
}

QVariant OptionBridge::savedValueIn(const QString &monitor) const
{
    return forQml(m_target->values().saved(m_index, toText(monitor)));
}

bool OptionBridge::isSetIn(const QString &monitor) const
{
    return m_target->values().value(m_index, toText(monitor)) != nullptr;
}

QList<OptionBridge *> OptionBridge::disabledBy() const
{
    QList<OptionBridge *> options;
    if (m_option.when) {
        for (const std::size_t option : schema::optionsIn(*m_option.when)) {
            options.append(m_target->optionAt(option));
        }
    }
    return options;
}

ValueSchemaBridge *OptionBridge::schemaAt(const QVariantList &path)
{
    const std::optional<schema::ValuePath> part = toPath(path);
    return part ? nodeAt(*part) : nullptr;
}

ValueSchemaBridge *OptionBridge::nodeAt(const schema::ValuePath &path)
{
    ValueSchemaBridge *node = &m_schema;
    for (const core::ValuePathStep &step : path) {
        node = node->below(step);
        if (node == nullptr) {
            return nullptr;
        }
    }
    return node;
}

QList<IssueValue> OptionBridge::problems()
{
    QList<IssueValue> problems;
    for (const core::Issue &issue : m_state.problems) {
        problems.append(forQml(issue));
    }
    return problems;
}

EditResultValue OptionBridge::set(const QVariant &value)
{
    return edit(schema::SetPart{.path = {}, .value = toJson(value)});
}

EditResultValue OptionBridge::setAt(const QVariantList &path, const QVariant &value)
{
    std::optional<schema::ValuePath> part = toPath(path);
    return part ? edit(schema::SetPart{.path = *std::move(part), .value = toJson(value)})
                : badPath(path);
}

EditResultValue OptionBridge::insertAt(const QVariantList &listPath, const QVariant &index,
                                       const QVariant &value)
{
    std::optional<schema::ValuePath> list = toPath(listPath);
    const std::optional<std::size_t> at = toIndex(index);
    if (!list || !at) {
        return badPath(listPath);
    }
    return edit(schema::InsertItem{
        .list = *std::move(list),
        .index = *at,
        .value = toJson(value),
    });
}

EditResultValue OptionBridge::removeAt(const QVariantList &path)
{
    std::optional<schema::ValuePath> part = toPath(path);
    return part ? edit(schema::RemovePart{.path = *std::move(part)}) : badPath(path);
}

EditResultValue OptionBridge::move(const QVariantList &listPath, const QVariant &from,
                                   const QVariant &to)
{
    std::optional<schema::ValuePath> list = toPath(listPath);
    const std::optional<std::size_t> first = toIndex(from);
    const std::optional<std::size_t> last = toIndex(to);
    if (!list || !first || !last) {
        return badPath(listPath);
    }
    return edit(schema::MoveItem{
        .list = *std::move(list),
        .from = *first,
        .to = *last,
    });
}

EditResultValue OptionBridge::addEntry(const QVariantList &mapPath, const QString &key,
                                       const QVariant &value)
{
    std::optional<schema::ValuePath> map = toPath(mapPath);
    return map ? edit(schema::AddEntry{
                     .map = *std::move(map),
                     .key = toText(key),
                     .value = toJson(value),
                 })
               : badPath(mapPath);
}

EditResultValue OptionBridge::renameKey(const QVariantList &mapPath, const QString &oldKey,
                                        const QString &newKey)
{
    std::optional<schema::ValuePath> map = toPath(mapPath);
    return map ? edit(schema::RenameKey{
                     .map = *std::move(map),
                     .oldKey = toText(oldKey),
                     .newKey = toText(newKey),
                 })
               : badPath(mapPath);
}

EditResultValue OptionBridge::reset()
{
    return change([this](schema::OptionValues &values, std::string_view scope) {
        return values.reset(m_index, scope);
    });
}

EditResultValue OptionBridge::revert()
{
    return change([this](schema::OptionValues &values, std::string_view scope) {
        values.revert(m_index, scope);
        return std::vector<core::Issue>{};
    });
}

EditResultValue OptionBridge::revertIn(const QString &monitor)
{
    return change([this, &monitor](schema::OptionValues &values, std::string_view /*scope*/) {
        values.revert(m_index, toText(monitor));
        return std::vector<core::Issue>{};
    });
}

QVariant OptionBridge::forQml(const schema::SharedValue &value) const
{
    return value != nullptr ? toQml(m_option.value, *value) : QVariant();
}

IssueValue OptionBridge::aboutItem(core::IssueCode code, std::size_t item) const
{
    // Only that item, because a long list can have a notice for each of them.
    const schema::ValueSchema &shape = schema::resolved(m_option.value);
    const schema::SharedValue list = m_target->values().saved(m_index, {});
    QVariant saved;
    if (shape.kind == schema::ValueSchema::Kind::List && list != nullptr &&
        item < list->items().size()) {
        saved = toQml(*shape.items, list->items()[item]);
    }
    IssueValue notice = IssueValue::aboutItem(code, m_schema.itemSummary(saved));
    notice.path = {static_cast<double>(item)};
    notice.optionId = id();
    return notice;
}

IssueValue OptionBridge::forQml(const core::Issue &issue)
{
    IssueValue result = IssueValue::from(issue, nodeAt(issue.path));
    result.optionId = id();
    return result;
}

EditResultValue OptionBridge::edit(const schema::ValueEdit &edit)
{
    return change([this, &edit](schema::OptionValues &values, std::string_view scope) {
        return values.edit(m_index, scope, edit);
    });
}

EditResultValue OptionBridge::change(
    const std::function<std::vector<core::Issue>(schema::OptionValues &, std::string_view)> &change)
{
    std::vector<core::Issue> issues;
    if (const auto code = m_target->refuseEdit()) {
        issues.push_back({.code = *code, .path = {}, .optionId = {}});
    } else {
        issues = change(m_target->values(), toText(m_target->scopeMonitor()));
    }
    EditResultValue result;
    for (const core::Issue &issue : issues) {
        result.issues.append(forQml(issue));
    }
    if (result.ok()) {
        m_target->valueChanged(m_index);
    }
    return result;
}

EditResultValue OptionBridge::badPath(const QVariantList &path)
{
    // A target that takes no edit says that first, as in change().
    const auto code = m_target->refuseEdit();
    IssueValue issue = forQml(
        core::Issue{.code = code.value_or(core::IssueCode::BadPath), .path = {}, .optionId = {}});
    if (!code) {
        issue.path = path;
    }
    return {.issues = {std::move(issue)}};
}

} // namespace hyprconfig::bridge

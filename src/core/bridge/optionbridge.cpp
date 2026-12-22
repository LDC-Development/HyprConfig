#include "core/bridge/optionbridge.h"

#include "core/bridge/pagebridge.h"
#include "core/bridge/qmlvalue.h"
#include "core/bridge/targetbridge.h"
#include "core/issue.h"
#include "core/optionrules.h"

#include <cstddef>
#include <optional>

namespace hyprconfig::bridge {

namespace schema = core::schema;

OptionBridge::OptionBridge(const schema::Option &option, const schema::Translation &translation,
                           TargetBridge *target)
    : QObject(target), m_option(option),
      m_schema(option.value, {.at = option.id, .name = {}}, translation, this),
      m_keywords(toQStringList(schema::searchWords(option, translation))), m_target(target)
{
    if (option.deprecation) {
        m_deprecationMessage =
            toQString(translation.text(option.id, "deprecation", option.deprecation->message));
    }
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

QVariant OptionBridge::effectiveValue() const
{
    return m_option.defaultFromTarget ? QVariant() : defaultValue();
}

OptionBridge::Source OptionBridge::effectiveSource() const
{
    return m_option.defaultFromTarget ? FromTarget : FromDefault;
}

OptionBridge::LockReason OptionBridge::lockReason() const
{
    if (TargetBridge::status() != TargetBridge::Ready) {
        return TargetNotReady;
    }
    if (!existsInTarget()) {
        return NotAvailable;
    }
    if (executes()) {
        return Command;
    }
    if (readOnly()) {
        return ReadOnly;
    }
    return inScope() ? NotLocked : NotInScope;
}

bool OptionBridge::resettable() const
{
    return isSet() && editable() && !m_schema.containsExecutes();
}

bool OptionBridge::hidden() const
{
    return !existsInTarget() || (deprecated() && !isSet());
}

bool OptionBridge::disabled() const
{
    return m_option.when && !m_target->conditionHolds(*m_option.when);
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
    ValueSchemaBridge *node = &m_schema;
    for (const QVariant &part : path) {
        const std::optional<core::ValuePathStep> step = toStep(part);
        node = step ? node->below(*step) : nullptr;
        if (node == nullptr) {
            return nullptr;
        }
    }
    return node;
}

bool OptionBridge::existsInTarget() const
{
    return schema::existsIn(m_option, m_target->version());
}

} // namespace hyprconfig::bridge

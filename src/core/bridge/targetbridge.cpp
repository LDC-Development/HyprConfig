#include "core/bridge/targetbridge.h"

#include "core/bridge/optionbridge.h"
#include "core/bridge/pagebridge.h"
#include "core/bridge/qmlvalue.h"
#include "core/issue.h"
#include "core/optionrules.h"
#include "core/scalarcheck.h"

#include <algorithm>
#include <utility>

namespace hyprconfig::bridge {

namespace schema = core::schema;

TargetBridge::TargetBridge(schema::SchemaFile schema, schema::Version version,
                           schema::Translation translation, std::vector<schema::SavedValue> saved,
                           QObject *parent)
    : QObject(parent), m_schema(std::move(schema)), m_translation(std::move(translation)),
      m_version(version),
      m_title(toQString(m_translation.text(schema::kTargetPlace, "title", catalog().title))),
      m_values(catalog(), version, std::move(saved)), m_dependents(catalog().options.size())
{
    m_options.reserve(catalog().options.size());
    for (const schema::Option &option : catalog().options) {
        const std::size_t index = m_options.size();
        m_options.push_back(std::make_unique<OptionBridge>(index, option, m_translation, this));
        OptionBridge *bridge = m_options.back().get();
        bridge->update();
        if (option.when) {
            for (const std::size_t other : schema::optionsIn(*option.when)) {
                m_dependents[other].push_back(bridge);
            }
        }
    }
    for (const schema::Page &page : catalog().pages) {
        m_pages.push_back(std::make_unique<OptionPageBridge>(page, m_translation, this));
    }
}

TargetBridge::~TargetBridge() = default;

QString TargetBridge::id() const
{
    return toQString(catalog().target);
}

QList<OptionPageBridge *> TargetBridge::pages() const
{
    QList<OptionPageBridge *> pages;
    pages.reserve(static_cast<qsizetype>(m_pages.size()));
    for (const auto &page : m_pages) {
        pages.append(page.get());
    }
    return pages;
}

bool TargetBridge::hasMonitorScope() const
{
    return std::ranges::any_of(catalog().options, &schema::Option::monitor);
}

OptionBridge *TargetBridge::option(const QString &id) const
{
    const schema::Option *option = catalog().find(id.toStdString());
    return option != nullptr ? optionAt(static_cast<std::size_t>(option - catalog().options.data()))
                             : nullptr;
}

EditResultValue TargetBridge::setScopeMonitor(const QString &name)
{
    const auto refused = [](core::IssueCode code) {
        const core::Issue issue{.code = code, .path = {}, .optionId = {}};
        return EditResultValue{.issues = {IssueValue::from(issue, nullptr)}};
    };
    if (!name.isEmpty() && !hasMonitorScope()) {
        return refused(core::IssueCode::NoMonitorScope);
    }
    if (!name.isEmpty() && !schema::isMonitorName(toText(name))) {
        return refused(core::IssueCode::UnsupportedMonitor);
    }
    if (name != m_scopeMonitor) {
        m_scopeMonitor = name;
        refresh(allOptions());
        emit scopeMonitorChanged();
    }
    return {};
}

EditResultValue TargetBridge::discardChanges()
{
    m_values.discard();
    refresh(allOptions());
    return {};
}

void TargetBridge::valueChanged(std::size_t index)
{
    std::vector<OptionBridge *> options{optionAt(index)};
    options.insert(options.end(), m_dependents[index].begin(), m_dependents[index].end());
    refresh(options);
}

void TargetBridge::refresh(const std::vector<OptionBridge *> &options)
{
    std::vector<OptionBridge::State> before;
    before.reserve(options.size());
    for (OptionBridge *option : options) {
        before.push_back(option->update());
    }
    const QList<OptionBridge *> modifiedBefore = std::exchange(m_modifiedOptions, {});
    for (const std::size_t option : m_values.modifiedOptions()) {
        m_modifiedOptions.append(optionAt(option));
    }

    for (std::size_t i = 0; i < options.size(); ++i) {
        options[i]->tellChanges(before[i]);
    }
    if (m_modifiedOptions != modifiedBefore) {
        emit modifiedOptionsChanged();
    }
    if (m_modifiedOptions.isEmpty() != modifiedBefore.isEmpty()) {
        emit hasUnsavedChangesChanged();
    }
}

std::vector<OptionBridge *> TargetBridge::allOptions() const
{
    std::vector<OptionBridge *> options;
    options.reserve(m_options.size());
    for (const auto &option : m_options) {
        options.push_back(option.get());
    }
    return options;
}

} // namespace hyprconfig::bridge

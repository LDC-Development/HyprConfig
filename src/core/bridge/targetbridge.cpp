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

namespace {

EditResultValue refused(core::IssueCode code)
{
    const core::Issue issue{.code = code, .path = {}, .optionId = {}};
    return {.issues = {IssueValue::from(issue, nullptr)}};
}

} // namespace

TargetBridge::TargetBridge(schema::SchemaFile schema, schema::Version version,
                           schema::Translation translation, std::vector<schema::SavedValue> saved,
                           QObject *parent)
    : QObject(parent), m_schema(std::move(schema)), m_translation(std::move(translation)),
      m_search(catalog(), m_translation), m_version(version),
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

QList<OptionBridge *> TargetBridge::findOptions(const QString &text) const
{
    QList<OptionBridge *> found;
    for (const std::size_t index : m_search.find(toText(text))) {
        OptionBridge *option = optionAt(index);
        if (!option->hidden()) {
            found.append(option);
        }
    }
    return found;
}

EditResultValue TargetBridge::setScopeMonitor(const QString &name)
{
    if (!name.isEmpty() && !hasMonitorScope()) {
        return refused(core::IssueCode::NoMonitorScope);
    }
    if (!name.isEmpty() && !schema::isMonitorName(toText(name))) {
        return refused(core::IssueCode::UnsupportedMonitor);
    }
    if (name == m_scopeMonitor) {
        return {};
    }
    if (const auto code = refuseChange()) {
        return refused(*code);
    }
    m_scopeMonitor = name;
    refresh(allOptions(), true);
    return {};
}

EditResultValue TargetBridge::discardChanges()
{
    if (const auto code = refuseChange()) {
        return refused(*code);
    }
    m_values.discard();
    refresh(allOptions());
    return {};
}

std::optional<core::IssueCode> TargetBridge::refuseChange()
{
    if (m_changesInARow < kMaxChangesInARow) {
        return std::nullopt;
    }
    if (m_changesInARow == kMaxChangesInARow) { // the first one that is refused
        ++m_changesInARow;
        qWarning(
            "HyprConfig: more than %zu changes in a row in \"%s\". Do two signal handlers undo "
            "each other's changes?",
            kMaxChangesInARow, catalog().target.c_str());
    }
    return core::IssueCode::Busy;
}

void TargetBridge::valueChanged(std::size_t index)
{
    std::vector<OptionBridge *> options{optionAt(index)};
    options.insert(options.end(), m_dependents[index].begin(), m_dependents[index].end());
    refresh(options);
}

void TargetBridge::refresh(const std::vector<OptionBridge *> &options, bool scopeChanged)
{
    struct Change
    {
        OptionBridge *option;
        OptionBridge::State before;
        OptionBridge::State now;
    };
    std::vector<Change> changes;
    changes.reserve(options.size());
    for (OptionBridge *option : options) {
        OptionBridge::State before = option->update();
        changes.push_back({
            .option = option,
            .before = std::move(before),
            .now = option->state(),
        });
    }
    const QList<OptionBridge *> modifiedBefore = std::exchange(m_modifiedOptions, {});
    for (const std::size_t option : m_values.modifiedOptions()) {
        m_modifiedOptions.append(optionAt(option));
    }

    tell([this, changes = std::move(changes), modifiedBefore, modified = m_modifiedOptions,
          scopeChanged] {
        // First, so that Core has told its own before a handler of an option makes another change.
        if (modified.isEmpty() != modifiedBefore.isEmpty()) {
            emit hasUnsavedChangesChanged();
        }
        if (modified != modifiedBefore) {
            emit modifiedOptionsChanged();
        }
        for (const Change &change : changes) {
            change.option->tellChanges(change.before, change.now);
        }
        if (scopeChanged) {
            emit scopeMonitorChanged();
        }
    });
}

void TargetBridge::tell(std::function<void()> emitSignals)
{
    m_untold.push_back(std::move(emitSignals));
    ++m_changesInARow;
    if (m_untold.size() > 1) {
        return;
    }
    while (!m_untold.empty()) {
        m_untold.front()();
        m_untold.pop_front();
    }
    m_changesInARow = 0;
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

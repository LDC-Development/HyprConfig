#include "core/bridge/targetbridge.h"

#include "core/bridge/optionbridge.h"
#include "core/bridge/pagebridge.h"
#include "core/bridge/qmlvalue.h"
#include "core/json.h"
#include "core/optionrules.h"
#include "core/valueschema.h"

#include <algorithm>
#include <utility>

namespace hyprconfig::bridge {

namespace schema = core::schema;

TargetBridge::TargetBridge(schema::SchemaFile schema, schema::Version version,
                           schema::Translation translation, QObject *parent)
    : QObject(parent), m_schema(std::move(schema)), m_translation(std::move(translation)),
      m_version(version),
      m_title(toQString(m_translation.text(schema::kTargetPlace, "title", catalog().title)))
{
    m_options.reserve(catalog().options.size());
    for (const schema::Option &option : catalog().options) {
        m_options.push_back(std::make_unique<OptionBridge>(option, m_translation, this));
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

bool TargetBridge::conditionHolds(const schema::Condition &condition) const
{
    // Nothing is set yet, so every option has its default. A condition never refers to an option
    // whose default the target works out (schema contract §8).
    const auto effectiveValue = [this](std::size_t option) -> const core::json::Value & {
        return *schema::annotations(catalog().options[option].value).defaultValue;
    };
    return schema::conditionHolds(catalog(), condition, effectiveValue);
}

} // namespace hyprconfig::bridge

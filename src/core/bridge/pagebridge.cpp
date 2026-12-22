#include "core/bridge/pagebridge.h"

#include "core/bridge/optionbridge.h"
#include "core/bridge/qmlvalue.h"
#include "core/bridge/targetbridge.h"

#include <cstddef>

namespace hyprconfig::bridge {

OptionSectionBridge::OptionSectionBridge(const core::schema::Section &section,
                                         const TargetBridge &target, OptionPageBridge *page)
    : QObject(page), m_section(section), m_page(page)
{
    for (const std::size_t index : section.options) {
        OptionBridge *option = target.optionAt(index);
        option->setSection(this);
        m_options.append(option);
    }
}

QString OptionSectionBridge::id() const
{
    return toQString(m_section.id);
}

QString OptionSectionBridge::title() const
{
    return toQString(m_section.title);
}

QString OptionSectionBridge::description() const
{
    return toQString(m_section.description);
}

OptionPageBridge::OptionPageBridge(const core::schema::Page &page, TargetBridge *target)
    : QObject(target), m_page(page)
{
    for (const core::schema::Section &section : page.sections) {
        m_sections.push_back(std::make_unique<OptionSectionBridge>(section, *target, this));
    }
}

QString OptionPageBridge::id() const
{
    return toQString(m_page.id);
}

QString OptionPageBridge::title() const
{
    return toQString(m_page.title);
}

QString OptionPageBridge::description() const
{
    return toQString(m_page.description);
}

QString OptionPageBridge::icon() const
{
    return toQString(m_page.icon);
}

QList<OptionSectionBridge *> OptionPageBridge::sections() const
{
    QList<OptionSectionBridge *> sections;
    sections.reserve(static_cast<qsizetype>(m_sections.size()));
    for (const auto &section : m_sections) {
        sections.append(section.get());
    }
    return sections;
}

} // namespace hyprconfig::bridge

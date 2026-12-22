#include "core/bridge/pagebridge.h"

#include "core/bridge/optionbridge.h"
#include "core/bridge/qmlvalue.h"
#include "core/bridge/targetbridge.h"

#include <cstddef>
#include <string>

namespace hyprconfig::bridge {

namespace schema = core::schema;

OptionSectionBridge::OptionSectionBridge(const schema::Section &section, std::string_view place,
                                         const schema::Translation &translation,
                                         const TargetBridge &target, OptionPageBridge *page)
    : QObject(page), m_section(section),
      m_title(toQString(translation.text(place, "title", section.title))),
      m_description(toQString(translation.text(place, "description", section.description))),
      m_page(page)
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

OptionPageBridge::OptionPageBridge(const schema::Page &page, const schema::Translation &translation,
                                   TargetBridge *target)
    : QObject(target), m_page(page)
{
    const std::string place = schema::placeOf(page);
    m_title = toQString(translation.text(place, "title", page.title));
    m_description = toQString(translation.text(place, "description", page.description));
    for (const schema::Section &section : page.sections) {
        m_sections.push_back(std::make_unique<OptionSectionBridge>(
            section, schema::placeOf(page, section), translation, *target, this));
    }
}

QString OptionPageBridge::id() const
{
    return toQString(m_page.id);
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

#pragma once

#include "core/schemacatalog.h"
#include "core/schematranslation.h"

#include <memory>
#include <QList>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>
#include <string_view>
#include <vector>

Q_MOC_INCLUDE("core/bridge/optionbridge.h")

namespace hyprconfig::bridge {

class OptionBridge;
class OptionPageBridge;
class TargetBridge;

// `OptionSection` and `OptionPage` of the bridge (docs/contracts/ui-bridge.md §5.3). Both read from
// the target's schema, which outlives them.
class OptionSectionBridge : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(OptionSection)
    QML_UNCREATABLE("Made by the core")
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QString description READ description CONSTANT)
    Q_PROPERTY(hyprconfig::bridge::OptionPageBridge *page READ page CONSTANT)
    Q_PROPERTY(QList<hyprconfig::bridge::OptionBridge *> options READ options CONSTANT)

  public:
    // `place` is where the section's texts are in `translation`.
    OptionSectionBridge(const core::schema::Section &section, std::string_view place,
                        const core::schema::Translation &translation, const TargetBridge &target,
                        OptionPageBridge *page);

    [[nodiscard]] QString id() const;
    [[nodiscard]] QString title() const { return m_title; }
    [[nodiscard]] QString description() const { return m_description; }
    [[nodiscard]] OptionPageBridge *page() const { return m_page; }
    [[nodiscard]] QList<OptionBridge *> options() const { return m_options; }

  private:
    const core::schema::Section &m_section;
    QString m_title;
    QString m_description;
    OptionPageBridge *m_page;
    QList<OptionBridge *> m_options;
};

class OptionPageBridge : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(OptionPage)
    QML_UNCREATABLE("Made by the core")
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QString description READ description CONSTANT)
    Q_PROPERTY(QString icon READ icon CONSTANT)
    Q_PROPERTY(QList<hyprconfig::bridge::OptionSectionBridge *> sections READ sections CONSTANT)

  public:
    // Tells the options of `target` which section they are in.
    OptionPageBridge(const core::schema::Page &page, const core::schema::Translation &translation,
                     TargetBridge *target);

    [[nodiscard]] QString id() const;
    [[nodiscard]] QString title() const { return m_title; }
    [[nodiscard]] QString description() const { return m_description; }
    [[nodiscard]] QString icon() const;
    [[nodiscard]] QList<OptionSectionBridge *> sections() const;

  private:
    const core::schema::Page &m_page;
    QString m_title;
    QString m_description;
    std::vector<std::unique_ptr<OptionSectionBridge>> m_sections;
};

} // namespace hyprconfig::bridge

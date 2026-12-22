#pragma once

#include "core/schemacatalog.h"

#include <memory>
#include <QList>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>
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
    OptionSectionBridge(const core::schema::Section &section, const TargetBridge &target,
                        OptionPageBridge *page);

    [[nodiscard]] QString id() const;
    [[nodiscard]] QString title() const;
    [[nodiscard]] QString description() const;
    [[nodiscard]] OptionPageBridge *page() const { return m_page; }
    [[nodiscard]] QList<OptionBridge *> options() const { return m_options; }

  private:
    const core::schema::Section &m_section;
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
    OptionPageBridge(const core::schema::Page &page, TargetBridge *target);

    [[nodiscard]] QString id() const;
    [[nodiscard]] QString title() const;
    [[nodiscard]] QString description() const;
    [[nodiscard]] QString icon() const;
    [[nodiscard]] QList<OptionSectionBridge *> sections() const;

  private:
    const core::schema::Page &m_page;
    std::vector<std::unique_ptr<OptionSectionBridge>> m_sections;
};

} // namespace hyprconfig::bridge

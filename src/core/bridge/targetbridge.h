#pragma once

#include "core/bridge/issuebridge.h"
#include "core/schemacatalog.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"
#include "core/schematranslation.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <QList>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>
#include <vector>

Q_MOC_INCLUDE("core/bridge/optionbridge.h")
Q_MOC_INCLUDE("core/bridge/pagebridge.h")

namespace hyprconfig::bridge {

class OptionBridge;
class OptionPageBridge;

// `Target` of the bridge (docs/contracts/ui-bridge.md §5): one program that HyprConfig configures.
//
// For now a target is made from a schema that is already loaded, so it is always Ready, and only
// the global scope is there. Version detection, monitors, saving, backups, conflicts, migrations
// and search are not here yet.
class TargetBridge : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Target)
    QML_UNCREATABLE("Made by the core")

  public:
    enum Status : std::uint8_t
    {
        Detecting,
        Loading,
        Ready,
        Unsupported,
        Failed,
    };
    Q_ENUM(Status)

  private:
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::IssueValue> problems READ problems NOTIFY problemsChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::IssueValue> notices READ notices NOTIFY noticesChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::OptionPageBridge *> pages READ pages NOTIFY pagesChanged)
    Q_PROPERTY(bool hasMonitorScope READ hasMonitorScope NOTIFY pagesChanged)
    Q_PROPERTY(QString scopeMonitor READ scopeMonitor NOTIFY scopeMonitorChanged)
    Q_PROPERTY(bool hasUnsavedChanges READ hasUnsavedChanges NOTIFY hasUnsavedChangesChanged)

  public:
    // `version` is the installed version of the program, which `schema` describes. Every text is in
    // the language of `translation`, or in English where it has none.
    TargetBridge(core::schema::SchemaFile schema, core::schema::Version version,
                 core::schema::Translation translation = {}, QObject *parent = nullptr);
    ~TargetBridge() override;
    TargetBridge(const TargetBridge &) = delete;
    TargetBridge &operator=(const TargetBridge &) = delete;
    TargetBridge(TargetBridge &&) = delete;
    TargetBridge &operator=(TargetBridge &&) = delete;

    [[nodiscard]] QString id() const;
    [[nodiscard]] QString title() const { return m_title; }
    [[nodiscard]] static Status status() { return Ready; }
    [[nodiscard]] static QList<IssueValue> problems() { return {}; }
    [[nodiscard]] static QList<IssueValue> notices() { return {}; }
    [[nodiscard]] static bool busy() { return false; }
    [[nodiscard]] QList<OptionPageBridge *> pages() const;
    [[nodiscard]] bool hasMonitorScope() const;
    [[nodiscard]] static QString scopeMonitor() { return {}; }
    [[nodiscard]] static bool hasUnsavedChanges() { return false; }

    // The option called `id`, or null.
    Q_INVOKABLE [[nodiscard]] hyprconfig::bridge::OptionBridge *option(const QString &id) const;

    // For the objects below the target. An index is one of Catalog::options.
    [[nodiscard]] core::schema::Version version() const { return m_version; }
    [[nodiscard]] OptionBridge *optionAt(std::size_t index) const { return m_options[index].get(); }
    [[nodiscard]] bool conditionHolds(const core::schema::Condition &condition) const;

  signals:
    void titleChanged();
    void statusChanged();
    void problemsChanged();
    void noticesChanged();
    void busyChanged();
    void pagesChanged();
    void scopeMonitorChanged();
    void hasUnsavedChangesChanged();

  private:
    [[nodiscard]] const core::schema::Catalog &catalog() const { return m_schema.catalog; }

    // First, so the objects that read from them are gone before they are.
    core::schema::SchemaFile m_schema;
    core::schema::Translation m_translation;
    core::schema::Version m_version;
    QString m_title;
    std::vector<std::unique_ptr<OptionBridge>> m_options; // as in Catalog::options
    std::vector<std::unique_ptr<OptionPageBridge>> m_pages;
};

} // namespace hyprconfig::bridge

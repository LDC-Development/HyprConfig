#pragma once

#include "core/bridge/issuebridge.h"
#include "core/issue.h"
#include "core/optionsearch.h"
#include "core/optionvalues.h"
#include "core/schemacatalog.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"
#include "core/schematranslation.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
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
// For now a target is made from a schema and values that are already loaded, so it is always Ready
// and never busy, and no edit is refused for that. Version detection, the list of monitors, saving,
// backups, conflicts and migrations are not here yet.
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

    // How many changes signal handlers can make in answer to one, that one included. More than the
    // options of any target, so that a handler can change them all.
    static constexpr std::size_t kMaxChangesInARow = 1000;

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
    Q_PROPERTY(QList<hyprconfig::bridge::OptionBridge *> modifiedOptions READ modifiedOptions NOTIFY
                   modifiedOptionsChanged)

  public:
    // `version` is the installed version of the program, which `schema` describes. Every text is in
    // the language of `translation`, or in English where it has none. `saved` is what the user's
    // files set.
    TargetBridge(core::schema::SchemaFile schema, core::schema::Version version,
                 core::schema::Translation translation = {},
                 std::vector<core::schema::SavedValue> saved = {}, QObject *parent = nullptr);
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
    [[nodiscard]] QString scopeMonitor() const { return m_scopeMonitor; }
    [[nodiscard]] bool hasUnsavedChanges() const { return !m_modifiedOptions.isEmpty(); }
    [[nodiscard]] QList<OptionBridge *> modifiedOptions() const { return m_modifiedOptions; }

    // The option called `id`, or null.
    Q_INVOKABLE [[nodiscard]] hyprconfig::bridge::OptionBridge *option(const QString &id) const;
    // The options that match `text`, without the hidden ones.
    Q_INVOKABLE [[nodiscard]] QList<hyprconfig::bridge::OptionBridge *>
    findOptions(const QString &text) const;
    Q_INVOKABLE hyprconfig::bridge::EditResultValue setScopeMonitor(const QString &name);
    Q_INVOKABLE hyprconfig::bridge::EditResultValue discardChanges();

    // For the objects below the target. An index is one of Catalog::options.
    [[nodiscard]] core::schema::Version version() const { return m_version; }
    [[nodiscard]] OptionBridge *optionAt(std::size_t index) const { return m_options[index].get(); }
    [[nodiscard]] core::schema::OptionValues &values() { return m_values; }
    // Asked before any change: why the target takes none now, or nothing when it does.
    [[nodiscard]] std::optional<core::IssueCode> refuseChange();
    // Tells QML what follows from a new value of the option.
    void valueChanged(std::size_t index);

  signals:
    void titleChanged();
    void statusChanged();
    void problemsChanged();
    void noticesChanged();
    void busyChanged();
    void pagesChanged();
    void scopeMonitorChanged();
    void hasUnsavedChangesChanged();
    void modifiedOptionsChanged();

  private:
    [[nodiscard]] const core::schema::Catalog &catalog() const { return m_schema.catalog; }
    // Updates these options, and then tells QML what changed, theirs and the target's.
    void refresh(const std::vector<OptionBridge *> &options, bool scopeChanged = false);
    // Runs `emitSignals`, for those of one change. A handler that makes another change has it at
    // once, but its signals wait: so each change is told in full, in order, and none for nothing.
    // Handlers can only make so many changes (refuseChange()), so this ends.
    void tell(std::function<void()> emitSignals);
    [[nodiscard]] std::vector<OptionBridge *> allOptions() const;

    // First, so the objects that read from them are gone before they are.
    core::schema::SchemaFile m_schema;
    core::schema::Translation m_translation;
    core::schema::OptionSearch m_search;
    core::schema::Version m_version;
    QString m_title;
    core::schema::OptionValues m_values;
    QString m_scopeMonitor;
    std::vector<std::unique_ptr<OptionBridge>> m_options; // as in Catalog::options
    // For each option, the ones whose `x-when` refers to it.
    std::vector<std::vector<OptionBridge *>> m_dependents;
    QList<OptionBridge *> m_modifiedOptions;
    std::deque<std::function<void()>> m_untold; // the first one is being told
    std::size_t m_changesInARow = 0;            // since m_untold was empty, with refused ones
    std::vector<std::unique_ptr<OptionPageBridge>> m_pages;
};

} // namespace hyprconfig::bridge

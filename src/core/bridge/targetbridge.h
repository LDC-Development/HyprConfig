#pragma once

#include "core/bridge/issuebridge.h"
#include "core/confirmedversions.h"
#include "core/issue.h"
#include "core/optionsearch.h"
#include "core/optionvalues.h"
#include "core/schemacatalog.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"
#include "core/schematranslation.h"
#include "core/versiondetect.h"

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
#include <string>
#include <variant>
#include <vector>

Q_MOC_INCLUDE("core/bridge/optionbridge.h")
Q_MOC_INCLUDE("core/bridge/pagebridge.h")

namespace hyprconfig::bridge {

class OptionBridge;
class OptionPageBridge;

// `Target` of the bridge (docs/contracts/ui-bridge.md §5): one program that HyprConfig configures.
//
// It starts as Detecting, and shows what the core finds out in the three steps below:
// setDetected(), setSaved() and setUnreadable(). It is never busy yet: the list of monitors,
// saving, backups, conflicts and migrations are not here.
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

    enum VersionState : std::uint8_t
    {
        VersionUnknown,
        VersionExact,
        VersionUntested,
        VersionUnsupported,
    };
    Q_ENUM(VersionState)

    // core::version::UnsupportedReason for QML: the same names, in the same order.
    enum UnsupportedReason : std::uint8_t
    {
        None,
        NotInstalled,
        NotDetected,
        TooOld,
        NoSchema,
    };
    Q_ENUM(UnsupportedReason)

    // A file of the user that can't be read safely.
    struct UnreadableFile
    {
        core::IssueCode why = core::IssueCode::ReadFailed; // or ParseFailed or FileTooLarge
        QString name;                                      // for display
    };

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
    Q_PROPERTY(VersionState versionState READ versionState NOTIFY versionStateChanged)
    Q_PROPERTY(QString detectedVersion READ detectedVersion NOTIFY detectedVersionChanged)
    Q_PROPERTY(QString reportedVersion READ reportedVersion NOTIFY reportedVersionChanged)
    Q_PROPERTY(
        UnsupportedReason unsupportedReason READ unsupportedReason NOTIFY unsupportedReasonChanged)
    Q_PROPERTY(QString schemaMin READ schemaMin NOTIFY schemaMinChanged)
    Q_PROPERTY(QString schemaMax READ schemaMax NOTIFY schemaMaxChanged)
    Q_PROPERTY(bool untestedConfirmed READ untestedConfirmed NOTIFY untestedConfirmedChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::OptionPageBridge *> pages READ pages NOTIFY pagesChanged)
    Q_PROPERTY(bool hasMonitorScope READ hasMonitorScope NOTIFY pagesChanged)
    Q_PROPERTY(QString scopeMonitor READ scopeMonitor NOTIFY scopeMonitorChanged)
    Q_PROPERTY(bool hasUnsavedChanges READ hasUnsavedChanges NOTIFY hasUnsavedChangesChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::OptionBridge *> modifiedOptions READ modifiedOptions NOTIFY
                   modifiedOptionsChanged)

  public:
    // `id` and `title` are the target's own names in its module. The untested versions that the
    // user confirms go to `confirmed`, which must outlive this object. Without it, a version is
    // confirmed only until the app quits.
    TargetBridge(QString id, QString title, core::version::ConfirmedVersions *confirmed = nullptr,
                 QObject *parent = nullptr);
    // A target that is Ready at once, as tests need it. The arguments are those of the steps below.
    TargetBridge(core::schema::SchemaFile schema, core::schema::Version version,
                 core::schema::Translation translation = {},
                 std::vector<core::schema::SavedValue> saved = {}, QObject *parent = nullptr);
    ~TargetBridge() override;
    TargetBridge(const TargetBridge &) = delete;
    TargetBridge &operator=(const TargetBridge &) = delete;
    TargetBridge(TargetBridge &&) = delete;
    TargetBridge &operator=(TargetBridge &&) = delete;

    // What the core finds out about the target. Each step tells QML what changed.

    // First, once: the installed version, and the schema files of the target or why they can't be
    // used. The target is then Loading with the file that describes the version, or Unsupported or
    // Failed without one. Every text is in the language of `translation`, or in English where it
    // has none.
    void
    setDetected(const core::version::Result &detected,
                std::variant<std::vector<core::schema::SchemaFile>, core::schema::LoadError> files,
                core::schema::Translation translation = {});
    // Then, each time that the user's files are read: what they set. The target is Ready. Changes
    // that are not saved stay, on top of the new values (OptionValues::updateSaved()).
    void setSaved(std::vector<core::schema::SavedValue> saved);
    // Or why they can't be read. The target is Failed, and its options keep their values.
    void setUnreadable(const std::vector<UnreadableFile> &files);

    [[nodiscard]] QString id() const { return m_id; }
    [[nodiscard]] QString title() const { return m_state.title; }
    [[nodiscard]] Status status() const { return m_state.status; }
    [[nodiscard]] QList<IssueValue> problems() const { return m_state.problems; }
    [[nodiscard]] static QList<IssueValue> notices() { return {}; }
    [[nodiscard]] static bool busy() { return false; }
    [[nodiscard]] VersionState versionState() const { return m_state.versionState; }
    [[nodiscard]] QString detectedVersion() const { return m_state.detectedVersion; }
    [[nodiscard]] QString reportedVersion() const { return m_state.reportedVersion; }
    [[nodiscard]] UnsupportedReason unsupportedReason() const { return m_state.unsupportedReason; }
    [[nodiscard]] QString schemaMin() const { return m_state.schemaMin; }
    [[nodiscard]] QString schemaMax() const { return m_state.schemaMax; }
    [[nodiscard]] bool untestedConfirmed() const { return m_state.untestedConfirmed; }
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
    Q_INVOKABLE hyprconfig::bridge::EditResultValue confirmUntestedVersion();

    // For the objects below the target, which are there once a schema is loaded. An index is one of
    // Catalog::options.
    [[nodiscard]] core::schema::Version version() const { return m_loaded->version; }
    [[nodiscard]] OptionBridge *optionAt(std::size_t index) const
    {
        return m_loaded->options[index].get();
    }
    [[nodiscard]] core::schema::OptionValues &values() { return m_loaded->values; }
    // Asked before any edit: why the target takes none now, or nothing when it does.
    [[nodiscard]] std::optional<core::IssueCode> refuseEdit();
    // Tells QML what follows from a new value of the option.
    void valueChanged(std::size_t index);

  signals:
    void titleChanged();
    void statusChanged();
    void problemsChanged();
    void noticesChanged();
    void busyChanged();
    void versionStateChanged();
    void detectedVersionChanged();
    void reportedVersionChanged();
    void unsupportedReasonChanged();
    void schemaMinChanged();
    void schemaMaxChanged();
    void untestedConfirmedChanged();
    void pagesChanged();
    void scopeMonitorChanged();
    void hasUnsavedChangesChanged();
    void modifiedOptionsChanged();

  private:
    // What the properties of §5.1 and §5.2 say.
    struct State
    {
        Status status = Detecting;
        QString title;
        QList<IssueValue> problems;
        VersionState versionState = VersionUnknown;
        QString detectedVersion;
        QString reportedVersion;
        UnsupportedReason unsupportedReason = None;
        QString schemaMin;
        QString schemaMax;
        bool untestedConfirmed = false;
    };

    // The schema that was chosen, and all that is made from it.
    struct Loaded
    {
        Loaded(core::schema::SchemaFile file, core::schema::Version installed,
               core::schema::Translation texts);

        // First, so the objects that read from them are gone before they are.
        core::schema::SchemaFile schema;
        core::schema::Translation translation;
        core::schema::OptionSearch search;
        core::schema::Version version; // the installed one
        core::schema::OptionValues values;
        std::vector<std::unique_ptr<OptionBridge>> options; // as in Catalog::options
        // For each option, the ones whose `x-when` refers to it.
        std::vector<std::vector<OptionBridge *>> dependents;
        std::vector<std::unique_ptr<OptionPageBridge>> pages;
    };

    void load(core::schema::SchemaFile schema, core::schema::Version version,
              core::schema::Translation translation);
    // Takes the new state, updates every option, and then tells QML what changed.
    void become(State next);
    void tellChanges(const State &before, const State &now);
    // Updates these options, and then tells QML what changed, theirs and the target's. `tellMore`
    // emits what else is new.
    void refresh(const std::vector<OptionBridge *> &options,
                 const std::function<void()> &tellMore = {});
    // Runs `emitSignals`, for those of one change. A handler that makes another change has it at
    // once, but its signals wait: so each change is told in full, in order, and none for nothing.
    // Handlers can only make so many changes (refuseChange()), so this ends.
    void tell(std::function<void()> emitSignals);
    // As refuseEdit(), for a change that a target takes in any state.
    [[nodiscard]] std::optional<core::IssueCode> refuseChange();
    // The catalog of the options that QML can see: none until the target is Ready for the first
    // time.
    [[nodiscard]] const core::schema::Catalog *shown() const;
    [[nodiscard]] std::vector<OptionBridge *> allOptions() const;

    QString m_id;
    core::version::ConfirmedVersions *m_confirmed;
    State m_state;
    std::unique_ptr<Loaded> m_loaded; // null until setDetected() finds a schema
    bool m_wasReady = false;
    QString m_scopeMonitor;
    QList<OptionBridge *> m_modifiedOptions;
    std::deque<std::function<void()>> m_untold; // the first one is being told
    std::size_t m_changesInARow = 0;            // since m_untold was empty, with refused ones
};

} // namespace hyprconfig::bridge

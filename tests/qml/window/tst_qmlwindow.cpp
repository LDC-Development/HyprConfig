// Runs the QML tests of the main window in qml/window/ (tests/qml/window/tst_*.qml) against the
// real bridge: on the example schema and a small one written here, and for saving on targets with
// files of their own (bench.h). See docs/testing.md.

#include "bench.h"
#include "core/bridge/corebridge.h"
#include "core/bridge/issuebridge.h"
#include "core/bridge/targetbridge.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"

#include <memory>
#include <QCoreApplication>
#include <QList>
#include <QObject>
#include <QQmlContext>
#include <QQmlEngine>
#include <QString>
#include <QtQml/qqmlextensionplugin.h>
#include <QtQuickTest/quicktest.h>
#include <QTranslator>
#include <QVariantList>
#include <QVariantMap>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

Q_IMPORT_QML_PLUGIN(HyprConfig_CorePlugin)
Q_IMPORT_QML_PLUGIN(HyprConfig_ControlsPlugin)
Q_IMPORT_QML_PLUGIN(HyprConfig_WindowPlugin)

using namespace hyprconfig;
using namespace hyprconfig::bridge;
using core::schema::FileFormat;
using core::schema::MonitorsIn;
using core::schema::Scope;

namespace {

const core::schema::Locations &locations()
{
    // Those of tests/data/schemas/locations.json.
    static const auto all = core::schema::makeLocations({
        {
            .id = "main",
            .format = FileFormat::Json,
            .scope = Scope::Global,
            .pathRoot = "main",
        },
        {
            .id = "main_monitor",
            .format = FileFormat::Json,
            .scope = Scope::Monitor,
            .pathRoot = "main_monitor",
            .monitorsIn = MonitorsIn::Files,
        },
        {
            .id = "secrets",
            .format = FileFormat::Json,
            .scope = Scope::Global,
            .pathRoot = "secrets",
        },
        {
            .id = "extras",
            .format = FileFormat::Lua,
            .scope = Scope::Global,
            .pathRoot = "extras",
        },
        {
            .id = "extras_monitor",
            .format = FileFormat::Lua,
            .scope = Scope::Monitor,
            .pathRoot = "extras",
            .monitorsIn = MonitorsIn::Keys,
        },
    });
    if (!all) {
        qFatal("the test locations are not valid");
    }
    return *all;
}

core::schema::SchemaFile exampleSchema()
{
    auto loaded = core::schema::loadSchemas(HYPRCONFIG_TEST_DATA_DIR "/schemas", "example_shell",
                                            locations());
    auto *files = std::get_if<std::vector<core::schema::SchemaFile>>(&loaded);
    if (files == nullptr || files->size() != 1) {
        qFatal("the example schema does not load");
    }
    return std::move(files->front());
}

// Pages and sections with nothing to show in version 1.1, or with advanced options only.
constexpr std::string_view kOtherSchema = R"({
  "hyprconfigSchema": 1,
  "target": "other",
  "title": "Other Shell",
  "versions": { "min": "1.0.0", "max": null },
  "groups": [
    {
      "id": "gone",
      "title": "Gone",
      "sections": [{ "id": "main", "title": "Main", "options": ["gone.newer"] }]
    },
    {
      "id": "mixed",
      "title": "Mixed",
      "sections": [
        { "id": "newer", "title": "Newer", "options": ["mixed.newer", "mixed.newer_advanced"] },
        { "id": "expert", "title": "Expert", "options": ["mixed.expert", "mixed.newer_expert"] }
      ]
    },
    {
      "id": "last",
      "title": "Last",
      "sections": [
        { "id": "main", "options": ["last.plain"] },
        { "id": "three", "title": "Three", "options": ["last.one", "last.two", "last.three"] }
      ]
    }
  ],
  "options": {
    "gone.newer": { "type": "boolean", "default": false, "title": "Newer", "x-since": "2.0.0" },
    "mixed.newer": { "type": "boolean", "default": false, "title": "Newer", "x-since": "2.0.0" },
    "mixed.newer_advanced": {
      "type": "boolean", "default": false, "title": "Newer", "x-since": "2.0.0", "x-advanced": true
    },
    "mixed.expert": { "type": "boolean", "default": false, "title": "Expert", "x-advanced": true },
    "mixed.newer_expert": {
      "type": "boolean", "default": false, "title": "Newer", "x-since": "2.0.0", "x-advanced": true
    },
    "last.plain": { "type": "boolean", "default": false, "title": "Plain" },
    "last.one": { "type": "boolean", "default": false, "title": "One", "x-advanced": true },
    "last.two": { "type": "boolean", "default": false, "title": "Two", "x-advanced": true },
    "last.three": { "type": "boolean", "default": false, "title": "Three", "x-advanced": true }
  },
  "storage": {
    "bindings": {
      "gone.newer": { "global": { "location": "main", "path": ["gone"] } },
      "mixed.newer": { "global": { "location": "main", "path": ["newer"] } },
      "mixed.newer_advanced": { "global": { "location": "main", "path": ["newerAdvanced"] } },
      "mixed.expert": { "global": { "location": "main", "path": ["expert"] } },
      "mixed.newer_expert": { "global": { "location": "main", "path": ["newerExpert"] } },
      "last.plain": { "global": { "location": "main", "path": ["plain"] } },
      "last.one": { "global": { "location": "main", "path": ["one"] } },
      "last.two": { "global": { "location": "main", "path": ["two"] } },
      "last.three": { "global": { "location": "main", "path": ["three"] } }
    },
    "migrations": []
  }
})";

core::schema::SchemaFile otherSchema()
{
    auto read = core::schema::parseSchemaFile(kOtherSchema, "other", locations());
    auto *file = std::get_if<core::schema::SchemaFile>(&read);
    if (file == nullptr) {
        const auto *error =
            std::get_if<core::schema::DocumentError>(&std::get<core::schema::FileError>(read));
        qFatal("the other schema is not valid at %s",
               error != nullptr ? error->where.c_str() : "?");
    }
    return std::move(*file);
}

// A real target that a test can put in any state, with any message: these properties take the place
// of the ones with the same name in Target.
class TargetInAnyState : public TargetBridge
{
    Q_OBJECT
    Q_PROPERTY(hyprconfig::bridge::TargetBridge::Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::IssueValue> problems READ problems NOTIFY problemsChanged)
    Q_PROPERTY(bool hasUnsavedChanges READ hasUnsavedChanges WRITE setUnsaved NOTIFY
                   hasUnsavedChangesChanged)

  public:
    using TargetBridge::TargetBridge;

    // These take the place of the ones in TargetBridge on purpose.
    // NOLINTBEGIN(bugprone-derived-method-shadowing-base-method)
    [[nodiscard]] Status status() const { return m_status; }
    [[nodiscard]] QList<IssueValue> problems() const { return m_problems; }
    [[nodiscard]] bool hasUnsavedChanges() const { return m_unsaved; }
    // NOLINTEND(bugprone-derived-method-shadowing-base-method)
    void setUnsaved(bool unsaved)
    {
        m_unsaved = unsaved;
        emit hasUnsavedChangesChanged();
    }

    // `problems` are JavaScript objects with a code and a message: QML can't make an `issue`.
    Q_INVOKABLE void become(int status, const QVariantList &problems = {})
    {
        m_problems.clear();
        for (const QVariant &problem : problems) {
            const QVariantMap fields = problem.toMap();
            IssueValue issue;
            issue.code =
                static_cast<IssueCodes::Code>(fields.value(QStringLiteral("code")).toInt());
            issue.message = fields.value(QStringLiteral("message")).toString();
            m_problems.append(issue);
        }
        m_status = static_cast<Status>(status);
        emit problemsChanged();
        emit statusChanged();
    }

  private:
    Status m_status = Ready;
    QList<IssueValue> m_problems;
    bool m_unsaved = false;
};

// Loads the English singular and plural of the counted texts, as main() does in the app. Then, for
// each test file, makes the one Core that the tests get as a singleton, before any QML is loaded
// (ui-bridge.md §2.1), and hands over the bench.
class WindowTestSetup : public QObject
{
    Q_OBJECT

  public slots:
    void applicationAvailable()
    {
        if (!m_english.load(QStringLiteral(":/i18n/hyprconfig_en.qm"))) {
            qFatal("the English plurals do not load");
        }
        QCoreApplication::installTranslator(&m_english);
    }

    // Each test file has an engine of its own, and new targets.
    void qmlEngineAvailable(QQmlEngine *engine)
    {
        engine->rootContext()->setContextProperty(QStringLiteral("Bench"), &m_bench);

        m_core.reset();
        const core::schema::Version version{.major = 1, .minor = 1};
        std::vector<std::unique_ptr<TargetBridge>> targets;
        targets.push_back(std::make_unique<TargetBridge>(exampleSchema(), version));
        targets.push_back(std::make_unique<TargetInAnyState>(otherSchema(), version));
        m_core = std::make_unique<CoreBridge>(std::move(targets));
    }

  private:
    QTranslator m_english;
    Bench m_bench;
    std::unique_ptr<CoreBridge> m_core;
};

} // namespace

QUICK_TEST_MAIN_WITH_SETUP(qmlwindow, WindowTestSetup)

#include "tst_qmlwindow.moc"

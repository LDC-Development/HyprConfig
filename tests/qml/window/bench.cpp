#include "bench.h"

#include "core/schemasyntax.h"
#include "core/versiondetect.h"

#include <QFile>
#include <QIODevice>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLatin1StringView>
#include <QQmlEngine>
#include <QTimer>
#include <QVariant>
#include <utility>
#include <variant>

namespace core = hyprconfig::core;
namespace fs = std::filesystem;
using hyprconfig::bridge::TargetBridge;

namespace {

constexpr std::string_view kSchema = R"({
  "hyprconfigSchema": 1,
  "target": "bench",
  "title": "Bench",
  "versions": { "min": "1.0.0", "max": "2.0.0" },
  "groups": [
    {
      "id": "panel",
      "title": "Panel",
      "sections": [
        { "id": "look", "title": "Look", "options": ["panel.height", "panel.name", "panel.gap"] }
      ]
    },
    {
      "id": "system",
      "title": "System",
      "sections": [{ "id": "main", "options": ["system.slow", "system.secret"] }]
    }
  ],
  "options": {
    "panel.height": {
      "type": "integer", "default": 1, "minimum": 0, "maximum": 99, "title": "Height",
      "x-unit": "px", "x-scopes": ["global", "monitor"]
    },
    "panel.name": { "type": "string", "default": "none", "title": "Name" },
    "panel.gap": { "type": "integer", "default": 2, "title": "Gap" },
    "system.slow": {
      "type": "boolean", "default": false, "title": "Slow", "x-apply": "restart"
    },
    "system.secret": {
      "type": "string", "default": "", "title": "Secret", "x-sensitive": true
    }
  },
  "storage": {
    "bindings": {
      "panel.height": {
        "global": { "location": "main", "path": ["height"] },
        "monitor": { "location": "main_monitor", "path": ["height"] }
      },
      "panel.name": { "global": { "location": "main", "path": ["name"] } },
      "panel.gap": { "global": { "location": "own", "path": ["gap"] } },
      "system.slow": { "global": { "location": "main", "path": ["slow"] } },
      "system.secret": { "global": { "location": "main", "path": ["secret"] } }
    },
    "migrations": []
  }
})";

// For Bench::targetFor(), which adds the option.
constexpr const char *kOneOption = R"({
  "hyprconfigSchema": 1,
  "target": "bench",
  "title": "Bench",
  "versions": { "min": "1.0.0", "max": "2.0.0" },
  "groups": [
    {
      "id": "page",
      "title": "Page",
      "sections": [{ "id": "main", "title": "Section", "options": ["the.option"] }]
    }
  ],
  "storage": {
    "bindings": {
      "the.option": {
        "global": { "location": "main", "path": ["value"] },
        "monitor": { "location": "main_monitor", "path": ["value"] }
      }
    }
  }
})";

const core::schema::Locations &locations()
{
    static const auto all = core::schema::makeLocations({
        {.id = "main", .pathRoot = "main"},
        {
            .id = "main_monitor",
            .scope = core::schema::Scope::Monitor,
            .pathRoot = "main_monitor",
            .monitorsIn = core::schema::MonitorsIn::Files,
        },
        {.id = "own", .format = core::schema::FileFormat::Lua, .pathRoot = "own"},
    });
    if (!all) {
        qFatal("the locations of the bench are not valid");
    }
    return *all;
}

std::vector<core::schema::SchemaFile> schemas(std::string_view text)
{
    auto read = core::schema::parseSchemaFile(text, "bench", locations());
    auto *file = std::get_if<core::schema::SchemaFile>(&read);
    if (file == nullptr) {
        const auto *error =
            std::get_if<core::schema::DocumentError>(&std::get<core::schema::FileError>(read));
        qFatal("the schema of the bench is not valid at %s",
               error != nullptr ? error->where.c_str() : "?");
    }
    std::vector<core::schema::SchemaFile> files;
    files.push_back(std::move(*file));
    return files;
}

QString textOf(const fs::path &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

void write(const fs::path &path, const QString &text)
{
    fs::create_directories(path.parent_path());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(text.toUtf8()) < 0) {
        qFatal("a file of the bench can't be written");
    }
}

} // namespace

void AnsweringModule::apply(const core::SaveReport &report)
{
    FakeModule::apply(report);
    if (!holdsBack) {
        QTimer::singleShot(0, this, &AnsweringModule::answerNow);
    }
}

void AnsweringModule::answerNow()
{
    emit applied({
        .number = reports.back().number,
        .reload = reload,
        .needRestart = {},
        .notices = notices,
    });
}

BenchFiles::BenchFiles()
{
    if (!folder.isValid()) {
        qFatal("there is no temporary folder for the bench");
    }
    const fs::path root = folder.path().toStdString();
    shell = root / "config" / "shell.json";
    own = root / "config" / "own.lua";
    state = root / "state";
    module = std::make_unique<AnsweringModule>(core::ModuleInfo{
        .id = "bench",
        .name = "Bench",
        .versionCheck = {},
        .locations = locations(),
        .files =
            {
                {.path = shell, .fileName = {}, .owner = core::FileOwner::Target},
                {
                    .path = shell.parent_path() / "monitors",
                    .fileName = "shell.json",
                    .owner = core::FileOwner::Target,
                },
                {.path = own, .fileName = {}, .owner = core::FileOwner::HyprConfig},
            },
    });
}

BenchTarget::BenchTarget(BenchFiles &files, const QString &id, const QString &title, bool untested,
                         std::string_view schema)
    : TargetBridge(id, title), m_files(files)
{
    std::vector<core::schema::SchemaFile> read = schemas(schema);
    if (!title.isEmpty()) {
        read.front().catalog.title = title.toStdString();
    }
    setDetected(
        {
            .failure = core::version::Failure::None,
            .version = core::schema::Version{.major = untested ? 2U : 1U, .minor = 5},
            .reported = untested ? "2.5.0" : "1.5.0",
            .distributor = {},
        },
        std::move(read));
    openFiles(*files.module, files.state);
}

QString BenchTarget::content() const
{
    return textOf(m_files.shell);
}

void BenchTarget::put(const QString &text) const
{
    write(m_files.shell, text);
}

QString BenchTarget::ownContent() const
{
    return textOf(m_files.own);
}

void BenchTarget::putOwn(const QString &text) const
{
    write(m_files.own, text);
}

void BenchTarget::breakBackups() const
{
    // A file where the folder should be.
    fs::remove_all(m_files.state);
    write(m_files.state, {});
}

void BenchTarget::holdAnswer() const
{
    m_files.module->holdsBack = true;
}

void BenchTarget::answer() const
{
    m_files.module->holdsBack = false;
    m_files.module->answerNow();
}

void BenchTarget::sayAfterSaving(bool reloadWorks, const QVariantList &notices) const
{
    m_files.module->reload = reloadWorks ? core::ReloadResult::Done : core::ReloadResult::Failed;
    m_files.module->notices.clear();
    for (const QVariant &notice : notices) {
        m_files.module->notices.push_back(static_cast<core::IssueCode>(notice.toInt()));
    }
}

TargetBridge *Bench::target(const QString &text, const QString &title, bool untested)
{
    return make(text, title, untested, kSchema);
}

TargetBridge *Bench::targetFor(const QVariantMap &node, const QString &text)
{
    QJsonObject schema = QJsonDocument::fromJson(kOneOption).object();
    const QString id = QStringLiteral("the.option");
    schema.insert(QStringLiteral("options"), QJsonObject{{id, QJsonObject::fromVariantMap(node)}});
    if (!node.value(QStringLiteral("x-scopes")).toList().contains(QStringLiteral("monitor"))) {
        // A place for a scope that the option does not have is a mistake.
        QJsonObject binding = schema.value(u"storage")[u"bindings"][id].toObject();
        binding.remove(QStringLiteral("monitor"));
        schema.insert(QStringLiteral("storage"),
                      QJsonObject{{QStringLiteral("bindings"), QJsonObject{{id, binding}}}});
    }
    return make(text, {}, false, QJsonDocument(schema).toJson().toStdString());
}

TargetBridge *Bench::make(const QString &text, const QString &title, bool untested,
                          std::string_view schema)
{
    const auto &files = m_files.emplace_back(std::make_unique<BenchFiles>());
    if (!text.isEmpty()) {
        write(files->shell, text);
    }
    const auto &target = m_targets.emplace_back(std::make_unique<BenchTarget>(
        *files, QStringLiteral("bench%1").arg(m_files.size()), title, untested, schema));
    QQmlEngine::setObjectOwnership(target.get(), QQmlEngine::CppOwnership);
    return target.get();
}

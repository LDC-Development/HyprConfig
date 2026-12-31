#include "core/bridge/targetstart.h"

#include "core/bridge/qmlvalue.h"
#include "core/bridge/targetbridge.h"
#include "core/json.h"
#include "core/modulecheck.h"
#include "core/schemaloader.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <QObject>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace hyprconfig::bridge {

namespace schema = core::schema;
namespace version = core::version;

namespace {

// Where a schema file is wrong, for whoever is writing it. Holds no text from the file, but for the
// keys in DocumentError::where.
std::string placeOf(const schema::FileError &error)
{
    if (const auto *document = std::get_if<schema::DocumentError>(&error)) {
        return "at \"" + document->where + '"';
    }
    if (const auto *text = std::get_if<core::json::ParseError>(&error)) {
        return "at line " + std::to_string(text->line);
    }
    return "as it can't be read";
}

schema::Translation translationOf(const TargetBridge &target, const std::filesystem::path &schemas,
                                  const QString &language)
{
    auto read = schema::loadTranslation(schemas, toText(target.id()), toText(language));
    if (const auto *error = std::get_if<schema::LoadError>(&read)) {
        qWarning("HyprConfig: the translation \"%s\" of %s is not valid, %s. Its texts are in "
                 "English.",
                 error->file.c_str(), qUtf8Printable(target.id()), placeOf(error->error).c_str());
        return {};
    }
    return std::move(std::get<schema::Translation>(read));
}

// Starts one target, whose module breaks no rule.
void start(TargetBridge &target, std::unique_ptr<version::Detector> detector, core::Module &module,
           const core::AppPlaces &places, const QString &language)
{
    version::Detector *running = detector.release();
    running->setParent(&target);
    const auto load = [&target, &module, running, schemas = places.schemas, state = places.state,
                       language](const version::Result &detected) {
        running->deleteLater();
        std::variant<std::vector<schema::SchemaFile>, schema::LoadError> files;
        schema::Translation translation;
        // A relative path would read the folder that the app was started in.
        if (detected.failure == version::Failure::None && schemas.is_absolute()) {
            files = schema::loadSchemas(schemas, toText(target.id()), module.info().locations);
            translation = translationOf(target, schemas, language);
        }
        if (const auto *error = std::get_if<schema::LoadError>(&files)) {
            qWarning("HyprConfig: the schema file \"%s\" of %s is not valid, %s.",
                     error->file.c_str(), qUtf8Printable(target.id()),
                     placeOf(error->error).c_str());
        }
        target.setDetected(detected, std::move(files), std::move(translation));
        if (target.status() == TargetBridge::Loading) {
            target.openFiles(module, state);
        }
    };
    QObject::connect(running, &version::Detector::finished, &target, load);
    running->start();
}

} // namespace

void startTargets(std::vector<StartingTarget> targets, const core::AppPlaces &places,
                  const QString &language)
{
    std::vector<const core::ModuleInfo *> modules;
    modules.reserve(targets.size());
    for (const StartingTarget &starting : targets) {
        modules.push_back(&starting.module->info());
    }
    const std::vector<std::optional<core::ModuleMistake>> mistakes =
        core::checkModules(modules, places.config);
    for (std::size_t i = 0; i < targets.size(); ++i) {
        StartingTarget &starting = targets[i];
        if (const auto &mistake = mistakes[i]) {
            qWarning("HyprConfig: the module of %s breaks the rule %s of core/modulecheck.h, so it "
                     "is not used.",
                     qUtf8Printable(starting.target->id()), core::nameOf(*mistake));
            starting.target->setModuleInvalid();
            continue;
        }
        starting.target->setHasOutsideConfig(starting.module->info().hasOutsideConfig);
        start(*starting.target, std::move(starting.detector), *starting.module, places, language);
    }
}

} // namespace hyprconfig::bridge

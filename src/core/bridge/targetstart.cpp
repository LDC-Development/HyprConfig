#include "core/bridge/targetstart.h"

#include "core/bridge/qmlvalue.h"
#include "core/bridge/targetbridge.h"
#include "core/json.h"
#include "core/schemaloader.h"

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

} // namespace

void startTarget(TargetBridge &target, std::unique_ptr<version::Detector> detector,
                 std::filesystem::path schemas, core::Module &module, std::filesystem::path state)
{
    version::Detector *running = detector.release();
    running->setParent(&target);
    const auto load = [&target, &module, running, schemas = std::move(schemas),
                       state = std::move(state)](const version::Result &detected) {
        running->deleteLater();
        std::variant<std::vector<schema::SchemaFile>, schema::LoadError> files;
        // A relative path would read the folder that the app was started in.
        if (detected.failure == version::Failure::None && schemas.is_absolute()) {
            files = schema::loadSchemas(schemas, toText(target.id()), module.info().locations);
        }
        if (const auto *error = std::get_if<schema::LoadError>(&files)) {
            qWarning("HyprConfig: the schema file \"%s\" of %s is not valid, %s.",
                     error->file.c_str(), qUtf8Printable(target.id()),
                     placeOf(error->error).c_str());
        }
        target.setDetected(detected, std::move(files));
        if (target.status() == TargetBridge::Loading) {
            target.openFiles(module, state);
        }
    };
    QObject::connect(running, &version::Detector::finished, &target, load);
    running->start();
}

} // namespace hyprconfig::bridge

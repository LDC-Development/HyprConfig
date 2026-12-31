#pragma once

#include "core/schemaloader.h"
#include "modules/hyprland/hyprland.h"

#include <QByteArray>
#include <QByteArrayList>
#include <QFile>
#include <QString>
#include <QtGlobal>
#include <utility>
#include <variant>
#include <vector>

// The options of Hyprland for commands (docs/contracts/hyprland-lists.md §4 and §9.2). The shipped
// schemas do not have them yet, because the window can't show a command and ask (§10 there). So
// this puts them in, for the tests.
namespace hyprconfig::tests {

struct SchemaPatch
{
    const char *before; // exactly once in each schema
    const char *added;  // right after it
};

inline constexpr SchemaPatch kCommandPatches[] = {
    {"      \"shortcuts\": {\"global\": {\"location\": \"calls\", \"path\": [\"calls\", "
     "\"shortcuts\"]}},\n",
     R"j(      "startup_programs": {
        "global": {"location": "calls", "path": ["calls", "startup_programs"]}
      },
)j"},
    {"          \"options\": [\"shortcuts\"", R"j(, "startup_programs")j"},
    {"          \"keys\": {\"type\": \"string\", \"format\": \"key-combination\", \"title\": "
     "\"Keys\"},\n",
     R"j(          "command": {
            "type": "string",
            "format": "command",
            "title": "Command",
            "x-when": {"field": "action", "equals": "run_command"}
          },
)j"},
    {"          \"keys\",\n          \"action\",\n", "          \"command\",\n"},
    {"              \"log_out\",\n", "              \"run_command\",\n"},
    {"              \"Log out\",\n", "              \"Run a command\",\n"},
    {"  \"options\": {\n", R"j(    "startup_programs": {
      "type": "array",
      "items": {
        "type": "object",
        "properties": {
          "command": {"type": "string", "format": "command", "title": "Command"},
          "enabled": {"type": "boolean", "default": true, "title": "Start it"}
        },
        "x-order": ["command", "enabled"],
        "required": ["command"]
      },
      "default": [],
      "maxItems": 100,
      "x-ordered": true,
      "x-itemKey": "command",
      "x-uniqueBy": ["command"],
      "title": "Programs to start",
      "x-apply": "restart"
    },
)j"},
};

// `changes` makes other entries of these, for a schema with a mistake. It has pairs: a text that is
// there once, and what takes its place.
inline std::vector<core::schema::SchemaFile> schemasWithCommands(const QByteArrayList &changes = {})
{
    std::vector<core::schema::SchemaFile> schemas;
    for (const char *name : {"0.56.json", "0.57.json"}) {
        QFile file(QStringLiteral(HYPRCONFIG_SCHEMA_DIR "/hyprland/") + QString::fromLatin1(name));
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("a schema of Hyprland can't be read");
        }
        QByteArray text = file.readAll();
        for (const auto &[before, added] : kCommandPatches) {
            if (text.count(before) != 1) {
                qFatal("not once in the schema: %s", before);
            }
            text.insert(text.indexOf(before) + qstrlen(before), added);
        }
        for (qsizetype i = 0; i + 1 < changes.size(); i += 2) {
            if (text.count(changes[i]) != 1) {
                qFatal("not once in the schema: %s", changes[i].constData());
            }
            text.replace(changes[i], changes[i + 1]);
        }
        auto read = core::schema::parseSchemaFile(text.toStdString(), modules::hyprland::kId,
                                                  modules::hyprland::locations());
        auto *parsed = std::get_if<core::schema::SchemaFile>(&read);
        if (parsed == nullptr) {
            qFatal("the schema with commands is not valid");
        }
        schemas.push_back(std::move(*parsed));
    }
    return schemas;
}

} // namespace hyprconfig::tests

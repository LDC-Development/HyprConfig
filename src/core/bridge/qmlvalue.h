#pragma once

#include "core/issue.h"
#include "core/json.h"
#include "core/schemasyntax.h"
#include "core/valueedit.h"
#include "core/valueschema.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantList>
#include <string>
#include <string_view>
#include <vector>

// Turning the core's values into the plain values QML gets, and back
// (docs/contracts/ui-bridge.md §3, "Values").
namespace hyprconfig::bridge {

[[nodiscard]] QString toQString(std::string_view text);
[[nodiscard]] QStringList toQStringList(const std::vector<std::string_view> &texts);
[[nodiscard]] QString toQString(core::schema::Version version);
[[nodiscard]] QStringList toQStringList(const std::vector<std::string> &texts);

// The path of a file as the user reads it, such as `~/.config/caelestia/shell.json`.
[[nodiscard]] QString displayName(const std::filesystem::path &file);

// The text in UTF-8. One with half a surrogate pair gives a text that is not UTF-8, so the core
// refuses it; Qt would put a `?` in its place, and change what the user typed.
[[nodiscard]] std::string toText(const QString &text);

// `value`, of the node `schema`, as QML gets it: a number is a double, a list a QVariantList, and a
// group or map a QVariantMap. Colors are always #RRGGBBAA, and the fields that a group's schema
// does not list are left out. A part of the wrong type is passed on as it is.
[[nodiscard]] QVariant toQml(const core::schema::ValueSchema &schema,
                             const core::json::Value &value);

// A value that came from QML, without the wrapper the engine puts around arrays and objects.
[[nodiscard]] QVariant fromQml(const QVariant &value);

// A value that came from QML, for the core to check. A whole number becomes an integer. What no
// option can hold becomes null, which the core refuses as the wrong type: `undefined`, a value of
// another type, and a list or object inside more of them than a schema can have.
[[nodiscard]] core::json::Value toJson(const QVariant &value);

// The number `value` holds, when it holds one. A boolean or a text is not a number.
[[nodiscard]] std::optional<double> numberIn(const QVariant &value);

// A position in a list: a whole number from 0. Nothing for anything else, like `undefined`.
[[nodiscard]] std::optional<std::size_t> toIndex(const QVariant &index);

// One step of a path (§6.7): a string, or a whole number from 0. Nothing for anything else.
[[nodiscard]] std::optional<core::ValuePathStep> toStep(const QVariant &step);

// A whole path. Nothing when one of its steps is not one.
[[nodiscard]] std::optional<core::schema::ValuePath> toPath(const QVariantList &path);
[[nodiscard]] QVariantList toQml(const core::schema::ValuePath &path);

} // namespace hyprconfig::bridge

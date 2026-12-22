#pragma once

#include "core/issue.h"
#include "core/json.h"
#include "core/schemasyntax.h"
#include "core/valueschema.h"

#include <optional>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <string>
#include <string_view>
#include <vector>

// Turning the core's values into the plain values QML gets, and back
// (docs/contracts/ui-bridge.md §3, "Values").
namespace hyprconfig::bridge {

[[nodiscard]] QString toQString(std::string_view text);
[[nodiscard]] QStringList toQStringList(const std::vector<std::string> &texts);
[[nodiscard]] QString toQString(core::schema::Version version);

// `value`, of the node `schema`, as QML gets it: a number is a double, a list a QVariantList, and a
// group or map a QVariantMap. Colors are always #RRGGBBAA, and the fields that a group's schema
// does not list are left out. A part of the wrong type is passed on as it is.
[[nodiscard]] QVariant toQml(const core::schema::ValueSchema &schema,
                             const core::json::Value &value);

// A value that came from QML, without the wrapper the engine puts around arrays and objects.
[[nodiscard]] QVariant fromQml(const QVariant &value);

// The number `value` holds, when it holds one. A boolean or a text is not a number.
[[nodiscard]] std::optional<double> numberIn(const QVariant &value);

// One step of a path (§6.7): a string, or a whole number from 0. Nothing for anything else.
[[nodiscard]] std::optional<core::ValuePathStep> toStep(const QVariant &step);

} // namespace hyprconfig::bridge

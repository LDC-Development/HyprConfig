#include "core/chosencommand.h"

#include "core/scalarcheck.h"

#include <algorithm>

namespace hyprconfig::core::schema {

namespace {

using Kind = ValueSchema::Kind;

bool isCommand(const Field &field)
{
    const ValueSchema &shape = resolved(*field.schema);
    return shape.kind == Kind::Scalar && shape.scalar.string.format == Format::Command;
}

} // namespace

const Field *commandField(const ValueSchema &option)
{
    const ValueSchema &list = resolved(option);
    if (list.kind != Kind::List) {
        return nullptr;
    }
    const std::vector<Field> &fields = resolved(*list.items).fields; // none unless it is a group
    const auto found = std::ranges::find_if(fields, isCommand);
    return found != fields.end() ? &*found : nullptr;
}

bool commandIsInPlace(const ValueSchema &option)
{
    const Field *field = commandField(option);
    if (field == nullptr) {
        return false;
    }
    const ScalarSchema &scalar = resolved(*field->schema).scalar;
    if (scalar.executes || !scalar.enumValues.empty() ||
        annotations(*field->schema).defaultValue != nullptr) {
        return false;
    }
    const auto holdsOne = [field](const json::Value &item) {
        return item.find(field->name) != nullptr;
    };
    const json::Value *item = annotations(*resolved(option).items).defaultValue;
    const json::Value *list = annotations(option).defaultValue;
    return (item == nullptr || !holdsOne(*item)) &&
           (list == nullptr || std::ranges::none_of(list->items(), holdsOne));
}

} // namespace hyprconfig::core::schema

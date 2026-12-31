#include "core/chosencommand.h"

#include "core/scalarcheck.h"

#include <algorithm>
#include <cstddef>

namespace hyprconfig::core::schema {

namespace {

using Kind = ValueSchema::Kind;

bool isCommand(const Field &field)
{
    const ValueSchema &shape = resolved(*field.schema);
    return shape.kind == Kind::Scalar && shape.scalar.string.format == Format::Command;
}

// How many nodes at and below this one have the format.
// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
std::size_t commandsIn(const ValueSchema &node)
{
    const ValueSchema &shape = resolved(node);
    switch (shape.kind) {
    case Kind::Scalar:
        return shape.scalar.string.format == Format::Command ? 1 : 0;
    case Kind::List:
        return commandsIn(*shape.items);
    case Kind::Map:
        return commandsIn(*shape.entries); // its names can't have the format (§5.5)
    case Kind::Group: {
        std::size_t count = 0;
        for (const Field &field : shape.fields) {
            count += commandsIn(*field.schema);
        }
        return count;
    }
    case Kind::Ref:
        break; // resolved() never returns one
    }
    return 0;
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
    const std::size_t count = commandsIn(option);
    if (count == 0) {
        return true;
    }
    const Field *field = commandField(option);
    if (count > 1 || field == nullptr) {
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

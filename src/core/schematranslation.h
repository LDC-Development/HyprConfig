#pragma once

#include "core/json.h"
#include "core/scalarschema.h"
#include "core/schemacatalog.h"
#include "core/schemamigrations.h"
#include "core/valueschema.h"

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// The translations of a schema's texts (docs/contracts/schema-format.md §10).
//
// A key of a translation file is a place, `:`, and a field: "panel.height:title". The place comes
// from the ids in the schema, so the schema itself holds no key. The functions below give those
// places. What they give is only for looking up a text, never part of a path or a command.
//
// The English texts stay in the schema: they are used where a translation has none, and the search
// needs both (ui-bridge §5.2).
namespace hyprconfig::core::schema {

// §10: the format version of a translation file this core reads.
inline constexpr int kTranslationVersion = 1;

// The name of a locale (§10): `pt_BR` or `de`.
[[nodiscard]] bool isLocale(std::string_view text);

// The texts of a target in one language. Made only by parseTranslation(); an empty one stands for
// English.
struct Translation
{
    std::string locale; // empty for English
    // By key. A key that matches no text of the schema is kept, and never asked for (§10).
    std::map<std::string, std::string, std::less<>> texts;
    std::map<std::string, std::vector<std::string>, std::less<>> searchWords; // `…:keywords`

    // The text for `field` at `place`, or `english`, the schema's own text, when there is none. A
    // text the schema does not have stays empty: its key matches nothing (§10).
    [[nodiscard]] std::string_view text(std::string_view place, std::string_view field,
                                        std::string_view english) const;
};

// Reads a translation document. `locale` is the name of its file, without ".json". The error is the
// first problem found, and says where it is as in parseCatalog(). A key that matches nothing is no
// error, whatever it looks like, but its text follows the rules too (§10).
[[nodiscard]] std::variant<Translation, SchemaError> parseTranslation(const json::Value &document,
                                                                      std::string_view locale);

// The places of the texts. That of an option is its id.
inline constexpr std::string_view kTargetPlace = "target";
[[nodiscard]] std::string placeOf(const Page &page);
[[nodiscard]] std::string placeOf(const Page &page, const Section &section);
[[nodiscard]] std::string placeOf(const Migration &migration);

// The search words of an option: the translated ones, then the English ones (ui-bridge §6.1). The
// views are into the option and the translation.
[[nodiscard]] std::vector<std::string_view> searchWords(const Option &option,
                                                        const Translation &translation);

// The texts of a value node. The views are into the node and the translation.
struct NodeTexts
{
    std::string_view title;       // empty when absent
    std::string_view description; // empty when absent
};

// The texts of the values of its `enum`, as in ScalarSchema.
struct EnumTexts
{
    std::vector<std::string_view> labels;
    std::vector<std::string_view> descriptions;
};

// The texts of `node`, which is at `place`: an option's id, or what one of the functions below
// gave.
//
// A `$ref` has a key only for a text written next to it. Everything else it shows is in the
// definition, whose place is the same for every `$ref` to it: "$defs/<name>".
[[nodiscard]] NodeTexts nodeTexts(const ValueSchema &node, std::string_view place,
                                  const Translation &translation);
[[nodiscard]] EnumTexts enumTexts(const ValueSchema &node, std::string_view place,
                                  const Translation &translation);

// The places of the nodes right below `node`, which is at `place`: a list's items, the values of a
// map, and the field `name` of a group.
[[nodiscard]] std::string itemsPlace(const ValueSchema &node, std::string_view place);
[[nodiscard]] std::string entriesPlace(const ValueSchema &node, std::string_view place);
[[nodiscard]] std::string fieldPlace(const ValueSchema &node, std::string_view place,
                                     std::string_view name);

} // namespace hyprconfig::core::schema

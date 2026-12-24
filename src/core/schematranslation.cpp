#include "core/schematranslation.h"

#include "core/characters.h"
#include "core/schemakeywords.h"
#include "core/schematext.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <utility>

namespace hyprconfig::core::schema {

namespace {

using detail::error;
using detail::FieldRule;
using detail::inChild;
using detail::memberIndex;

std::string join(std::string_view first, std::string_view middle, std::string_view last)
{
    std::string text;
    text.reserve(first.size() + middle.size() + last.size());
    text += first;
    text += middle;
    text += last;
    return text;
}

// What follows the first `:` of a key, or nothing: no id, property name or `$defs` name has a `:`,
// but an enum value may.
std::string_view fieldOf(std::string_view key)
{
    const std::size_t colon = key.find(':');
    return colon != std::string_view::npos ? key.substr(colon + 1) : std::string_view{};
}

std::optional<SchemaError> readStrings(const json::Value &strings, Translation &translation)
{
    const auto members = strings.members();
    for (std::size_t i = 0; i < members.size(); ++i) {
        const auto &[key, value] = members[i];
        const std::string_view field = fieldOf(key);
        if (field == "keywords") {
            if (auto failure = detail::readSearchWords(value, i, translation.searchWords[key])) {
                return failure;
            }
            continue;
        }
        if (value.kind() != json::Kind::String) {
            return error(SchemaErrorCode::WrongKeywordType, i);
        }
        // A field the contract does not list has the rules of a description (§10).
        const bool isTitle = field == "title" || field.starts_with("enum.");
        if (checkText(value.string(), isTitle ? TextKind::Title : TextKind::Description)) {
            return error(SchemaErrorCode::BadText, i);
        }
        translation.texts.emplace(key, value.string());
    }
    return std::nullopt;
}

// Where the shape of `node` is: its fields, items, entries and enum values.
std::string shapePlace(const ValueSchema &node, std::string_view place)
{
    return node.kind == ValueSchema::Kind::Ref ? "$defs/" + node.ref : std::string(place);
}

// The texts of an enum's values, which are at `place` as "<field>.<value>".
std::vector<std::string_view> valueTexts(const std::vector<json::Value> &values,
                                         const std::vector<std::string> &english,
                                         std::string_view place, std::string_view field,
                                         const Translation &translation)
{
    std::vector<std::string_view> texts;
    texts.reserve(english.size());
    for (std::size_t i = 0; i < english.size(); ++i) {
        const std::optional<std::int64_t> number = values[i].integer();
        const std::string value =
            number ? std::to_string(*number) : std::string(values[i].string());
        texts.push_back(translation.text(place, join(field, ".", value), english[i]));
    }
    return texts;
}

} // namespace

bool isLocale(std::string_view text)
{
    const std::size_t end = std::min(text.find('_'), text.size());
    const std::string_view language = text.substr(0, end);
    if (language.size() < 2 || language.size() > 3 ||
        !std::ranges::all_of(language, detail::isLower)) {
        return false;
    }
    const std::string_view region = text.substr(end);
    return region.empty() ||
           (region.size() == 3 && detail::isUpper(region[1]) && detail::isUpper(region[2]));
}

std::string_view Translation::text(std::string_view place, std::string_view field,
                                   std::string_view english) const
{
    if (english.empty() || texts.empty()) {
        return english;
    }
    const auto found = texts.find(join(place, ":", field));
    // An empty translation would hide the text.
    return found != texts.end() && !found->second.empty() ? found->second : english;
}

std::variant<Translation, SchemaError> parseTranslation(const json::Value &document,
                                                        std::string_view locale)
{
    static constexpr auto fields = std::to_array<FieldRule>({
        {.name = "hyprconfigTranslation", .required = true},
        {.name = "locale", .kind = json::Kind::String, .required = true},
        {.name = "strings", .kind = json::Kind::Object, .required = true},
    });
    // First, as in a schema: another format version may have other fields.
    const json::Value *format = document.find("hyprconfigTranslation");
    if (format != nullptr && format->integer() != kTranslationVersion) {
        return error(SchemaErrorCode::UnsupportedFormat,
                     memberIndex(document, "hyprconfigTranslation"));
    }
    if (auto failure = detail::checkObject(document, fields)) {
        return std::move(*failure);
    }
    Translation translation;
    if (auto failure = detail::readName(document, "locale", isLocale, translation.locale)) {
        return std::move(*failure);
    }
    if (translation.locale != locale) {
        return error(SchemaErrorCode::WrongLocale, memberIndex(document, "locale"));
    }
    if (auto failure = readStrings(*document.find("strings"), translation)) {
        return inChild(std::move(*failure), memberIndex(document, "strings"));
    }
    return translation;
}

std::string placeOf(const Page &page)
{
    return "group/" + page.id;
}

std::string placeOf(const Page &page, const Section &section)
{
    return join(placeOf(page), "/", section.id);
}

std::string placeOf(const Migration &migration)
{
    return "migration/" + migration.id;
}

std::vector<std::string_view> searchWords(const Option &option, const Translation &translation)
{
    std::vector<std::string_view> words;
    // Without English words, the key matches nothing (§10).
    if (!option.searchWords.empty()) {
        const auto found = translation.searchWords.find(join(option.id, ":", "keywords"));
        if (found != translation.searchWords.end()) {
            words.assign(found->second.begin(), found->second.end());
        }
        words.insert(words.end(), option.searchWords.begin(), option.searchWords.end());
    }
    return words;
}

NodeTexts nodeTexts(const ValueSchema &node, std::string_view place, const Translation &translation)
{
    const Annotations own = annotations(node);
    const std::string shapeAt = shapePlace(node, place);
    // Whether a text of a `$ref` is written next to it. Any other node has only its own.
    const auto placeFor = [&](const std::string &nextToRef) -> std::string_view {
        const bool isRef = node.kind == ValueSchema::Kind::Ref;
        return isRef && nextToRef.empty() ? std::string_view(shapeAt) : place;
    };
    return {
        .title = translation.text(placeFor(node.title), "title", own.title),
        .description = translation.text(placeFor(node.description), "description", own.description),
    };
}

EnumTexts enumTexts(const ValueSchema &node, std::string_view place, const Translation &translation)
{
    const ScalarSchema &scalar = resolved(node).scalar;
    const std::string at = shapePlace(node, place);
    return {
        .labels = valueTexts(scalar.enumValues, scalar.enumLabels, at, "enum", translation),
        .descriptions = valueTexts(scalar.enumValues, scalar.enumDescriptions, at,
                                   "enumDescription", translation),
    };
}

std::string itemsPlace(const ValueSchema &node, std::string_view place)
{
    return shapePlace(node, place) + "/items";
}

std::string entriesPlace(const ValueSchema &node, std::string_view place)
{
    return shapePlace(node, place) + "/additionalProperties";
}

std::string fieldPlace(const ValueSchema &node, std::string_view place, std::string_view name)
{
    return join(shapePlace(node, place), "/properties/", name);
}

} // namespace hyprconfig::core::schema

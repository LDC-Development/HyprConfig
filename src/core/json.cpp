#include "core/json.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace hyprconfig::core::json {

// ---------------------------------------------------------------------------------------------
// Value

Value::Value() = default;
Value::Value(Value &&other) noexcept = default;
Value &Value::operator=(Value &&other) noexcept = default;
Value::~Value() = default;

// Recursion is bounded by the nesting depth of the value, at most maxDepthCeiling.
Value Value::clone() const // NOLINT(misc-no-recursion)
{
    Value copy;
    if (const auto *items = std::get_if<std::vector<Value>>(&data_)) {
        std::vector<Value> copies;
        copies.reserve(items->size());
        for (const Value &item : *items) {
            copies.push_back(item.clone());
        }
        copy.data_ = std::move(copies);
    } else if (const auto *object = std::get_if<Object>(&data_)) {
        Object copies;
        copies.members.reserve(object->members.size());
        for (const Member &member : object->members) {
            copies.members.push_back(Member{.key = member.key, .value = member.value.clone()});
        }
        copies.byKey = object->byKey;
        copy.data_ = std::move(copies);
    } else if (const auto *text = std::get_if<std::string>(&data_)) {
        copy.data_ = *text;
    } else if (const auto *integer = std::get_if<std::int64_t>(&data_)) {
        copy.data_ = *integer;
    } else if (const auto *number = std::get_if<double>(&data_)) {
        copy.data_ = *number;
    } else if (const auto *boolean = std::get_if<bool>(&data_)) {
        copy.data_ = *boolean;
    }
    return copy;
}

Value Value::fromBoolean(bool value)
{
    Value result;
    result.data_ = value;
    return result;
}

Value Value::fromInteger(std::int64_t value)
{
    Value result;
    result.data_ = value;
    return result;
}

Value Value::fromNumber(double value)
{
    Value result;
    result.data_ = value;
    return result;
}

Value Value::fromString(std::string value)
{
    Value result;
    result.data_ = std::move(value);
    return result;
}

Value Value::fromItems(std::vector<Value> items)
{
    Value result;
    result.data_ = std::move(items);
    return result;
}

namespace {

// The indexes of `members`, sorted by key; equal keys stay in the order of `members`.
std::vector<std::size_t> sortedByKey(const std::vector<Member> &members)
{
    std::vector<std::size_t> order(members.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    std::ranges::stable_sort(order, std::less<>{}, [&members](std::size_t i) -> std::string_view {
        return members[i].key;
    });
    return order;
}

} // namespace

std::optional<Value> Value::fromMembers(std::vector<Member> members)
{
    Object object{.members = std::move(members), .byKey = {}};
    object.byKey = sortedByKey(object.members);
    const auto sameKey = [&object](std::size_t a, std::size_t b) {
        return object.members[a].key == object.members[b].key;
    };
    if (std::ranges::adjacent_find(object.byKey, sameKey) != object.byKey.end()) {
        return std::nullopt;
    }
    Value result;
    result.data_ = std::move(object);
    return result;
}

Kind Value::kind() const
{
    switch (data_.index()) {
    case 1:
        return Kind::Boolean;
    case 2:
        return Kind::Integer;
    case 3:
        return Kind::Number;
    case 4:
        return Kind::String;
    case 5:
        return Kind::Array;
    case 6:
        return Kind::Object;
    default:
        return Kind::Null;
    }
}

bool Value::boolean() const
{
    const bool *value = std::get_if<bool>(&data_);
    return value != nullptr && *value;
}

namespace {

// 2^63 as a double: every double below it (and at least -2^63) converts to std::int64_t exactly.
constexpr double twoToThe63 = 9223372036854775808.0;

// The double as std::int64_t when it is whole and in range, otherwise nothing.
std::optional<std::int64_t> exactInt64(double value)
{
    if (!std::isfinite(value) || std::trunc(value) != value || value < -twoToThe63 ||
        value >= twoToThe63) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(value);
}

} // namespace

std::optional<std::int64_t> Value::integer() const
{
    if (const auto *value = std::get_if<std::int64_t>(&data_)) {
        return *value;
    }
    if (const auto *value = std::get_if<double>(&data_)) {
        return exactInt64(*value);
    }
    return std::nullopt;
}

double Value::number() const
{
    if (const auto *value = std::get_if<std::int64_t>(&data_)) {
        return static_cast<double>(*value);
    }
    if (const auto *value = std::get_if<double>(&data_)) {
        return *value;
    }
    return 0.0;
}

bool Value::isWholeNumber() const
{
    if (std::holds_alternative<std::int64_t>(data_)) {
        return true;
    }
    if (const auto *value = std::get_if<double>(&data_)) {
        return std::isfinite(*value) && std::trunc(*value) == *value;
    }
    return false;
}

std::string_view Value::string() const
{
    if (const auto *value = std::get_if<std::string>(&data_)) {
        return *value;
    }
    return {};
}

std::span<const Value> Value::items() const
{
    if (const auto *value = std::get_if<std::vector<Value>>(&data_)) {
        return *value;
    }
    return {};
}

std::span<const Member> Value::members() const
{
    if (const auto *value = std::get_if<Object>(&data_)) {
        return value->members;
    }
    return {};
}

const Value *Value::find(std::string_view key) const
{
    const auto *object = std::get_if<Object>(&data_);
    if (object == nullptr) {
        return nullptr;
    }
    const auto it = std::ranges::lower_bound(
        object->byKey, key, std::less<>{},
        [object](std::size_t index) -> std::string_view { return object->members[index].key; });
    if (it == object->byKey.end() || object->members[*it].key != key) {
        return nullptr;
    }
    return &object->members[*it].value;
}

namespace {

bool numbersEqual(const Value &lhs, const Value &rhs)
{
    const auto lhsInteger = lhs.kind() == Kind::Integer;
    const auto rhsInteger = rhs.kind() == Kind::Integer;
    if (lhsInteger && rhsInteger) {
        return lhs.integer() == rhs.integer();
    }
    if (!lhsInteger && !rhsInteger) {
        return lhs.number() == rhs.number(); // -0.0 == 0.0
    }
    // One Integer and one double: equal only if the double holds exactly that integer.
    const Value &integer = lhsInteger ? lhs : rhs;
    const Value &other = lhsInteger ? rhs : lhs;
    const std::optional<std::int64_t> exact = exactInt64(other.number());
    return exact.has_value() && exact == integer.integer();
}

bool isNumber(Kind kind)
{
    return kind == Kind::Integer || kind == Kind::Number;
}

} // namespace

// Recursion is bounded by the nesting depth of the values, at most maxDepthCeiling.
bool operator==(const Value &lhs, const Value &rhs) // NOLINT(misc-no-recursion)
{
    const Kind lhsKind = lhs.kind();
    const Kind rhsKind = rhs.kind();
    if (isNumber(lhsKind) && isNumber(rhsKind)) {
        return numbersEqual(lhs, rhs);
    }
    if (lhsKind != rhsKind) {
        return false;
    }
    switch (lhsKind) {
    case Kind::Null:
        return true;
    case Kind::Boolean:
        return lhs.boolean() == rhs.boolean();
    case Kind::String:
        return lhs.string() == rhs.string();
    case Kind::Array: {
        const std::span<const Value> lhsItems = lhs.items();
        const std::span<const Value> rhsItems = rhs.items();
        if (lhsItems.size() != rhsItems.size()) {
            return false;
        }
        for (std::size_t i = 0; i < lhsItems.size(); ++i) {
            if (!(lhsItems[i] == rhsItems[i])) {
                return false;
            }
        }
        return true;
    }
    case Kind::Object: {
        // Keys are unique, so walking both key orders side by side compares them in O(n).
        const auto &lhsObject = std::get<Value::Object>(lhs.data_);
        const auto &rhsObject = std::get<Value::Object>(rhs.data_);
        if (lhsObject.members.size() != rhsObject.members.size()) {
            return false;
        }
        for (std::size_t i = 0; i < lhsObject.byKey.size(); ++i) {
            const Member &lhsMember = lhsObject.members[lhsObject.byKey[i]];
            const Member &rhsMember = rhsObject.members[rhsObject.byKey[i]];
            if (lhsMember.key != rhsMember.key || !(lhsMember.value == rhsMember.value)) {
                return false;
            }
        }
        return true;
    }
    case Kind::Integer:
    case Kind::Number:
        break; // handled above
    }
    return false;
}

// ---------------------------------------------------------------------------------------------
// Parser

namespace {

bool isJsonWhitespace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

bool inRange(unsigned char byte, unsigned char low, unsigned char high)
{
    return byte >= low && byte <= high;
}

struct ByteRange
{
    unsigned char low;
    unsigned char high;
};

// The bytes allowed right after `lead` in strict UTF-8 (Unicode, table 3-7). The narrower ranges
// rule out overlong forms (E0, F0), encoded surrogates (ED) and code points above U+10FFFF (F4).
ByteRange secondByteRange(unsigned char lead)
{
    switch (lead) {
    case 0xE0:
        return {.low = 0xA0, .high = 0xBF};
    case 0xED:
        return {.low = 0x80, .high = 0x9F};
    case 0xF0:
        return {.low = 0x90, .high = 0xBF};
    case 0xF4:
        return {.low = 0x80, .high = 0x8F};
    default:
        return {.low = 0x80, .high = 0xBF};
    }
}

// The length of a sequence that starts with `lead`, or 0 for a byte that never starts one
// (0x80-0xC1, 0xF5-0xFF).
std::size_t utf8LengthFromLead(unsigned char lead)
{
    if (lead <= 0x7F) {
        return 1;
    }
    if (inRange(lead, 0xC2, 0xDF)) {
        return 2;
    }
    if (inRange(lead, 0xE0, 0xEF)) {
        return 3;
    }
    if (inRange(lead, 0xF0, 0xF4)) {
        return 4;
    }
    return 0;
}

// Returns the length of the strict UTF-8 sequence starting at `bytes[pos]`, or 0 when it is not
// valid: no overlong forms, no encoded surrogates, nothing above U+10FFFF, nothing truncated.
std::size_t utf8SequenceLength(std::string_view bytes, std::size_t pos)
{
    const auto lead = static_cast<unsigned char>(bytes[pos]);
    const std::size_t length = utf8LengthFromLead(lead);
    if (length <= 1) {
        return length;
    }
    if (bytes.size() - pos < length) {
        return 0;
    }
    const ByteRange second = secondByteRange(lead);
    if (!inRange(static_cast<unsigned char>(bytes[pos + 1]), second.low, second.high)) {
        return 0;
    }
    for (std::size_t i = 2; i < length; ++i) {
        if (!inRange(static_cast<unsigned char>(bytes[pos + i]), 0x80, 0xBF)) {
            return 0;
        }
    }
    return length;
}

// The offset of the first byte that is not strict UTF-8, or nothing.
std::optional<std::size_t> findInvalidUtf8(std::string_view bytes)
{
    std::size_t pos = 0;
    while (pos < bytes.size()) {
        const std::size_t length = utf8SequenceLength(bytes, pos);
        if (length == 0) {
            return pos;
        }
        pos += length;
    }
    return std::nullopt;
}

void appendUtf8(std::string &out, char32_t codePoint)
{
    const auto put = [&out](char32_t byte) { out += static_cast<char>(byte); };
    constexpr char32_t continuationMarker = 0x80;
    constexpr char32_t sixBits = 0x3F;
    if (codePoint < 0x80) {
        put(codePoint);
    } else if (codePoint < 0x800) {
        put(char32_t{0xC0} | (codePoint >> 6U));
        put(continuationMarker | (codePoint & sixBits));
    } else if (codePoint < 0x10000) {
        put(char32_t{0xE0} | (codePoint >> 12U));
        put(continuationMarker | ((codePoint >> 6U) & sixBits));
        put(continuationMarker | (codePoint & sixBits));
    } else {
        put(char32_t{0xF0} | (codePoint >> 18U));
        put(continuationMarker | ((codePoint >> 12U) & sixBits));
        put(continuationMarker | ((codePoint >> 6U) & sixBits));
        put(continuationMarker | (codePoint & sixBits));
    }
}

ParseError makeError(std::string_view bytes, ParseErrorCode code, std::size_t offset)
{
    const std::string_view before = bytes.substr(0, std::min(offset, bytes.size()));
    const auto lines = static_cast<std::size_t>(std::ranges::count(before, '\n'));
    const std::size_t lastNewline = before.rfind('\n');
    const std::size_t lineStart = lastNewline == std::string_view::npos ? 0 : lastNewline + 1;
    return ParseError{
        .code = code,
        .offset = offset,
        .line = lines + 1,
        .column = offset - lineStart + 1,
    };
}

} // namespace

namespace detail {

// Recursive descent. Each nested array or object adds one level, and the depth is checked
// before descending, so the recursion is at most Limits::maxDepth (and maxDepthCeiling) deep.
class JsonParser
{
  public:
    JsonParser(std::string_view bytes, const Limits &limits)
        : bytes_(bytes), maxDepth_(std::min(limits.maxDepth, maxDepthCeiling))
    {
    }

    std::variant<Value, ParseError> run()
    {
        skipWhitespace();
        Value root;
        if (!parseValue(root)) {
            return makeError(bytes_, error_, errorOffset_);
        }
        skipWhitespace();
        if (pos_ != bytes_.size()) {
            return makeError(bytes_, ParseErrorCode::TrailingContent, pos_);
        }
        return root;
    }

  private:
    std::string_view bytes_;
    std::size_t maxDepth_;
    std::size_t pos_ = 0;
    std::size_t depth_ = 0;
    ParseErrorCode error_ = ParseErrorCode::UnexpectedEnd;
    std::size_t errorOffset_ = 0;

    bool fail(ParseErrorCode code, std::size_t offset)
    {
        error_ = code;
        errorOffset_ = offset;
        return false;
    }

    // Fails with UnexpectedEnd at the end of the text, UnexpectedCharacter elsewhere.
    bool failHere()
    {
        return fail(atEnd() ? ParseErrorCode::UnexpectedEnd : ParseErrorCode::UnexpectedCharacter,
                    pos_);
    }

    [[nodiscard]] bool atEnd() const { return pos_ >= bytes_.size(); }
    [[nodiscard]] char peek() const { return atEnd() ? '\0' : bytes_[pos_]; }

    void skipWhitespace()
    {
        while (!atEnd() && isJsonWhitespace(bytes_[pos_])) {
            ++pos_;
        }
    }

    bool parseValue(Value &out) // NOLINT(misc-no-recursion): bounded by maxDepth_
    {
        if (atEnd()) {
            return failHere();
        }
        switch (bytes_[pos_]) {
        case '{':
            return parseObject(out);
        case '[':
            return parseArray(out);
        case '"': {
            std::string text;
            if (!parseString(text)) {
                return false;
            }
            out.data_ = std::move(text);
            return true;
        }
        case 't':
            return parseLiteral("true", out, true);
        case 'f':
            return parseLiteral("false", out, false);
        case 'n':
            return parseLiteral("null", out, std::monostate{});
        default:
            if (bytes_[pos_] == '-' || isDigit(bytes_[pos_])) {
                return parseNumber(out);
            }
            return failHere();
        }
    }

    template <typename T> bool parseLiteral(std::string_view word, Value &out, T value)
    {
        for (const char expected : word) {
            if (atEnd() || bytes_[pos_] != expected) {
                return failHere();
            }
            ++pos_;
        }
        out.data_ = value;
        return true;
    }

    bool enterContainer()
    {
        if (depth_ >= maxDepth_) {
            return fail(ParseErrorCode::TooDeep, pos_);
        }
        ++depth_;
        ++pos_; // the `[` or `{`
        return true;
    }

    bool parseArray(Value &out) // NOLINT(misc-no-recursion): bounded by maxDepth_
    {
        if (!enterContainer()) {
            return false;
        }
        std::vector<Value> items;
        skipWhitespace();
        if (peek() == ']') {
            ++pos_;
        } else {
            bool done = false;
            while (!done) {
                Value item;
                if (!parseValue(item)) {
                    return false;
                }
                items.push_back(std::move(item));
                if (!parseSeparator(']', done)) {
                    return false;
                }
            }
        }
        --depth_;
        items.shrink_to_fit();
        out.data_ = std::move(items);
        return true;
    }

    // After an item or member: either `close`, which ends the container (`done`), or a comma
    // followed by another item.
    bool parseSeparator(char close, bool &done)
    {
        skipWhitespace();
        if (peek() == close) {
            ++pos_;
            done = true;
            return true;
        }
        if (peek() != ',') {
            return failHere();
        }
        ++pos_;
        skipWhitespace();
        if (peek() == close) {
            return fail(ParseErrorCode::TrailingComma, pos_);
        }
        return true;
    }

    // `"key": value`; pos_ is where the key should start.
    bool parseMember(Member &member) // NOLINT(misc-no-recursion): bounded by maxDepth_
    {
        if (peek() != '"') {
            return failHere();
        }
        if (!parseString(member.key)) {
            return false;
        }
        skipWhitespace();
        if (peek() != ':') {
            return failHere();
        }
        ++pos_;
        skipWhitespace();
        return parseValue(member.value);
    }

    bool parseObject(Value &out) // NOLINT(misc-no-recursion): bounded by maxDepth_
    {
        if (!enterContainer()) {
            return false;
        }
        Value::Object object;
        std::vector<std::size_t> keyOffsets;
        skipWhitespace();
        if (peek() == '}') {
            ++pos_;
        } else {
            bool done = false;
            while (!done) {
                keyOffsets.push_back(pos_);
                Member member;
                if (!parseMember(member)) {
                    return false;
                }
                object.members.push_back(std::move(member));
                if (!parseSeparator('}', done)) {
                    return false;
                }
            }
        }
        --depth_;
        if (!indexKeys(object, keyOffsets)) {
            return false;
        }
        object.members.shrink_to_fit();
        out.data_ = std::move(object);
        return true;
    }

    // Sorts the member indexes by key (O(n log n)) and fails on a duplicate. The error points at
    // the first key, in file order, that repeats an earlier key of the same object.
    bool indexKeys(Value::Object &object, const std::vector<std::size_t> &keyOffsets)
    {
        const std::vector<Member> &members = object.members;
        object.byKey = sortedByKey(members);
        std::optional<std::size_t> firstDuplicate;
        for (std::size_t i = 1; i < object.byKey.size(); ++i) {
            const std::size_t previous = object.byKey[i - 1];
            const std::size_t current = object.byKey[i];
            if (members[previous].key == members[current].key &&
                (!firstDuplicate || current < *firstDuplicate)) {
                firstDuplicate = current;
            }
        }
        if (firstDuplicate) {
            return fail(ParseErrorCode::DuplicateKey, keyOffsets[*firstDuplicate]);
        }
        return true;
    }

    // Reads four hex digits after `\u`; pos_ is on the `u`.
    bool parseHex4(char32_t &out)
    {
        const std::size_t escapeStart = pos_ - 1;
        if (bytes_.size() - pos_ < 5) {
            return fail(ParseErrorCode::BadEscape, escapeStart);
        }
        char32_t value = 0;
        for (std::size_t i = 1; i <= 4; ++i) {
            const char c = bytes_[pos_ + i];
            unsigned int digit = 0;
            if (c >= '0' && c <= '9') {
                digit = static_cast<unsigned int>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                digit = static_cast<unsigned int>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                digit = static_cast<unsigned int>(c - 'A' + 10);
            } else {
                return fail(ParseErrorCode::BadEscape, escapeStart);
            }
            value = (value << 4U) | digit;
        }
        pos_ += 5;
        out = value;
        return true;
    }

    // pos_ is on the `\`.
    bool parseEscape(std::string &out)
    {
        const std::size_t escapeStart = pos_;
        ++pos_;
        if (atEnd()) {
            return fail(ParseErrorCode::UnexpectedEnd, pos_);
        }
        const char c = bytes_[pos_];
        switch (c) {
        case '"':
        case '\\':
        case '/':
            out += c;
            break;
        case 'b':
            out += '\b';
            break;
        case 'f':
            out += '\f';
            break;
        case 'n':
            out += '\n';
            break;
        case 'r':
            out += '\r';
            break;
        case 't':
            out += '\t';
            break;
        case 'u':
            return parseUnicodeEscape(out, escapeStart);
        default:
            return fail(ParseErrorCode::BadEscape, escapeStart);
        }
        ++pos_;
        return true;
    }

    bool parseUnicodeEscape(std::string &out, std::size_t escapeStart)
    {
        constexpr char32_t highFirst = 0xD800;
        constexpr char32_t highLast = 0xDBFF;
        constexpr char32_t lowFirst = 0xDC00;
        constexpr char32_t lowLast = 0xDFFF;

        char32_t unit = 0;
        if (!parseHex4(unit)) {
            return false;
        }
        if (unit == 0) {
            return fail(ParseErrorCode::NullCharacter, escapeStart);
        }
        if (unit >= lowFirst && unit <= lowLast) {
            return fail(ParseErrorCode::LoneSurrogate, escapeStart);
        }
        if (unit < highFirst || unit > highLast) {
            appendUtf8(out, unit);
            return true;
        }
        // A high surrogate must be followed right away by `\u` and a low surrogate.
        if (bytes_.substr(pos_, 2) != "\\u") {
            return fail(ParseErrorCode::LoneSurrogate, escapeStart);
        }
        ++pos_; // now on the `u`
        char32_t low = 0;
        if (!parseHex4(low)) {
            return false;
        }
        if (low < lowFirst || low > lowLast) {
            return fail(ParseErrorCode::LoneSurrogate, escapeStart);
        }
        appendUtf8(out, 0x10000 + ((unit - highFirst) << 10U) + (low - lowFirst));
        return true;
    }

    // pos_ is on the opening quote. The whole text is already known to be strict UTF-8.
    bool parseString(std::string &out)
    {
        ++pos_;
        while (true) {
            // Copy the run of plain bytes in one go.
            const std::size_t runStart = pos_;
            while (!atEnd()) {
                const auto byte = static_cast<unsigned char>(bytes_[pos_]);
                if (byte == '"' || byte == '\\' || byte < 0x20) {
                    break;
                }
                ++pos_;
            }
            out.append(bytes_.substr(runStart, pos_ - runStart));
            if (atEnd()) {
                return fail(ParseErrorCode::UnexpectedEnd, pos_);
            }
            const char c = bytes_[pos_];
            if (c == '"') {
                ++pos_;
                return true;
            }
            if (c == '\\') {
                if (!parseEscape(out)) {
                    return false;
                }
                continue;
            }
            return fail(ParseErrorCode::ControlCharacter, pos_);
        }
    }

    // Reads digits and returns how many there were.
    std::size_t skipDigits()
    {
        const std::size_t from = pos_;
        while (!atEnd() && isDigit(bytes_[pos_])) {
            ++pos_;
        }
        return pos_ - from;
    }

    // Moves past a number that follows the JSON grammar:
    //   -? (0 | [1-9][0-9]*) (.[0-9]+)? ([eE][+-]?[0-9]+)?
    // `isInteger` tells whether it has neither fraction nor exponent.
    bool scanNumber(std::size_t start, bool &isInteger)
    {
        if (peek() == '-') {
            ++pos_;
        }
        if (peek() == '0') {
            ++pos_;
            if (isDigit(peek())) {
                return fail(ParseErrorCode::BadNumber, start); // leading zero
            }
        } else if (skipDigits() == 0) {
            return fail(ParseErrorCode::BadNumber, start);
        }
        isInteger = true;
        if (peek() == '.') {
            isInteger = false;
            ++pos_;
            if (skipDigits() == 0) {
                return fail(ParseErrorCode::BadNumber, start);
            }
        }
        if (peek() == 'e' || peek() == 'E') {
            isInteger = false;
            ++pos_;
            if (peek() == '+' || peek() == '-') {
                ++pos_;
            }
            if (skipDigits() == 0) {
                return fail(ParseErrorCode::BadNumber, start);
            }
        }
        return true;
    }

    // Converts a valid lexeme with std::from_chars: no locale, no exceptions.
    bool parseNumber(Value &out)
    {
        const std::size_t start = pos_;
        bool isInteger = true;
        if (!scanNumber(start, isInteger)) {
            return false;
        }
        const std::string_view lexeme = bytes_.substr(start, pos_ - start);
        const char *first = lexeme.data();
        const char *last = lexeme.data() + lexeme.size();

        if (isInteger) {
            std::int64_t integer = 0;
            const auto [ptr, ec] = std::from_chars(first, last, integer);
            if (ec == std::errc{} && ptr == last) {
                out.data_ = integer;
                return true;
            }
            // Too large for std::int64_t: read it as a double below.
        }

        double number = 0.0;
        const auto [ptr, ec] = std::from_chars(first, last, number);
        if (ec == std::errc::result_out_of_range) {
            return fail(ParseErrorCode::NumberOutOfRange, start); // overflow or underflow
        }
        if (ec != std::errc{} || ptr != last) {
            return fail(ParseErrorCode::BadNumber, start);
        }
        // libstdc++ reports an underflow to zero as out of range but returns subnormals as
        // success; check both here so the rule does not depend on the library.
        const std::string_view mantissa = lexeme.substr(0, lexeme.find_first_of("eE"));
        const bool nonZeroMantissa = mantissa.find_first_of("123456789") != std::string_view::npos;
        if (!std::isfinite(number) || std::fpclassify(number) == FP_SUBNORMAL ||
            (number == 0.0 && nonZeroMantissa)) {
            return fail(ParseErrorCode::NumberOutOfRange, start);
        }
        out.data_ = number;
        return true;
    }
};

} // namespace detail

std::variant<Value, ParseError> parse(std::string_view bytes, const Limits &limits)
{
    if (bytes.size() > limits.maxBytes) {
        return makeError(bytes, ParseErrorCode::TooLarge, limits.maxBytes);
    }
    if (bytes.starts_with("\xEF\xBB\xBF")) {
        return makeError(bytes, ParseErrorCode::ByteOrderMark, 0);
    }
    if (const std::optional<std::size_t> invalid = findInvalidUtf8(bytes)) {
        return makeError(bytes, ParseErrorCode::InvalidUtf8, *invalid);
    }
    return detail::JsonParser(bytes, limits).run();
}

// ---------------------------------------------------------------------------------------------
// Reading files

namespace {

// Closes a file descriptor when it goes out of scope.
class FileDescriptor
{
  public:
    explicit FileDescriptor(int fd) : fd_(fd) {}
    FileDescriptor(const FileDescriptor &) = delete;
    FileDescriptor &operator=(const FileDescriptor &) = delete;
    FileDescriptor(FileDescriptor &&) = delete;
    FileDescriptor &operator=(FileDescriptor &&) = delete;
    ~FileDescriptor()
    {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }
    [[nodiscard]] int get() const { return fd_; }

  private:
    int fd_;
};

// Reads until the end of the file, but never more than `cap` bytes. `sizeHint` is the size
// fstat reported, used only for the first allocation. Nothing when a read fails.
std::optional<std::string> readAtMost(int fd, std::size_t cap, std::size_t sizeHint)
{
    std::string content(std::min(cap, sizeHint + 1), '\0');
    std::size_t used = 0;
    while (used < cap) {
        if (used == content.size()) {
            content.resize(std::min(cap, (content.size() * 2) + 1));
        }
        const ssize_t got = ::read(fd, content.data() + used, content.size() - used);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got < 0) {
            return std::nullopt;
        }
        if (got == 0) {
            break;
        }
        used += static_cast<std::size_t>(got);
    }
    content.resize(used);
    return content;
}

} // namespace

std::variant<std::string, ReadError> readFile(const std::filesystem::path &path,
                                              std::size_t maxBytes)
{
    // Check the type first, so a FIFO or device is never opened.
    std::error_code ec;
    const std::filesystem::file_status status = std::filesystem::status(path, ec);
    if (status.type() == std::filesystem::file_type::not_found) {
        return ReadError{ReadErrorCode::NotFound};
    }
    if (ec) {
        return ReadError{ReadErrorCode::ReadFailed};
    }
    if (status.type() != std::filesystem::file_type::regular) {
        return ReadError{ReadErrorCode::NotRegularFile};
    }

    // The path could change between the check and the open. O_NONBLOCK keeps a FIFO put there
    // in the meantime from blocking the open, and fstat checks the file actually opened.
    const FileDescriptor fd(::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY));
    if (fd.get() < 0) {
        return ReadError{errno == ENOENT ? ReadErrorCode::NotFound : ReadErrorCode::ReadFailed};
    }
    struct stat info{};
    if (::fstat(fd.get(), &info) != 0) {
        return ReadError{ReadErrorCode::ReadFailed};
    }
    if (!S_ISREG(info.st_mode)) {
        return ReadError{ReadErrorCode::NotRegularFile};
    }
    if (std::cmp_less(info.st_size, 0) || std::cmp_greater(info.st_size, maxBytes)) {
        return ReadError{ReadErrorCode::TooLarge};
    }
    // It is a regular file: read it in blocking mode, so a FUSE or network file system never
    // answers a read with EAGAIN.
    const int flags = ::fcntl(fd.get(), F_GETFL);
    if (flags < 0 || ::fcntl(fd.get(), F_SETFL,
                             static_cast<int>(static_cast<unsigned int>(flags) &
                                              ~static_cast<unsigned int>(O_NONBLOCK))) != 0) {
        return ReadError{ReadErrorCode::ReadFailed};
    }

    // Read at most maxBytes + 1 bytes: the file can grow after fstat.
    const std::size_t cap =
        maxBytes == std::numeric_limits<std::size_t>::max() ? maxBytes : maxBytes + 1;
    std::optional<std::string> content =
        readAtMost(fd.get(), cap, static_cast<std::size_t>(info.st_size));
    if (!content) {
        return ReadError{ReadErrorCode::ReadFailed};
    }
    if (content->size() > maxBytes) {
        return ReadError{ReadErrorCode::TooLarge};
    }
    return std::move(*content);
}

} // namespace hyprconfig::core::json

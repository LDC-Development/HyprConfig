#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// A strict JSON reader for the files HyprConfig loads: schemas and translation files
// (docs/contracts/schema-format.md, §2 and §13).
//
// Why not QJsonDocument: it keeps the last of two duplicate keys without saying so, skips a
// byte order mark, accepts nesting up to 1024 levels, `\u0000` and lone surrogates, has no size
// limit and sorts object keys. The contract needs the opposite: reject the whole file on any of
// these, check the limits before building anything, and keep the order of object members.
//
// What this reader accepts is exactly RFC 8259 JSON in strict UTF-8, with these extra rules:
// - no byte order mark;
// - no duplicate key in any object (keys compared after unescaping);
// - no `\u0000` escape and no lone or mismatched surrogate escape;
// - no number that overflows a double, or that is not zero but would become zero or a
//   subnormal double;
// - the size and nesting limits given by the caller.
// Errors never carry any part of the file's content, only where the problem is.
namespace hyprconfig::core::json {

enum class Kind : std::uint8_t
{
    Null,
    Boolean,
    Integer, // a number written without fraction or exponent that fits in std::int64_t
    Number,  // any other number, held as a double
    String,
    Array,
    Object,
};

struct Member;

namespace detail {
class JsonParser;
} // namespace detail

// A JSON value, made by parse(), clone() or the from…() functions; a default-constructed Value is
// null.
// Values can be moved but not copied, so a large tree is never copied by accident; clone()
// makes a deep copy when one is really needed.
//
// Each accessor returns the value when kind() matches it and an empty or zero result otherwise,
// so a caller that checked kind() first never gets a surprise and one that did not cannot crash.
class Value
{
  public:
    Value();
    Value(const Value &other) = delete;
    Value(Value &&other) noexcept;
    Value &operator=(const Value &other) = delete;
    Value &operator=(Value &&other) noexcept;
    ~Value();

    // A deep copy.
    [[nodiscard]] Value clone() const;

    // New values, for what the user edits. Unlike parse(), they take a number that is not finite, a
    // text that is not strict UTF-8 and any nesting: the value checks (core/valuecheck.h) refuse
    // the first two, and the caller keeps the nesting within maxDepthCeiling.
    [[nodiscard]] static Value fromBoolean(bool value);
    [[nodiscard]] static Value fromInteger(std::int64_t value);
    [[nodiscard]] static Value fromNumber(double value);
    [[nodiscard]] static Value fromString(std::string value);
    [[nodiscard]] static Value fromItems(std::vector<Value> items);
    // Nothing when two members have the same key.
    [[nodiscard]] static std::optional<Value> fromMembers(std::vector<Member> members);

    [[nodiscard]] Kind kind() const;

    // The boolean; false when the value is not a boolean.
    [[nodiscard]] bool boolean() const;

    // The value as std::int64_t when it is a number with exactly that value: an Integer, or a
    // Number that is whole and inside the range of std::int64_t (so 1.0 gives 1). Otherwise
    // nothing.
    [[nodiscard]] std::optional<std::int64_t> integer() const;

    // The value as a double for Integer and Number (an Integer above 2^53 may be rounded);
    // 0.0 for every other kind.
    [[nodiscard]] double number() const;

    // True for an Integer, and for a Number without a fractional part (1.0, 1e3).
    [[nodiscard]] bool isWholeNumber() const;

    // The unescaped UTF-8 text of a string; empty for every other kind.
    [[nodiscard]] std::string_view string() const;

    // The items of an array, in file order; empty for every other kind.
    [[nodiscard]] std::span<const Value> items() const;

    // The members of an object, in file order; empty for every other kind.
    [[nodiscard]] std::span<const Member> members() const;

    // The value of the member called `key` (compared byte for byte with the unescaped key), or
    // nullptr when there is none or this is not an object. O(log n).
    [[nodiscard]] const Value *find(std::string_view key) const;

    // Equality as defined by JSON Schema (core, §4.2.2): same kind of value, strings equal byte
    // for byte, arrays equal item by item in order, objects equal when they have the same keys
    // with equal values, in any order. Numbers: two Integers are equal as std::int64_t, two
    // Numbers as doubles (-0.0 == 0.0), and an Integer equals a Number only when the double holds
    // exactly that integer (1 == 1.0). Within the contract's integer range, ±(2^53 - 1), this is
    // equality of mathematical values; beyond it, a Number is only as exact as its double.
    friend bool operator==(const Value &lhs, const Value &rhs);

  private:
    friend class detail::JsonParser;

    struct Object
    {
        std::vector<Member> members;    // file order
        std::vector<std::size_t> byKey; // indexes into members, sorted by key
    };

    std::variant<std::monostate, bool, std::int64_t, double, std::string, std::vector<Value>,
                 Object>
        data_;
};

struct Member
{
    std::string key;
    Value value;
};

// The deepest nesting parse() ever allows, whatever Limits::maxDepth says. It keeps the
// recursion in parse(), ~Value(), clone() and operator== bounded for every caller.
inline constexpr std::size_t maxDepthCeiling = 256;

struct Limits
{
    std::size_t maxBytes;
    // The deepest nesting of arrays and objects. A root object or array is at depth 1. A value
    // above maxDepthCeiling counts as maxDepthCeiling.
    std::size_t maxDepth;
};

// The limits of docs/contracts/schema-format.md §13.
inline constexpr Limits schemaFileLimits{.maxBytes = std::size_t{2} * 1024 * 1024, .maxDepth = 32};
inline constexpr Limits translationFileLimits{.maxBytes = std::size_t{1024} * 1024, .maxDepth = 32};

enum class ParseErrorCode : std::uint8_t
{
    TooLarge,            // more bytes than Limits::maxBytes
    TooDeep,             // arrays and objects nested deeper than Limits::maxDepth (or than
                         // maxDepthCeiling)
    ByteOrderMark,       // the file starts with a UTF-8 byte order mark
    InvalidUtf8,         // a byte sequence that is not strict UTF-8
    UnexpectedEnd,       // the text is empty or ends before the value is complete; inside a
                         // string, a cut \uXXXX escape is BadEscape instead, and a high
                         // surrogate escape at the very end is LoneSurrogate
    UnexpectedCharacter, // a character the grammar does not allow here
    TrailingContent,     // something other than whitespace after the value
    TrailingComma,       // a comma right before `]` or `}`
    DuplicateKey,        // a key that appears twice in the same object
    ControlCharacter,    // a raw byte 0x00-0x1F inside a string
    NullCharacter,       // the escape \u0000
    BadEscape,           // an escape other than \" \\ \/ \b \f \n \r \t \uXXXX
    LoneSurrogate,       // a \u escape for a surrogate that is not part of a valid pair
    BadNumber,           // a number that does not follow the JSON grammar (01, 1., -, 1e)
    NumberOutOfRange,    // a number too large for a double, or one that would round to 0 or
                         // to a subnormal double
};

// Where parsing stopped. `offset` counts bytes from the start of the text. `line` and `column`
// start at 1; a line ends at LF and the column counts bytes, not characters.
struct ParseError
{
    ParseErrorCode code;
    std::size_t offset;
    std::size_t line;
    std::size_t column;
};

// Parses `bytes` as one JSON value. The size limit is checked before anything else, the depth
// limit before entering each array or object. Never throws (apart from std::bad_alloc).
[[nodiscard]] std::variant<Value, ParseError> parse(std::string_view bytes, const Limits &limits);

enum class ReadErrorCode : std::uint8_t
{
    NotFound,       // nothing at the path
    NotRegularFile, // a directory, FIFO, socket, device, ...
    TooLarge,       // more than maxBytes bytes
    ReadFailed,     // any other error while checking, opening or reading
};

struct ReadError
{
    ReadErrorCode code;
};

// Reads a whole regular file, at most `maxBytes` bytes. A symbolic link is followed. Anything
// that is not a regular file is refused before reading, so a FIFO or device never blocks.
[[nodiscard]] std::variant<std::string, ReadError> readFile(const std::filesystem::path &path,
                                                            std::size_t maxBytes);

} // namespace hyprconfig::core::json

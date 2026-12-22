// Tests for hyprconfig::core::json, the strict JSON reader for schema and translation files.
//
// - Every error code, with the offset it reports.
// - The limits at their boundaries: size (maxBytes and maxBytes + 1) and depth (32 and 33).
// - Duplicate keys at the top level, nested, inside arrays and written with escapes.
// - Strict UTF-8, escapes and surrogates, numbers at the edges of int64 and double.
// - Equality (JSON Schema rules) and member order.
// - A large object, the example schema and translation, and random mutations of the example.
// - readFile on regular files, too large files, a directory, a FIFO and a missing file.
//
// Nothing here reads or writes outside the repository's test data and temporary directories.

#include "core/json.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <QByteArray>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QString>
#include <QTemporaryDir>
#include <QTest>
#include <random>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <utility>
#include <variant>
#include <vector>

namespace json = hyprconfig::core::json;
using json::Kind;
using json::ParseErrorCode;
using namespace std::string_view_literals;

namespace {

QByteArray bytes(std::string_view text)
{
    return {text.data(), static_cast<qsizetype>(text.size())};
}

std::string_view view(const QByteArray &data)
{
    return {data.constData(), static_cast<std::size_t>(data.size())};
}

QByteArray codeName(ParseErrorCode code)
{
    return QByteArray::number(static_cast<int>(code));
}

// Parses `text` into `out`. Prints the error and returns false if the text is not valid.
bool parseValid(json::Value &out, std::string_view text,
                const json::Limits &limits = json::schemaFileLimits)
{
    auto result = json::parse(text, limits);
    if (const auto *error = std::get_if<json::ParseError>(&result)) {
        qWarning("unexpected error %d at offset %zu", static_cast<int>(error->code), error->offset);
        return false;
    }
    out = std::get<json::Value>(std::move(result));
    return true;
}

// Parses `text`, expecting an error, and puts it in `out`. Returns false if the text is valid.
bool parseFails(json::ParseError &out, std::string_view text,
                const json::Limits &limits = json::schemaFileLimits)
{
    const auto result = json::parse(text, limits);
    if (const auto *error = std::get_if<json::ParseError>(&result)) {
        out = *error;
        return true;
    }
    return false;
}

struct ErrorCase
{
    const char *name;
    std::string_view input;
    ParseErrorCode code;
    std::size_t offset;
};

// Short constructors keep the tables below one row per line.
constexpr ErrorCase fails(const char *name, std::string_view input, ParseErrorCode code,
                          std::size_t offset)
{
    return {.name = name, .input = input, .code = code, .offset = offset};
}

constexpr std::array errorCases{
    // Structure
    fails("empty", ""sv, ParseErrorCode::UnexpectedEnd, 0),
    fails("only whitespace", " \n\t\r"sv, ParseErrorCode::UnexpectedEnd, 4),
    fails("unclosed object", "{"sv, ParseErrorCode::UnexpectedEnd, 1),
    fails("unclosed array", "[1,"sv, ParseErrorCode::UnexpectedEnd, 3),
    fails("unclosed string", R"("abc)"sv, ParseErrorCode::UnexpectedEnd, 4),
    fails("key without value", R"({"a")"sv, ParseErrorCode::UnexpectedEnd, 4),
    fails("backslash at the end", "\"\\"sv, ParseErrorCode::UnexpectedEnd, 2),
    fails("cut literal", "tru"sv, ParseErrorCode::UnexpectedEnd, 3),
    fails("bare key", "{a:1}"sv, ParseErrorCode::UnexpectedCharacter, 1),
    fails("missing colon", R"({"a" 1})"sv, ParseErrorCode::UnexpectedCharacter, 5),
    fails("missing comma", "[1 2]"sv, ParseErrorCode::UnexpectedCharacter, 3),
    fails("single quotes", "'a'"sv, ParseErrorCode::UnexpectedCharacter, 0),
    fails("wrong literal", "trux"sv, ParseErrorCode::UnexpectedCharacter, 3),
    fails("capital literal", "True"sv, ParseErrorCode::UnexpectedCharacter, 0),
    fails("NaN", "NaN"sv, ParseErrorCode::UnexpectedCharacter, 0),
    fails("Infinity", "Infinity"sv, ParseErrorCode::UnexpectedCharacter, 0),
    fails("plus sign", "+1"sv, ParseErrorCode::UnexpectedCharacter, 0),
    fails("leading dot", ".5"sv, ParseErrorCode::UnexpectedCharacter, 0),
    fails("line comment", "// c\n{}"sv, ParseErrorCode::UnexpectedCharacter, 0),
    fails("block comment", "[1 /* c */]"sv, ParseErrorCode::UnexpectedCharacter, 3),
    fails("form feed as whitespace", "\f{}"sv, ParseErrorCode::UnexpectedCharacter, 0),
    fails("vertical tab as whitespace", "[\v1]"sv, ParseErrorCode::UnexpectedCharacter, 1),
    fails("no-break space as whitespace", "\xC2\xA0{}"sv, ParseErrorCode::UnexpectedCharacter, 0),
    fails("second value", "{} {}"sv, ParseErrorCode::TrailingContent, 3),
    fails("text after value", "1 x"sv, ParseErrorCode::TrailingContent, 2),
    fails("trailing comma in array", "[1,]"sv, ParseErrorCode::TrailingComma, 3),
    fails("trailing comma and space", "[1, ]"sv, ParseErrorCode::TrailingComma, 4),
    fails("trailing comma in object", R"({"a":1,})"sv, ParseErrorCode::TrailingComma, 7),
    fails("leading comma", "[,1]"sv, ParseErrorCode::UnexpectedCharacter, 1),
    // Byte order mark and UTF-8
    fails("byte order mark", "\xEF\xBB\xBF{}"sv, ParseErrorCode::ByteOrderMark, 0),
    fails("lone continuation byte", "\"\x80\""sv, ParseErrorCode::InvalidUtf8, 1),
    fails("byte 0xFF", "\"\xFF\""sv, ParseErrorCode::InvalidUtf8, 1),
    fails("byte 0xF5", "\"\xF5\x80\x80\x80\""sv, ParseErrorCode::InvalidUtf8, 1),
    fails("overlong two bytes", "\"\xC0\xAF\""sv, ParseErrorCode::InvalidUtf8, 1),
    fails("overlong C1", "\"\xC1\xBF\""sv, ParseErrorCode::InvalidUtf8, 1),
    fails("overlong three bytes", "\"\xE0\x80\xAF\""sv, ParseErrorCode::InvalidUtf8, 1),
    fails("overlong four bytes", "\"\xF0\x80\x80\xAF\""sv, ParseErrorCode::InvalidUtf8, 1),
    fails("encoded high surrogate", "\"\xED\xA0\x80\""sv, ParseErrorCode::InvalidUtf8, 1),
    fails("encoded low surrogate", "\"\xED\xBF\xBF\""sv, ParseErrorCode::InvalidUtf8, 1),
    fails("above U+10FFFF", "\"\xF4\x90\x80\x80\""sv, ParseErrorCode::InvalidUtf8, 1),
    fails("truncated inside string", "\"\xE2\x82\""sv, ParseErrorCode::InvalidUtf8, 1),
    fails("truncated at the end", "\"\xF0\x9F\x9A"sv, ParseErrorCode::InvalidUtf8, 1),
    fails("invalid outside a string", "[\xC3]"sv, ParseErrorCode::InvalidUtf8, 1),
    // Keys
    fails("duplicate key", R"({"a":1,"a":2})"sv, ParseErrorCode::DuplicateKey, 7),
    fails("duplicate key, same value", R"({"a":1,"a":1})"sv, ParseErrorCode::DuplicateKey, 7),
    fails("duplicate key three times", R"({"a":1,"b":2,"a":3,"a":4})"sv,
          ParseErrorCode::DuplicateKey, 13),
    fails("duplicate key nested", R"({"x":{"b":1,"b":2}})"sv, ParseErrorCode::DuplicateKey, 12),
    fails("duplicate key in array item", R"([{"k":1,"k":1}])"sv, ParseErrorCode::DuplicateKey, 8),
    fails("duplicate key, escaped", R"({"a":1,"\u0061":2})"sv, ParseErrorCode::DuplicateKey, 7),
    fails("duplicate key, escaped first", R"({"\u0061":1,"a":2})"sv, ParseErrorCode::DuplicateKey,
          12),
    fails("duplicate key, escaped slash", R"({"a/b":1,"a\/b":2})"sv, ParseErrorCode::DuplicateKey,
          9),
    fails("duplicate empty key", R"({"":1,"":2})"sv, ParseErrorCode::DuplicateKey, 6),
    fails("duplicate key, raw and escaped emoji", "{\"\xF0\x9F\x9A\x80\":1,\"\\uD83D\\uDE80\":2}"sv,
          ParseErrorCode::DuplicateKey, 10),
    // Strings
    fails("raw tab in string", "\"a\tb\""sv, ParseErrorCode::ControlCharacter, 2),
    fails("raw newline in string", "\"a\nb\""sv, ParseErrorCode::ControlCharacter, 2),
    fails("raw NUL in string", "\"\0\""sv, ParseErrorCode::ControlCharacter, 1),
    fails("raw 0x1F in key", "{\"\x1F\":1}"sv, ParseErrorCode::ControlCharacter, 2),
    fails("escaped NUL", R"("a\u0000")"sv, ParseErrorCode::NullCharacter, 2),
    fails("escaped NUL in key", R"({"\u0000":1})"sv, ParseErrorCode::NullCharacter, 2),
    fails("unknown escape", R"("\x41")"sv, ParseErrorCode::BadEscape, 1),
    // Not a raw string: moc misreads \' inside one and then skips the test class.
    // NOLINTNEXTLINE(modernize-raw-string-literal)
    fails("escaped single quote", "\"\\'\""sv, ParseErrorCode::BadEscape, 1),
    fails("capital U escape", R"("\U0041")"sv, ParseErrorCode::BadEscape, 1),
    fails("bad hex digit", R"("\u12G4")"sv, ParseErrorCode::BadEscape, 1),
    fails("short hex escape", R"("\u12")"sv, ParseErrorCode::BadEscape, 1),
    fails("lone high surrogate", R"("\uD800")"sv, ParseErrorCode::LoneSurrogate, 1),
    fails("high surrogate at the end", R"("\uD83D)"sv, ParseErrorCode::LoneSurrogate, 1),
    fails("lone low surrogate", R"("\uDC00")"sv, ParseErrorCode::LoneSurrogate, 1),
    fails("high surrogate then text", R"("\uD83Dx")"sv, ParseErrorCode::LoneSurrogate, 1),
    fails("high surrogate then letter", R"("\uD83D\u0041")"sv, ParseErrorCode::LoneSurrogate, 1),
    fails("two high surrogates", R"("\uD83D\uD83D")"sv, ParseErrorCode::LoneSurrogate, 1),
    fails("swapped surrogates", R"("\uDE80\uD83D")"sv, ParseErrorCode::LoneSurrogate, 1),
    fails("high surrogate then other escape", R"("\uD83D\n")"sv, ParseErrorCode::LoneSurrogate, 1),
    fails("high surrogate then bad hex", R"("\uD83D\uZZZZ")"sv, ParseErrorCode::BadEscape, 7),
    // Numbers
    fails("leading zero", "01"sv, ParseErrorCode::BadNumber, 0),
    fails("two zeros", "00"sv, ParseErrorCode::BadNumber, 0),
    fails("negative leading zero", "-01"sv, ParseErrorCode::BadNumber, 0),
    fails("minus alone", "-"sv, ParseErrorCode::BadNumber, 0),
    fails("minus then letter", "-a"sv, ParseErrorCode::BadNumber, 0),
    fails("dot without digits", "1."sv, ParseErrorCode::BadNumber, 0),
    fails("dot then exponent", "1.e5"sv, ParseErrorCode::BadNumber, 0),
    fails("exponent without digits", "1e"sv, ParseErrorCode::BadNumber, 0),
    fails("exponent sign without digits", "1e+"sv, ParseErrorCode::BadNumber, 0),
    fails("bad number in array", "[1, 2.]"sv, ParseErrorCode::BadNumber, 4),
    fails("hex number", "0x10"sv, ParseErrorCode::TrailingContent, 1),
    fails("overflow", "1e309"sv, ParseErrorCode::NumberOutOfRange, 0),
    fails("negative overflow", "-1e309"sv, ParseErrorCode::NumberOutOfRange, 0),
    fails("just above the largest double", "1.7976931348623159e308"sv,
          ParseErrorCode::NumberOutOfRange, 0),
    fails("long integer overflow",
          "1000000000000000000000000000000000000000000000000000000000000000000000000000000000"
          "0000000000000000000000000000000000000000000000000000000000000000000000000000000000"
          "0000000000000000000000000000000000000000000000000000000000000000000000000000000000"
          "0000000000000000000000000000000000000000000000000000000000000000000000000000"sv,
          ParseErrorCode::NumberOutOfRange, 0),
    fails("underflow to zero", "1e-400"sv, ParseErrorCode::NumberOutOfRange, 0),
    fails("subnormal", "4e-320"sv, ParseErrorCode::NumberOutOfRange, 0),
    fails("largest subnormal", "2.2250738585072009e-308"sv, ParseErrorCode::NumberOutOfRange, 0),
    fails("negative subnormal", "[-1e-310]"sv, ParseErrorCode::NumberOutOfRange, 1),
};

struct NumberCase
{
    const char *name;
    std::string_view input;
    Kind kind;
    std::optional<std::int64_t> integer;
    double number;
    bool whole;
};

constexpr NumberCase number(const char *name, std::string_view input, Kind kind,
                            std::optional<std::int64_t> integer, double value, bool whole)
{
    return {
        .name = name,
        .input = input,
        .kind = kind,
        .integer = integer,
        .number = value,
        .whole = whole,
    };
}

constexpr std::array numberCases{
    number("zero", "0"sv, Kind::Integer, 0, 0.0, true),
    number("minus zero", "-0"sv, Kind::Integer, 0, 0.0, true),
    number("minus zero double", "-0.0"sv, Kind::Number, 0, -0.0, true),
    number("2^53 - 1", "9007199254740991"sv, Kind::Integer, 9007199254740991, 9007199254740991.0,
           true),
    number("2^53", "9007199254740992"sv, Kind::Integer, 9007199254740992, 9007199254740992.0, true),
    number("int64 max", "9223372036854775807"sv, Kind::Integer, INT64_MAX, 9223372036854775807.0,
           true),
    number("int64 min", "-9223372036854775808"sv, Kind::Integer, INT64_MIN, -9223372036854775808.0,
           true),
    number("2^63", "9223372036854775808"sv, Kind::Number, std::nullopt, 9223372036854775808.0,
           true),
    // The double of -2^63 - 1 is -2^63, which fits std::int64_t, so integer() gives that.
    number("below int64 min", "-9223372036854775809"sv, Kind::Number, INT64_MIN,
           -9223372036854775808.0, true),
    number("1.0", "1.0"sv, Kind::Number, 1, 1.0, true),
    number("1.5", "1.5"sv, Kind::Number, std::nullopt, 1.5, false),
    number("exponent", "1E2"sv, Kind::Number, 100, 100.0, true),
    number("negative exponent", "25e-2"sv, Kind::Number, std::nullopt, 0.25, false),
    number("1e308", "1e308"sv, Kind::Number, std::nullopt, 1e308, true),
    number("largest double", "1.7976931348623157e308"sv, Kind::Number, std::nullopt,
           1.7976931348623157e308, true),
    number("minus zero with exponent", "-0.0e-0"sv, Kind::Number, 0, -0.0, true),
    number("smallest normal", "2.2250738585072014e-308"sv, Kind::Number, std::nullopt,
           2.2250738585072014e-308, false),
    number("zero with huge exponent", "0e-999"sv, Kind::Number, 0, 0.0, true),
    number("zero with digits", "0.000"sv, Kind::Number, 0, 0.0, true),
};

struct StringCase
{
    const char *name;
    std::string_view input;
    std::string_view expected;
};

constexpr StringCase unescapes(const char *name, std::string_view input, std::string_view expected)
{
    return {.name = name, .input = input, .expected = expected};
}

constexpr std::array stringCases{
    unescapes("empty", R"("")"sv, ""sv),
    unescapes("plain", R"("hello")"sv, "hello"sv),
    unescapes("short escapes", R"("\"\\\/\b\f\n\r\t")"sv, "\"\\/\b\f\n\r\t"sv),
    unescapes("unicode escape", R"("\u00e9\u00C9")"sv, "\xC3\xA9\xC3\x89"sv),
    unescapes("escaped control", R"("\u0001\u001f")"sv, "\x01\x1F"sv),
    unescapes("three-byte escape", R"("\u20AC")"sv, "\xE2\x82\xAC"sv),
    unescapes("last BMP escape", R"("\uFFFF")"sv, "\xEF\xBF\xBF"sv),
    unescapes("surrogate pair", R"("\uD83D\uDE80")"sv, "\xF0\x9F\x9A\x80"sv),
    unescapes("highest surrogate pair", R"("\uDBFF\uDFFF")"sv, "\xF4\x8F\xBF\xBF"sv),
    unescapes("raw UTF-8", "\"Programa\xC3\xA7\xC3\xA3o \xF0\x9F\x9A\x80\""sv,
              "Programa\xC3\xA7\xC3\xA3o \xF0\x9F\x9A\x80"sv),
    unescapes("raw U+10FFFF", "\"\xF4\x8F\xBF\xBF\""sv, "\xF4\x8F\xBF\xBF"sv),
    // The smallest and largest sequences each UTF-8 rule accepts.
    unescapes("UTF-8 C2 80", "\"\xC2\x80\""sv, "\xC2\x80"sv),
    unescapes("UTF-8 E0 A0 80", "\"\xE0\xA0\x80\""sv, "\xE0\xA0\x80"sv),
    unescapes("UTF-8 ED 9F BF", "\"\xED\x9F\xBF\""sv, "\xED\x9F\xBF"sv),
    unescapes("UTF-8 EF BF BF", "\"\xEF\xBF\xBF\""sv, "\xEF\xBF\xBF"sv),
    unescapes("UTF-8 F0 90 80 80", "\"\xF0\x90\x80\x80\""sv, "\xF0\x90\x80\x80"sv),
    unescapes("UTF-8 F4 8F BF BF", "\"\xF4\x8F\xBF\xBF\""sv, "\xF4\x8F\xBF\xBF"sv),
    unescapes("DEL is not a control byte here", "\"\x7F\""sv, "\x7F"sv),
};

struct EqualityCase
{
    const char *name;
    std::string_view lhs;
    std::string_view rhs;
    bool equal;
};

constexpr EqualityCase compares(const char *name, std::string_view lhs, std::string_view rhs,
                                bool equal)
{
    return {.name = name, .lhs = lhs, .rhs = rhs, .equal = equal};
}

constexpr std::array equalityCases{
    compares("null", "null"sv, "null"sv, true),
    compares("booleans", "true"sv, "true"sv, true),
    compares("different booleans", "true"sv, "false"sv, false),
    compares("1 and 1.0", "1"sv, "1.0"sv, true),
    compares("1.0 and 1", "1.0"sv, "1"sv, true),
    compares("1 and 1e0", "1"sv, "1e0"sv, true),
    compares("0 and -0", "0"sv, "-0"sv, true),
    compares("0 and -0.0", "0"sv, "-0.0"sv, true),
    compares("0 and -0.0e-0", "0"sv, "-0.0e-0"sv, true),
    compares("1 and 1.5", "1"sv, "1.5"sv, false),
    compares("2^63 - 1 and 2^63", "9223372036854775807"sv, "9223372036854775808"sv, false),
    compares("int64 min and its double", "-9223372036854775808"sv, "-9.223372036854775808e18"sv,
             true),
    compares("2^53 + 1 and its double", "9007199254740993"sv, "9007199254740993.0"sv, false),
    compares("number and string", "1"sv, R"("1")"sv, false),
    compares("null and false", "null"sv, "false"sv, false),
    compares("strings", R"("a")"sv, R"("\u0061")"sv, true),
    compares("different strings", R"("a")"sv, R"("A")"sv, false),
    compares("arrays", "[1,[2]]"sv, "[1.0,[2e0]]"sv, true),
    compares("array order matters", "[1,2]"sv, "[2,1]"sv, false),
    compares("array length", "[1]"sv, "[1,1]"sv, false),
    compares("objects in any order", R"({"a":1,"b":{"c":2,"d":3}})"sv,
             R"({"b":{"d":3,"c":2.0},"a":1})"sv, true),
    compares("object with extra key", R"({"a":1})"sv, R"({"a":1,"b":2})"sv, false),
    compares("object with other key", R"({"a":1})"sv, R"({"b":1})"sv, false),
    compares("object with other value", R"({"a":1})"sv, R"({"a":2})"sv, false),
    compares("empty object and array", "{}"sv, "[]"sv, false),
};

std::string nestedArrays(std::size_t depth)
{
    return std::string(depth, '[') + std::string(depth, ']');
}

std::string nestedObjects(std::size_t depth)
{
    std::string text;
    for (std::size_t i = 1; i < depth; ++i) {
        text += R"({"a":)";
    }
    text += "{}";
    text += std::string(depth - 1, '}');
    return text;
}

QByteArray readTestData(const char *relativePath)
{
    const std::filesystem::path path =
        std::filesystem::path(HYPRCONFIG_TEST_DATA_DIR) / relativePath;
    const auto content = json::readFile(path, json::schemaFileLimits.maxBytes);
    if (const auto *text = std::get_if<std::string>(&content)) {
        return bytes(*text);
    }
    return {};
}

bool writeFile(const QString &path, const QByteArray &content)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
}

std::filesystem::path toPath(const QString &path)
{
    return {QFile::encodeName(path).toStdString()};
}

class TestJson : public QObject
{
    Q_OBJECT

  private slots:
    void errors_data();
    void errors();
    void errorLineAndColumn();
    void sizeLimit();
    void depthLimit_data();
    void depthLimit();
    void depthCeiling();
    void literals();
    void numbers_data();
    void numbers();
    void strings_data();
    void strings();
    void memberOrderIsKept();
    void accessorsOfOtherKinds();
    void madeValues();
    void equality_data();
    void equality();
    void largeObject();
    void exampleSchemaAndTranslation();
    void randomMutations();
    void readRegularFile();
    void readTooLargeFile();
    void readDirectory();
    void readFifo();
    void readMissingFile();
};

void TestJson::errors_data()
{
    QTest::addColumn<QByteArray>("input");
    QTest::addColumn<int>("code");
    QTest::addColumn<qulonglong>("offset");
    for (const ErrorCase &errorCase : errorCases) {
        QTest::newRow(errorCase.name) << bytes(errorCase.input) << static_cast<int>(errorCase.code)
                                      << static_cast<qulonglong>(errorCase.offset);
    }
}

void TestJson::errors()
{
    QFETCH(const QByteArray, input);
    QFETCH(const int, code);
    QFETCH(const qulonglong, offset);

    json::ParseError error{};
    QVERIFY(parseFails(error, view(input)));
    QCOMPARE(codeName(error.code), codeName(static_cast<ParseErrorCode>(code)));
    QCOMPARE(static_cast<qulonglong>(error.offset), offset);
}

void TestJson::errorLineAndColumn()
{
    json::ParseError error{};
    QVERIFY(parseFails(error, "{\n  \"a\": 1,\n  \"b\": x\n}"sv));
    QCOMPARE(codeName(error.code), codeName(ParseErrorCode::UnexpectedCharacter));
    QCOMPARE(error.line, std::size_t{3});
    QCOMPARE(error.column, std::size_t{8});

    json::ParseError first{};
    QVERIFY(parseFails(first, "x"sv));
    QCOMPARE(first.line, std::size_t{1});
    QCOMPARE(first.column, std::size_t{1});
}

void TestJson::sizeLimit()
{
    const std::size_t maxBytes = json::schemaFileLimits.maxBytes;
    const std::string exactly = '"' + std::string(maxBytes - 2, 'a') + '"';
    QCOMPARE(exactly.size(), maxBytes);
    json::Value value;
    QVERIFY(parseValid(value, exactly));
    QCOMPARE(value.string().size(), maxBytes - 2);

    // One byte more fails before anything is read, even if the extra byte is just whitespace.
    json::ParseError tooLarge{};
    QVERIFY(parseFails(tooLarge, exactly + ' '));
    QCOMPARE(codeName(tooLarge.code), codeName(ParseErrorCode::TooLarge));
    QCOMPARE(tooLarge.offset, maxBytes);

    // The size is checked first: a too large file with a BOM and bad UTF-8 is still TooLarge.
    const json::Limits tiny{.maxBytes = 4, .maxDepth = 32};
    json::ParseError first{};
    QVERIFY(parseFails(first, "\xEF\xBB\xBF\xFF\xFF"sv, tiny));
    QCOMPARE(codeName(first.code), codeName(ParseErrorCode::TooLarge));
    json::Value small;
    QVERIFY(parseValid(small, "1234"sv, tiny));

    json::ParseError translation{};
    QVERIFY(parseFails(translation, std::string(json::translationFileLimits.maxBytes + 1, ' '),
                       json::translationFileLimits));
    QCOMPARE(codeName(translation.code), codeName(ParseErrorCode::TooLarge));
}

void TestJson::depthLimit_data()
{
    QTest::addColumn<bool>("objects");
    QTest::newRow("arrays") << false;
    QTest::newRow("objects") << true;
}

void TestJson::depthLimit()
{
    QFETCH(const bool, objects);
    const std::size_t maxDepth = json::schemaFileLimits.maxDepth;
    QCOMPARE(maxDepth, std::size_t{32});

    const std::string deepest = objects ? nestedObjects(maxDepth) : nestedArrays(maxDepth);
    json::Value deepestValue;
    QVERIFY(parseValid(deepestValue, deepest));

    const std::string tooDeep = objects ? nestedObjects(maxDepth + 1) : nestedArrays(maxDepth + 1);
    json::ParseError error{};
    QVERIFY(parseFails(error, tooDeep));
    QCOMPARE(codeName(error.code), codeName(ParseErrorCode::TooDeep));
    // The error points at the bracket that would open level 33.
    const std::size_t bracket = objects ? maxDepth * 5 : maxDepth;
    QCOMPARE(error.offset, bracket);

    // Far deeper input stops at the same place, without recursing further.
    const std::string huge = objects ? nestedObjects(100000) : nestedArrays(100000);
    json::ParseError hugeError{};
    QVERIFY(
        parseFails(hugeError, huge, json::Limits{.maxBytes = huge.size(), .maxDepth = maxDepth}));
    QCOMPARE(codeName(hugeError.code), codeName(ParseErrorCode::TooDeep));
    QCOMPARE(hugeError.offset, bracket);
}

void TestJson::depthCeiling()
{
    // A caller's maxDepth above the ceiling counts as the ceiling.
    const json::Limits unlimited{
        .maxBytes = std::size_t{16} * 1024 * 1024,
        .maxDepth = std::numeric_limits<std::size_t>::max(),
    };
    json::Value deepest;
    QVERIFY(parseValid(deepest, nestedArrays(json::maxDepthCeiling), unlimited));
    QVERIFY(parseValid(deepest, nestedObjects(json::maxDepthCeiling), unlimited));

    json::ParseError arrays{};
    QVERIFY(parseFails(arrays, nestedArrays(json::maxDepthCeiling + 1), unlimited));
    QCOMPARE(codeName(arrays.code), codeName(ParseErrorCode::TooDeep));
    QCOMPARE(arrays.offset, json::maxDepthCeiling);

    json::ParseError objects{};
    QVERIFY(parseFails(objects, nestedObjects(100000), unlimited));
    QCOMPARE(codeName(objects.code), codeName(ParseErrorCode::TooDeep));
    QCOMPARE(objects.offset, json::maxDepthCeiling * 5);
}

void TestJson::literals()
{
    json::Value value;
    QVERIFY(parseValid(value, " \t\r\n[true, false, null, {}, [], \"\"] \n"sv));
    QCOMPARE(value.kind(), Kind::Array);
    const auto items = value.items();
    QCOMPARE(items.size(), std::size_t{6});
    QCOMPARE(items[0].kind(), Kind::Boolean);
    QCOMPARE(items[0].boolean(), true);
    QCOMPARE(items[1].kind(), Kind::Boolean);
    QCOMPARE(items[1].boolean(), false);
    QCOMPARE(items[2].kind(), Kind::Null);
    QCOMPARE(items[3].kind(), Kind::Object);
    QVERIFY(items[3].members().empty());
    QCOMPARE(items[4].kind(), Kind::Array);
    QVERIFY(items[4].items().empty());
    QCOMPARE(items[5].kind(), Kind::String);
    QVERIFY(items[5].string().empty());
}

void TestJson::numbers_data()
{
    QTest::addColumn<QByteArray>("input");
    QTest::addColumn<int>("index");
    for (std::size_t i = 0; i < numberCases.size(); ++i) {
        QTest::newRow(numberCases[i].name) << bytes(numberCases[i].input) << static_cast<int>(i);
    }
}

void TestJson::numbers()
{
    QFETCH(const QByteArray, input);
    QFETCH(const int, index);
    const NumberCase &expected = numberCases.at(static_cast<std::size_t>(index));

    json::Value value;
    QVERIFY(parseValid(value, view(input)));
    QCOMPARE(static_cast<int>(value.kind()), static_cast<int>(expected.kind));
    QCOMPARE(value.integer(), expected.integer);
    QCOMPARE(value.number(), expected.number);
    QCOMPARE(value.isWholeNumber(), expected.whole);
}

void TestJson::strings_data()
{
    QTest::addColumn<QByteArray>("input");
    QTest::addColumn<QByteArray>("expected");
    for (const StringCase &stringCase : stringCases) {
        QTest::newRow(stringCase.name) << bytes(stringCase.input) << bytes(stringCase.expected);
    }
}

void TestJson::strings()
{
    QFETCH(const QByteArray, input);
    QFETCH(const QByteArray, expected);

    json::Value value;
    QVERIFY(parseValid(value, view(input)));
    QCOMPARE(value.kind(), Kind::String);
    QCOMPARE(bytes(value.string()), expected);

    // The same text as a key.
    const QByteArray object = "{" + input + ":true}";
    json::Value keyed;
    QVERIFY(parseValid(keyed, view(object)));
    QCOMPARE(keyed.members().size(), std::size_t{1});
    QCOMPARE(bytes(keyed.members()[0].key), expected);
    const json::Value *found = keyed.find(view(expected));
    QVERIFY(found != nullptr);
    QCOMPARE(found->boolean(), true);
}

void TestJson::memberOrderIsKept()
{
    json::Value value;
    QVERIFY(
        parseValid(value, R"({"zeta":1,"alpha":2,"mid":{"y":true,"b":false},"beta":[3,1,2]})"sv));
    const auto members = value.members();
    QCOMPARE(members.size(), std::size_t{4});
    QCOMPARE(members[0].key, "zeta"sv);
    QCOMPARE(members[1].key, "alpha"sv);
    QCOMPARE(members[2].key, "mid"sv);
    QCOMPARE(members[3].key, "beta"sv);
    QCOMPARE(members[2].value.members()[0].key, "y"sv);
    QCOMPARE(members[2].value.members()[1].key, "b"sv);
    QCOMPARE(members[3].value.items()[0].integer(), std::optional<std::int64_t>{3});
    QCOMPARE(members[3].value.items()[2].integer(), std::optional<std::int64_t>{2});

    QCOMPARE(value.find("alpha")->integer(), std::optional<std::int64_t>{2});
    QCOMPARE(value.find("zeta")->integer(), std::optional<std::int64_t>{1});
    QVERIFY(value.find("mid")->find("b") != nullptr);
    QVERIFY(value.find("gamma") == nullptr);
    QVERIFY(value.find("") == nullptr);
    QVERIFY(value.find("y") == nullptr); // only direct members
}

void TestJson::accessorsOfOtherKinds()
{
    json::Value value;
    QVERIFY(parseValid(value, R"("text")"sv));
    QCOMPARE(value.boolean(), false);
    QCOMPARE(value.integer(), std::nullopt);
    QCOMPARE(value.number(), 0.0);
    QCOMPARE(value.isWholeNumber(), false);
    QVERIFY(value.items().empty());
    QVERIFY(value.members().empty());
    QVERIFY(value.find("text") == nullptr);

    const json::Value null;
    QCOMPARE(null.kind(), Kind::Null);
    QVERIFY(null.string().empty());

    // clone() makes a deep, equal copy with the same member order and key lookup.
    json::Value object;
    QVERIFY(parseValid(object, R"({"z":null,"a":[1,2.5,true,{"b":"c"}]})"sv));
    json::Value copy = object.clone();
    QVERIFY(copy == object);
    QCOMPARE(copy.members()[0].key, "z"sv);
    QCOMPARE(copy.find("a")->items()[3].find("b")->string(), "c"sv);
    const json::Value moved = std::move(copy);
    QVERIFY(moved == object);
    QCOMPARE(moved.find("a")->items()[1].number(), 2.5);
}

// Values made in the app are the same as those read from a file.
void TestJson::madeValues()
{
    std::vector<json::Value> items;
    items.push_back(json::Value::fromBoolean(true));
    items.push_back(json::Value::fromInteger(-3));
    items.push_back(json::Value::fromNumber(0.5));
    items.push_back(json::Value::fromString("a"));
    items.emplace_back();
    std::vector<json::Member> members;
    members.push_back({.key = "z", .value = json::Value::fromItems(std::move(items))});
    members.push_back({.key = "b", .value = json::Value::fromInteger(1)});
    members.push_back({.key = "m", .value = json::Value::fromItems({})});
    const auto object = json::Value::fromMembers(std::move(members));
    if (!object) {
        QFAIL("the keys all differ");
    }
    const json::Value &made = *object;

    json::Value read;
    QVERIFY(parseValid(read, R"({"z":[true,-3,0.5,"a",null],"b":1,"m":[]})"sv));
    QVERIFY(made == read);
    QVERIFY(made.clone() == read);

    // The members stay in the order given, and each one is found by its key.
    QCOMPARE(made.members().size(), std::size_t{3});
    QCOMPARE(made.members()[0].key, "z"sv);
    QCOMPARE(made.members()[2].key, "m"sv);
    for (const json::Member &member : made.members()) {
        QCOMPARE(made.find(member.key), &member.value);
    }
    QVERIFY(made.find("a") == nullptr);

    std::vector<json::Member> repeated;
    for (const char *key : {"a", "b", "a"}) {
        repeated.push_back({.key = key, .value = {}});
    }
    QVERIFY(!json::Value::fromMembers(std::move(repeated)).has_value());
    QVERIFY(json::Value::fromMembers({}).has_value());
}

void TestJson::equality_data()
{
    QTest::addColumn<QByteArray>("lhs");
    QTest::addColumn<QByteArray>("rhs");
    QTest::addColumn<bool>("equal");
    for (const EqualityCase &equalityCase : equalityCases) {
        QTest::newRow(equalityCase.name)
            << bytes(equalityCase.lhs) << bytes(equalityCase.rhs) << equalityCase.equal;
    }
}

void TestJson::equality()
{
    QFETCH(const QByteArray, lhs);
    QFETCH(const QByteArray, rhs);
    QFETCH(const bool, equal);

    json::Value left;
    json::Value right;
    QVERIFY(parseValid(left, view(lhs)));
    QVERIFY(parseValid(right, view(rhs)));
    QCOMPARE(left == right, equal);
    QCOMPARE(right == left, equal);
    QVERIFY(left == left);
}

void TestJson::largeObject()
{
    constexpr std::size_t keyCount = 250000;
    std::string text = "{";
    for (std::size_t i = 0; i < keyCount; ++i) {
        // Keys in reverse order, so sorting has work to do.
        text += "\"key" + std::to_string(keyCount - i) + "\":" + std::to_string(i) + ",";
    }
    text.back() = '}';
    const json::Limits limits{.maxBytes = text.size(), .maxDepth = 32};

    QElapsedTimer timer;
    timer.start();
    const auto result = json::parse(text, limits);
    const qint64 elapsed = timer.elapsed();
    QVERIFY2(elapsed < 5000, qPrintable(QStringLiteral("took %1 ms").arg(elapsed)));
    const auto *value = std::get_if<json::Value>(&result);
    QVERIFY(value != nullptr);
    QCOMPARE(value->members().size(), keyCount);
    QCOMPARE(value->members()[0].key, "key250000"sv);
    QCOMPARE(value->find("key1")->integer(), std::optional<std::int64_t>{keyCount - 1});

    // One duplicate at the very end is still found, at its own offset.
    std::string duplicated = text;
    duplicated.back() = ',';
    const std::size_t duplicateOffset = duplicated.size();
    duplicated += R"("key1":0})";
    timer.restart();
    json::ParseError error{};
    const bool failed =
        parseFails(error, duplicated, json::Limits{.maxBytes = duplicated.size(), .maxDepth = 32});
    QVERIFY(timer.elapsed() < 5000);
    QVERIFY(failed);
    QCOMPARE(codeName(error.code), codeName(ParseErrorCode::DuplicateKey));
    QCOMPARE(error.offset, duplicateOffset);
}

void TestJson::exampleSchemaAndTranslation()
{
    const QByteArray schema = readTestData("schemas/example_shell/1.0.json");
    QVERIFY2(!schema.isEmpty(), HYPRCONFIG_TEST_DATA_DIR);
    json::Value schemaValue;
    QVERIFY(parseValid(schemaValue, view(schema)));
    QCOMPARE(schemaValue.kind(), Kind::Object);
    QCOMPARE(schemaValue.members()[0].key, "hyprconfigSchema"sv);
    QCOMPARE(schemaValue.find("hyprconfigSchema")->integer(), std::optional<std::int64_t>{1});
    QCOMPARE(schemaValue.find("target")->string(), "example_shell"sv);

    const QByteArray translation = readTestData("schemas/example_shell/i18n/pt_BR.json");
    QVERIFY(!translation.isEmpty());
    json::Value translationValue;
    QVERIFY(parseValid(translationValue, view(translation), json::translationFileLimits));
    QCOMPARE(translationValue.kind(), Kind::Object);
}

void TestJson::randomMutations()
{
    const QByteArray schema = readTestData("schemas/example_shell/1.0.json");
    QVERIFY(!schema.isEmpty());

    constexpr unsigned int seed = 20261218; // fixed, so a failure can be reproduced
    // NOLINTNEXTLINE(bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp)
    std::mt19937 random(seed);
    std::uniform_int_distribution<int> anyByte(0, 255);
    std::uniform_int_distribution<int> mutationCount(1, 8);
    std::uniform_int_distribution<int> mutationKind(0, 2);
    // Bytes that change the structure, so mutations reach deeper than the first error.
    constexpr std::string_view structural = R"({}[]",:\u0 -1e.tfn)";

    int valid = 0;
    for (int run = 0; run < 2000; ++run) {
        std::string text(schema.constData(), static_cast<std::size_t>(schema.size()));
        const int mutations = mutationCount(random);
        for (int i = 0; i < mutations && !text.empty(); ++i) {
            std::uniform_int_distribution<std::size_t> position(0, text.size() - 1);
            const std::size_t at = position(random);
            const char byte =
                (anyByte(random) % 2 == 0)
                    ? static_cast<char>(anyByte(random))
                    : structural[static_cast<std::size_t>(anyByte(random)) % structural.size()];
            switch (mutationKind(random)) {
            case 0:
                text[at] =
                    static_cast<char>(static_cast<unsigned char>(text[at]) ^
                                      (1U << static_cast<unsigned int>(anyByte(random) % 8)));
                break;
            case 1:
                text.insert(at, 1, byte);
                break;
            default:
                text.erase(at, 1);
                break;
            }
        }
        const auto result = json::parse(text, json::schemaFileLimits);
        if (const auto *error = std::get_if<json::ParseError>(&result)) {
            QVERIFY(error->offset <= text.size());
            QVERIFY(error->line >= 1);
            QVERIFY(error->column >= 1);
        } else {
            QVERIFY(std::holds_alternative<json::Value>(result));
            ++valid;
        }
    }
    qDebug("%d of 2000 mutated files were still valid JSON", valid);
}

void TestJson::readRegularFile()
{
    const QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("file.json"));
    const QByteArray content = "{\"a\": \"Programa\xC3\xA7\xC3\xA3o\"}\n";
    QVERIFY(writeFile(path, content));

    const auto result = json::readFile(toPath(path), static_cast<std::size_t>(content.size()));
    const auto *text = std::get_if<std::string>(&result);
    QVERIFY(text != nullptr);
    QCOMPARE(bytes(*text), content);

    const QString empty = dir.filePath(QStringLiteral("empty.json"));
    QVERIFY(writeFile(empty, {}));
    const auto emptyResult = json::readFile(toPath(empty), 0);
    QVERIFY(std::holds_alternative<std::string>(emptyResult));
    QVERIFY(std::get<std::string>(emptyResult).empty());

    // A symbolic link to a regular file is followed.
    const QString link = dir.filePath(QStringLiteral("link.json"));
    QVERIFY(QFile::link(path, link));
    const auto linked = json::readFile(toPath(link), 1024);
    QVERIFY(std::holds_alternative<std::string>(linked));
    QCOMPARE(bytes(std::get<std::string>(linked)), content);
}

void TestJson::readTooLargeFile()
{
    const QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("large.json"));
    const QByteArray content(4097, 'x');
    QVERIFY(writeFile(path, content));

    const auto exact = json::readFile(toPath(path), 4097);
    QVERIFY(std::holds_alternative<std::string>(exact));
    QCOMPARE(std::get<std::string>(exact).size(), std::size_t{4097});

    const auto tooLarge = json::readFile(toPath(path), 4096);
    const auto *error = std::get_if<json::ReadError>(&tooLarge);
    QVERIFY(error != nullptr);
    QCOMPARE(static_cast<int>(error->code), static_cast<int>(json::ReadErrorCode::TooLarge));
}

void TestJson::readDirectory()
{
    const QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto result = json::readFile(toPath(dir.path()), 1024);
    const auto *error = std::get_if<json::ReadError>(&result);
    QVERIFY(error != nullptr);
    QCOMPARE(static_cast<int>(error->code), static_cast<int>(json::ReadErrorCode::NotRegularFile));
}

void TestJson::readFifo()
{
    const QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("fifo"));
    if (::mkfifo(QFile::encodeName(path).constData(), 0600) != 0) {
        QSKIP("mkfifo is not available here");
    }
    // Opening a FIFO with no writer would block; readFile must refuse it without opening.
    const auto result = json::readFile(toPath(path), 1024);
    const auto *error = std::get_if<json::ReadError>(&result);
    QVERIFY(error != nullptr);
    QCOMPARE(static_cast<int>(error->code), static_cast<int>(json::ReadErrorCode::NotRegularFile));
}

void TestJson::readMissingFile()
{
    const QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto result = json::readFile(toPath(dir.filePath(QStringLiteral("missing.json"))), 1024);
    const auto *error = std::get_if<json::ReadError>(&result);
    QVERIFY(error != nullptr);
    QCOMPARE(static_cast<int>(error->code), static_cast<int>(json::ReadErrorCode::NotFound));

    const QString dangling = dir.filePath(QStringLiteral("dangling.json"));
    QVERIFY(QFile::link(dir.filePath(QStringLiteral("nothing")), dangling));
    const auto danglingResult = json::readFile(toPath(dangling), 1024);
    QVERIFY(std::holds_alternative<json::ReadError>(danglingResult));
    QCOMPARE(static_cast<int>(std::get<json::ReadError>(danglingResult).code),
             static_cast<int>(json::ReadErrorCode::NotFound));
}

} // namespace

QTEST_GUILESS_MAIN(TestJson)

#include "tst_json.moc"

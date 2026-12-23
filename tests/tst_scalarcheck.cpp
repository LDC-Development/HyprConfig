// Tests for the scalar value checks (core/scalarcheck.h).
//
// Each check gets the examples of the schema contract, the edges of every limit and hostile
// input. The UTF-8 decoder is compared with two other implementations of the same rule, Qt's
// QUtf8StringView::isValidUtf8() and the strict JSON reader (core/json.h), on every string of one
// and two bytes and on every lead byte with the second bytes that matter. The JSON reader follows
// the same table design as the decoder, so Qt's validator is the independent one.

#include "core/json.h"
#include "core/scalarcheck.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <QByteArray>
#include <QTest>
#include <QUtf8StringView>
#include <string>
#include <string_view>
#include <variant>

using namespace hyprconfig::core;
using namespace hyprconfig::core::schema;
using namespace std::string_view_literals;

namespace {

QByteArray show(std::string_view text)
{
    return QByteArray(text.data(), static_cast<qsizetype>(text.size())).toPercentEncoding();
}

// Parses a JSON text that the test knows is valid.
json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, json::schemaFileLimits);
    if (auto *value = std::get_if<json::Value>(&result)) {
        return std::move(*value);
    }
    qFatal("bad JSON in test: %s", show(text).constData());
}

// What the strict JSON reader says about `bytes` as the content of a string. Only for bytes
// that a JSON string may hold raw: no byte below 0x20, no `"` and no `\`.
bool jsonReaderAcceptsUtf8(std::string_view bytes)
{
    std::string text = "\"";
    text += bytes;
    text += '"';
    return std::holds_alternative<json::Value>(json::parse(text, json::schemaFileLimits));
}

bool rawInJsonString(std::string_view bytes)
{
    return std::ranges::all_of(bytes, [](char c) {
        return static_cast<unsigned char>(c) >= 0x20 && c != '"' && c != '\\';
    });
}

class TestScalarCheck : public QObject
{
    Q_OBJECT

  private slots:
    void formatNames();
    void codePoints();
    void utf8AgreesWithJsonReader();
    void colors();
    void monitorNames();
    void identifiers();
    void hyprlandOptions();
    void freeFormats();
    void stringCharacters();
    void stringLengths();
    void stringFormat();
    void numberTypes();
    void integerRange();
    void numberBounds();
    void enumMembers();
    void caseFolding();
};

void TestScalarCheck::formatNames()
{
    const auto names = std::to_array<std::string_view>({
        "color",
        "path",
        "font-family",
        "icon-name",
        "monitor",
        "workspace",
        "identifier",
        "hyprland-option",
        "regex",
    });
    for (const std::string_view name : names) {
        const std::optional<Format> format = parseFormat(name);
        if (!format) {
            QFAIL(show(name).constData());
        }
        QCOMPARE(formatName(*format), name);
    }
    for (const std::string_view name : {
             ""sv,
             "Color"sv,
             "color "sv,
             "uri"sv,
             "date-time"sv,
             "email"sv,
             "fontfamily"sv,
             "color\0"sv,
         }) {
        QVERIFY2(!parseFormat(name), show(name).constData());
    }
}

void TestScalarCheck::codePoints()
{
    QCOMPARE(codePointCount(""), std::optional<std::size_t>(0));
    QCOMPARE(codePointCount("abc"), std::optional<std::size_t>(3));
    QCOMPARE(codePointCount("a\0b"sv), std::optional<std::size_t>(3));
    QCOMPARE(codePointCount("\xc3\xa9"), std::optional<std::size_t>(1));         // é
    QCOMPARE(codePointCount("\xe2\x82\xac"), std::optional<std::size_t>(1));     // €
    QCOMPARE(codePointCount("\xf0\x9f\x98\x80"), std::optional<std::size_t>(1)); // 😀
    QCOMPARE(codePointCount("\xef\xbf\xbf"), std::optional<std::size_t>(1));     // U+FFFF
    QCOMPARE(codePointCount("\xf4\x8f\xbf\xbf"), std::optional<std::size_t>(1)); // U+10FFFF

    for (const std::string_view bad : {
             "\x80"sv,             // continuation byte alone
             "\xc0\x80"sv,         // overlong NUL
             "\xc1\xbf"sv,         // overlong
             "\xe0\x80\x80"sv,     // overlong
             "\xe0\x9f\xbf"sv,     // overlong
             "\xed\xa0\x80"sv,     // surrogate U+D800
             "\xed\xbf\xbf"sv,     // surrogate U+DFFF
             "\xf0\x80\x80\x80"sv, // overlong
             "\xf0\x8f\xbf\xbf"sv, // overlong
             "\xf4\x90\x80\x80"sv, // above U+10FFFF
             "\xf5\x80\x80\x80"sv,
             "\xff"sv,
             "\xc3"sv,         // cut
             "\xe2\x82"sv,     // cut
             "\xf0\x9f\x98"sv, // cut
             "a\xc3"sv,        // cut at the end
             "\xc3\x28"sv,     // bad continuation
         }) {
        QVERIFY2(!codePointCount(bad), show(bad).constData());
    }
}

void TestScalarCheck::utf8AgreesWithJsonReader()
{
    const auto check = [](const std::string &bytes) {
        const bool valid = codePointCount(bytes).has_value();
        QVERIFY2(valid == QUtf8StringView(bytes).isValidUtf8(), show(bytes).constData());
        if (rawInJsonString(bytes)) {
            QVERIFY2(valid == jsonReaderAcceptsUtf8(bytes), show(bytes).constData());
        }
    };
    for (int a = 0; a < 256; ++a) {
        check(std::string(1, static_cast<char>(a)));
        for (int b = 0; b < 256; ++b) {
            check(std::string{static_cast<char>(a), static_cast<char>(b)});
        }
    }
    // Every lead byte of a longer sequence, with every second byte and the edges of the rest.
    const auto edges = std::to_array<int>({
        0x7F,
        0x80,
        0xBF,
        0xC0,
    });
    for (int lead = 0xE0; lead <= 0xFF; ++lead) {
        for (int second = 0x20; second < 256; ++second) {
            for (const int third : edges) {
                const std::string three{
                    static_cast<char>(lead),
                    static_cast<char>(second),
                    static_cast<char>(third),
                };
                check(three);
                for (const int fourth : edges) {
                    check(three + static_cast<char>(fourth));
                }
            }
        }
    }
}

void TestScalarCheck::colors()
{
    for (const std::string_view good :
         {"#000000"sv, "#ffffff"sv, "#FFFFFF"sv, "#aBcDeF"sv, "#12345678"sv, "#abcdef00"sv}) {
        QVERIFY2(isColor(good, true), show(good).constData());
    }
    for (const std::string_view bad : {
             ""sv,
             "#"sv,
             "#12345"sv,
             "#1234567"sv,
             "#123456789"sv,
             "123456"sv,
             "1234567"sv,
             "#12345g"sv,
             "##12345"sv,
             " #123456"sv,
             "#123456 "sv,
             "#12 456"sv,
             "rgba(12345678)"sv,
             "#123456\0"sv,
             "#\xd9\xa1\x32\x33\x34\x35"sv,
         }) {
        QVERIFY2(!isColor(bad, true), show(bad).constData());
        QVERIFY2(!isColor(bad, false), show(bad).constData());
    }
    // Without alpha, only an opaque form is valid.
    QVERIFY(isColor("#123456", false));
    QVERIFY(isColor("#123456FF", false));
    QVERIFY(isColor("#123456ff", false));
    QVERIFY(isColor("#123456fF", false));
    QVERIFY(!isColor("#123456FE", false));
    QVERIFY(!isColor("#12345600", false));
    QVERIFY(!isColor("#123456F", false));
}

void TestScalarCheck::monitorNames()
{
    for (const std::string_view good :
         {"DP-1"sv, "HDMI-A-1"sv, "eDP-1"sv, "a"sv, "a.b"sv, "..."sv, "_"sv, "-"sv, "1"sv}) {
        QVERIFY2(isMonitorName(good), show(good).constData());
    }
    for (const std::string_view bad : {
             ""sv,
             "."sv,
             ".."sv,
             "DP 1"sv,
             "DP/1"sv,
             "../x"sv,
             "desc:Dell Inc. U2720Q"sv,
             "DP:1"sv,
             "DP-1\0"sv,
             "\xc3\xa9"sv,
             "DP\\1"sv,
         }) {
        QVERIFY2(!isMonitorName(bad), show(bad).constData());
    }
    const std::string longest(kMaxMonitorNameLength, 'a');
    QVERIFY(isMonitorName(longest));
    QVERIFY(!isMonitorName(longest + "a"));

    for (int byte = 0; byte < 256; ++byte) {
        const char c = static_cast<char>(byte);
        const bool allowed = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
                             (byte >= '0' && byte <= '9') || c == '_' || c == '-' || c == '.';
        QVERIFY2(isMonitorName(std::string("a") + c) == allowed,
                 QByteArray::number(byte).constData());
    }
}

void TestScalarCheck::identifiers()
{
    for (const std::string_view good : {"a"sv, "Z"sv, "abc_def"sv, "a-b"sv, "a1"sv, "A-_9"sv}) {
        QVERIFY2(isIdentifier(good), show(good).constData());
    }
    for (const std::string_view bad :
         {""sv, "_a"sv, "-a"sv, "1a"sv, "a b"sv, "a.b"sv, "a:b"sv, "a\0"sv, "\xc3\xa9"sv}) {
        QVERIFY2(!isIdentifier(bad), show(bad).constData());
    }
    for (int byte = 0; byte < 256; ++byte) {
        const char c = static_cast<char>(byte);
        const bool letter = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z');
        const bool digit = byte >= '0' && byte <= '9';
        const std::string_view one(&c, 1);
        QVERIFY2(isIdentifier(one) == letter, QByteArray::number(byte).constData());
        QVERIFY2(isIdentifier(std::string("a") + c) == (letter || digit || c == '_' || c == '-'),
                 QByteArray::number(byte).constData());
    }
}

void TestScalarCheck::hyprlandOptions()
{
    // The examples of the contract (§5.3).
    for (const std::string_view good : {
             "general:gaps_in"sv,
             "decoration:shadow:enabled"sv,
             "general:col.active_border"sv,
             "input:touchpad:tap-to-click"sv,
             "animations:enabled"sv,
             "a"sv,
             "a:b:c:d:e:f:g:h"sv,
             "a-.-b:c.-d"sv,
         }) {
        QVERIFY2(isHyprlandOption(good), show(good).constData());
    }
    for (const std::string_view bad : {
             ""sv,
             ":"sv,
             "General:gaps_in"sv,
             "general:Gaps_in"sv,
             "general::gaps_in"sv,
             ":general"sv,
             "general:"sv,
             "general:1a"sv,
             "general:_a"sv,
             "general:-a"sv,
             "general:.a"sv,
             "a:b:c:d:e:f:g:h:i"sv,
             // `--` and `..` would change Lua code that pastes the name (§5.3).
             "general:gaps--in"sv,
             "general:gaps_in--"sv,
             "general:a---b"sv,
             "general:col..active"sv,
             "general:a..."sv,
             // Nor may two segments make one when a target joins them with `.` or `-` (§5.3).
             "a."sv,
             "a-"sv,
             "a.:b"sv,
             "a-:b"sv,
             "a:b."sv,
             "a:b_-:c"sv,
             // A name can never carry a second keyword, a value or code.
             "general:gaps_in=1"sv,
             "general:gaps in"sv,
             "general:'x'"sv,
             "general:\"x\""sv,
             "general:a;b"sv,
             "general:a,b"sv,
             "general:a[1]"sv,
             "general:a(1)"sv,
             "general:a\0"sv,
             "general:a\n"sv,
             "general:caf\xc3\xa9"sv,
             // Device names do not fit (§5.3).
             "device:elan0001:00-04f3:3140-touchpad:enabled"sv,
         }) {
        QVERIFY2(!isHyprlandOption(bad), show(bad).constData());
    }

    // At most 128 characters.
    const std::string longest = std::string(120, 'a') + ":" + std::string(7, 'b');
    QCOMPARE(longest.size(), kMaxHyprlandOptionLength);
    QVERIFY(isHyprlandOption(longest));
    QVERIFY(!isHyprlandOption(longest + "b"));

    for (int byte = 0; byte < 256; ++byte) {
        const char c = static_cast<char>(byte);
        // `:` separates two segments, so `a:a` is valid too.
        const bool allowed = (byte >= 'a' && byte <= 'z') || (byte >= '0' && byte <= '9') ||
                             c == '_' || c == '.' || c == '-' || c == ':';
        QVERIFY2(isHyprlandOption(std::string("a") + c + "a") == allowed,
                 QByteArray::number(byte).constData());
    }
}

void TestScalarCheck::freeFormats()
{
    // Only the string rules apply to these formats; their own syntax is the target's business.
    for (const Format format :
         {Format::Path, Format::FontFamily, Format::IconName, Format::Workspace, Format::Regex}) {
        for (const std::string_view text :
             {""sv, "~/a b/c"sv, "root:/assets/x.png"sv, "^(a+)+$"sv, "Noto Sans"sv, "1"sv}) {
            QVERIFY(matchesFormat(text, format, true));
        }
    }
    QVERIFY(matchesFormat("DP-1", Format::Monitor, true));
    QVERIFY(!matchesFormat("..", Format::Monitor, true));
    QVERIFY(matchesFormat("#12345678", Format::Color, true));
    QVERIFY(!matchesFormat("#12345678", Format::Color, false));
    QVERIFY(matchesFormat("a-b", Format::Identifier, true));
    QVERIFY(!matchesFormat("-a", Format::Identifier, true));
    QVERIFY(matchesFormat("general:gaps_in", Format::HyprlandOption, true));
    QVERIFY(!matchesFormat("general:gaps--in", Format::HyprlandOption, true));
}

void TestScalarCheck::stringCharacters()
{
    const StringRules rules;
    // Tab and newline are the only control characters a value may hold.
    QCOMPARE(checkString("a\tb\nc", rules), std::nullopt);
    for (int byte = 0; byte < 0x20; ++byte) {
        const std::string text = std::string("a") + static_cast<char>(byte);
        const std::optional<IssueCode> expected =
            (byte == '\t' || byte == '\n') ? std::nullopt
                                           : std::optional<IssueCode>(IssueCode::BadCharacter);
        QVERIFY2(checkString(text, rules) == expected, QByteArray::number(byte).constData());
    }
    QCOMPARE(checkString("a\x7f", rules), IssueCode::BadCharacter);
    QCOMPARE(checkString("\xc2\x80", rules), IssueCode::BadCharacter); // U+0080
    QCOMPARE(checkString("\xc2\x85", rules), IssueCode::BadCharacter); // U+0085, next line
    QCOMPARE(checkString("\xc2\x9f", rules), IssueCode::BadCharacter); // U+009F
    QCOMPARE(checkString("\xc2\xa0", rules), std::nullopt);            // U+00A0 is not Cc
    QCOMPARE(checkString("\r\n", rules), IssueCode::BadCharacter);
    // Not strict UTF-8.
    QCOMPARE(checkString("\xed\xa0\x80", rules), IssueCode::BadCharacter);
    QCOMPARE(checkString("a\xff", rules), IssueCode::BadCharacter);
    // Markup and bidi controls are values like any other: only texts ban them (§10).
    QCOMPARE(checkString("<b>now</b> https://x", rules), std::nullopt);
    // A right-to-left override, on purpose.
    QCOMPARE(checkString("a\xe2\x80\xae", rules), // NOLINT(misc-misleading-bidirectional)
             std::nullopt);
}

void TestScalarCheck::stringLengths()
{
    // Lengths are in code points: é is one.
    const StringRules three{.minLength = 2, .maxLength = 3};
    QCOMPARE(checkString("\xc3\xa9", three), IssueCode::TooShort);
    QCOMPARE(checkString("\xc3\xa9\xc3\xa9", three), std::nullopt);
    QCOMPARE(checkString("\xc3\xa9\xc3\xa9\xc3\xa9", three), std::nullopt);
    QCOMPARE(checkString("\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9", three), IssueCode::TooLong);
    QCOMPARE(checkString("\xf0\x9f\x98\x80\xf0\x9f\x98\x80", three), std::nullopt);

    // The string limit holds whatever maxLength says.
    const StringRules defaults;
    const StringRules tooHigh{.maxLength = 100000};
    const std::string longest(kMaxStringLength, 'a');
    QCOMPARE(checkString(longest, defaults), std::nullopt);
    QCOMPARE(checkString(longest + "a", defaults), IssueCode::TooLong);
    QCOMPARE(checkString(longest + "a", tooHigh), IssueCode::TooLong);
    std::string longestWide;
    for (std::size_t i = 0; i < kMaxStringLength; ++i) {
        longestWide += "\xc3\xa9";
    }
    QCOMPARE(checkString(longestWide, defaults), std::nullopt);
    QCOMPARE(checkString(longestWide + "a", defaults), IssueCode::TooLong);

    // A bad character is reported before the length.
    QCOMPARE(checkString(longest + "\x01", defaults), IssueCode::BadCharacter);
}

void TestScalarCheck::stringFormat()
{
    const StringRules color{.format = Format::Color};
    const StringRules opaque{.format = Format::Color, .alpha = false};
    QCOMPARE(checkString("#12345678", color), std::nullopt);
    QCOMPARE(checkString("#12345678", opaque), IssueCode::BadFormat);
    QCOMPARE(checkString("red", color), IssueCode::BadFormat);
    // Length comes before format.
    const StringRules shortColor{.maxLength = 3, .format = Format::Color};
    QCOMPARE(checkString("#123456", shortColor), IssueCode::TooLong);
    const StringRules option{.format = Format::HyprlandOption};
    QCOMPARE(checkString("general:gaps_in", option), std::nullopt);
    QCOMPARE(checkString("general:gaps_in--", option), IssueCode::BadFormat);
}

void TestScalarCheck::numberTypes()
{
    const NumberRules number;
    const NumberRules integer{.integer = true};
    for (const std::string_view text : {"\"1\""sv, "true"sv, "null"sv, "[1]"sv, "{}"sv}) {
        QCOMPARE(checkNumber(parsed(text), number), IssueCode::WrongType);
        QCOMPARE(checkNumber(parsed(text), integer), IssueCode::WrongType);
    }
    // A number with no fractional part is an integer however it is written (§5.2).
    for (const std::string_view text : {"1"sv, "1.0"sv, "1e2"sv, "-0"sv, "-0.0"sv, "0"sv}) {
        QCOMPARE(checkNumber(parsed(text), integer), std::nullopt);
    }
    for (const std::string_view text : {"1.5"sv, "-0.5"sv, "1e-1"sv, "0.1"sv}) {
        QCOMPARE(checkNumber(parsed(text), integer), IssueCode::WrongType);
        QCOMPARE(checkNumber(parsed(text), number), std::nullopt);
    }
    // NotFinite cannot be reached today: a json::Value only comes from parse() or clone(), and the
    // reader refuses numbers that overflow a double. The check stays in case another source of
    // values is added.
}

void TestScalarCheck::integerRange()
{
    const NumberRules integer{.integer = true};
    const NumberRules number;
    QCOMPARE(checkNumber(parsed("9007199254740991"), integer), std::nullopt);
    QCOMPARE(checkNumber(parsed("-9007199254740991"), integer), std::nullopt);
    QCOMPARE(checkNumber(parsed("9007199254740992"), integer), IssueCode::AboveMaximum);
    QCOMPARE(checkNumber(parsed("-9007199254740992"), integer), IssueCode::BelowMinimum);
    QCOMPARE(checkNumber(parsed("9007199254740991.0"), integer), std::nullopt);
    // Whole Numbers inside std::int64_t but outside the safe range.
    QCOMPARE(checkNumber(parsed("9007199254740992.0"), integer), IssueCode::AboveMaximum);
    QCOMPARE(checkNumber(parsed("-9007199254740992.0"), integer), IssueCode::BelowMinimum);
    QCOMPARE(checkNumber(parsed("1e16"), integer), IssueCode::AboveMaximum);
    QCOMPARE(checkNumber(parsed("-1e16"), integer), IssueCode::BelowMinimum);
    QCOMPARE(checkNumber(parsed("9223372036854775807"), integer), IssueCode::AboveMaximum);
    QCOMPARE(checkNumber(parsed("-9223372036854775808"), integer), IssueCode::BelowMinimum);
    QCOMPARE(checkNumber(parsed("1e300"), integer), IssueCode::AboveMaximum);
    QCOMPARE(checkNumber(parsed("-1e300"), integer), IssueCode::BelowMinimum);
    QCOMPARE(checkNumber(parsed("1e19"), integer), IssueCode::AboveMaximum);
    // A `number` has no such limit.
    QCOMPARE(checkNumber(parsed("1e300"), number), std::nullopt);
    QCOMPARE(checkNumber(parsed("9007199254740993"), number), std::nullopt);
}

void TestScalarCheck::numberBounds()
{
    const NumberRules closed{.minimum = 16, .maximum = 96};
    QCOMPARE(checkNumber(parsed("16"), closed), std::nullopt);
    QCOMPARE(checkNumber(parsed("96"), closed), std::nullopt);
    QCOMPARE(checkNumber(parsed("15.999"), closed), IssueCode::BelowMinimum);
    QCOMPARE(checkNumber(parsed("96.001"), closed), IssueCode::AboveMaximum);

    const NumberRules open{.exclusiveMinimum = 0, .exclusiveMaximum = 1};
    QCOMPARE(checkNumber(parsed("0"), open), IssueCode::BelowMinimum);
    QCOMPARE(checkNumber(parsed("1"), open), IssueCode::AboveMaximum);
    QCOMPARE(checkNumber(parsed("0.5"), open), std::nullopt);
    QCOMPARE(checkNumber(parsed("1e-300"), open), std::nullopt);

    // The integer range is checked before the bounds.
    const NumberRules wide{.integer = true, .minimum = -1e300, .maximum = 1e300};
    QCOMPARE(checkNumber(parsed("9007199254740992"), wide), IssueCode::AboveMaximum);
    QCOMPARE(checkNumber(parsed("12"), wide), std::nullopt);

    // -0 and 0 are the same number.
    const NumberRules positive{.exclusiveMinimum = 0};
    QCOMPARE(checkNumber(parsed("-0"), positive), IssueCode::BelowMinimum);
    QCOMPARE(checkNumber(parsed("-0.0"), positive), IssueCode::BelowMinimum);
}

void TestScalarCheck::enumMembers()
{
    const json::Value numbers = parsed("[0, 1, 2]");
    QVERIFY(isEnumMember(numbers.items(), parsed("1"), false));
    QVERIFY(isEnumMember(numbers.items(), parsed("1.0"), false));
    QVERIFY(isEnumMember(numbers.items(), parsed("1e0"), false));
    QVERIFY(isEnumMember(numbers.items(), parsed("-0"), false));
    QVERIFY(!isEnumMember(numbers.items(), parsed("3"), false));
    QVERIFY(!isEnumMember(numbers.items(), parsed("\"1\""), false));
    QVERIFY(!isEnumMember(numbers.items(), parsed("true"), true));

    const json::Value strings = parsed(R"(["Shapes", "top", "é"])");
    QVERIFY(isEnumMember(strings.items(), parsed(R"("Shapes")"), false));
    QVERIFY(!isEnumMember(strings.items(), parsed(R"("shapes")"), false));
    QVERIFY(isEnumMember(strings.items(), parsed(R"("shapes")"), true));
    QVERIFY(isEnumMember(strings.items(), parsed(R"("TOP")"), true));
    QVERIFY(!isEnumMember(strings.items(), parsed(R"("top ")"), true));
    // Only ASCII is folded: É does not match é.
    QVERIFY(!isEnumMember(strings.items(), parsed(R"("É")"), true));
    QVERIFY(isEnumMember(strings.items(), parsed(R"("é")"), false));

    const json::Value empty = parsed("[]");
    QVERIFY(!isEnumMember(empty.items(), parsed("1"), true));
}

void TestScalarCheck::caseFolding()
{
    QVERIFY(equalIgnoringAsciiCase("", ""));
    QVERIFY(equalIgnoringAsciiCase("ABC", "abc"));
    QVERIFY(equalIgnoringAsciiCase("aBc-9_", "AbC-9_"));
    QVERIFY(!equalIgnoringAsciiCase("abc", "abcd"));
    // Characters next to the letter ranges are not folded.
    QVERIFY(!equalIgnoringAsciiCase("@", "`"));
    QVERIFY(!equalIgnoringAsciiCase("[", "{"));
    QVERIFY(!equalIgnoringAsciiCase("\xc3\x89", "\xc3\xa9"));
    for (int byte = 0; byte < 256; ++byte) {
        for (int other = 0; other < 256; ++other) {
            const char a = static_cast<char>(byte);
            const char b = static_cast<char>(other);
            const auto fold = [](int c) { return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c; };
            QVERIFY(equalIgnoringAsciiCase(std::string_view(&a, 1), std::string_view(&b, 1)) ==
                    (fold(byte) == fold(other)));
        }
    }
}

} // namespace

QTEST_GUILESS_MAIN(TestScalarCheck)

#include "tst_scalarcheck.moc"

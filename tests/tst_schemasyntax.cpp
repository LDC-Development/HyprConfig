// Tests for the schema syntax checks (core/schemasyntax.h) and the issue codes (core/issue.h).
//
// Each check gets the valid and invalid examples of the schema contract, the edges of every
// limit, and hostile input: NUL bytes, non-ASCII letters and digits, Lua syntax. Every one-byte
// string is checked against a plain description of the rule. When a Lua interpreter is
// available (HYPRCONFIG_TEST_LUA), real Lua says which strings it accepts as a name, and
// isLuaName() must agree on every string of one and two bytes. Lua only compiles those chunks;
// it never runs them.

#include "core/issue.h"
#include "core/luaescape.h"
#include "core/schemasyntax.h"

#include <array>
#include <optional>
#include <QByteArray>
#include <QList>
#include <QProcess>
#include <QSet>
#include <QString>
#include <QTemporaryFile>
#include <QTest>
#include <string>
#include <string_view>

using namespace hyprconfig::core;
using namespace hyprconfig::core::schema;
using namespace std::string_view_literals;

namespace {

// Printable form of a test input for failure messages.
QByteArray show(std::string_view text)
{
    return QByteArray(text.data(), static_cast<qsizetype>(text.size())).toPercentEncoding();
}

const auto kReservedWords = std::to_array<std::string_view>({
    "and",      "break",  "do",     "else", "elseif", "end",   "false", "for",
    "function", "global", "goto",   "if",   "in",     "local", "nil",   "not",
    "or",       "repeat", "return", "then", "true",   "until", "while",
});

// Strings that no check accepts.
const auto kHostile = std::to_array<std::string_view>({
    ""sv,
    " "sv,
    "a b"sv,
    "a\0b"sv,
    "a\n"sv,
    "\0"sv,
    "caf\xc3\xa9"sv, // é
    "\xd9\xa1"sv,    // Arabic-Indic digit one
    // A right-to-left override: the test needs this character on purpose.
    "a\xe2\x80\xae"sv, // NOLINT(misc-misleading-bidirectional)
    "a\xff"sv,         // invalid UTF-8
    "a]] os.exit() --"sv,
    "a\"]=1;os.exit()--"sv,
    "a=1"sv,
    "a;b"sv,
    "a,b"sv,
    "a/b"sv,
    "a:b"sv,
    "a[1]"sv,
    "{monitor}"sv,
});

class TestSchemaSyntax : public QObject
{
    Q_OBJECT

  private slots:
    void idSegments();
    void ids();
    void pathSegments();
    void reservedWords();
    void luaNames();
    void everySingleByte();
    void hostileInputs();
    void versions();
    void versionOrder();
    void versionRanges();
    void issueCodeNames();
    void luaAgreesOnNames();
};

void TestSchemaSyntax::idSegments()
{
    for (const std::string_view good :
         {"a"sv, "panel"sv, "lock_timeout"sv, "panelHeight"sv, "a1"sv, "a_"sv, "x__9"sv}) {
        QVERIFY2(isIdSegment(good), show(good).constData());
    }
    for (const std::string_view bad :
         {""sv, "Panel"sv, "_a"sv, "1a"sv, "a-b"sv, "a.b"sv, "a b"sv, "-"sv}) {
        QVERIFY2(!isIdSegment(bad), show(bad).constData());
    }
    // At most 128 characters, like a whole id.
    const std::string longest(kMaxIdLength, 'a');
    QVERIFY(isIdSegment(longest));
    QVERIFY(!isIdSegment(longest + "a"));
}

void TestSchemaSyntax::ids()
{
    // The examples of schema contract §3.
    QVERIFY(isId("panel.height"));
    QVERIFY(isId("idle.lock_timeout"));
    QVERIFY(isId("example_shell"));
    QVERIFY(!isId("Panel.height"));
    QVERIFY(!isId("example-shell"));
    QVERIFY(!isId("panel..height"));

    for (const std::string_view bad : {
             "."sv,
             ".panel"sv,
             "panel."sv,
             "panel.Height"sv,
             "panel._x"sv,
             "panel.1"sv,
             "panel. height"sv,
         }) {
        QVERIFY2(!isId(bad), show(bad).constData());
    }

    // At most 8 segments.
    QVERIFY(isId("a.b.c.d.e.f.g.h"));
    QVERIFY(!isId("a.b.c.d.e.f.g.h.i"));

    // At most 128 characters in total.
    const std::string longest(kMaxIdLength, 'a');
    QVERIFY(isId(longest));
    QVERIFY(!isId(longest + "a"));
    const std::string longestDotted = "a." + std::string(kMaxIdLength - 2, 'b');
    QCOMPARE(longestDotted.size(), kMaxIdLength);
    QVERIFY(isId(longestDotted));
    QVERIFY(!isId(longestDotted + "c"));
}

void TestSchemaSyntax::pathSegments()
{
    for (const std::string_view good : {
             "general"sv,
             "gaps_in"sv,
             "tap-to-click"sv,
             "_x"sv,
             "A"sv,
             "Monitor2"sv,
             "a-"sv,
             "end"sv,
         }) {
        QVERIFY2(isPathSegment(good), show(good).constData());
    }
    for (const std::string_view bad :
         {""sv, "-a"sv, "1a"sv, "a.b"sv, "a:b"sv, "a/b"sv, "a b"sv, "{monitor}"sv}) {
        QVERIFY2(!isPathSegment(bad), show(bad).constData());
    }

    // At most 64 characters.
    const std::string longest(kMaxPathSegmentLength, 'a');
    QVERIFY(isPathSegment(longest));
    QVERIFY(!isPathSegment(longest + "a"));
    QVERIFY(isLuaPathSegment(longest));
    QVERIFY(!isLuaPathSegment(longest + "a"));
}

void TestSchemaSyntax::reservedWords()
{
    for (const std::string_view word : kReservedWords) {
        QVERIFY2(isLuaReservedWord(word), show(word).constData());
        QVERIFY2(!isLuaName(word), show(word).constData());
        QVERIFY2(!isLuaPathSegment(word), show(word).constData());
        // Still a valid segment for locations that are not Lua.
        QVERIFY2(isPathSegment(word), show(word).constData());
    }
    // Lua is case-sensitive, and names that merely contain or resemble a reserved word are fine.
    for (const std::string_view name : {
             "Global"sv,
             "AND"sv,
             "End"sv,
             "ends"sv,
             "_end"sv,
             "self"sv,
             "_ENV"sv,
             "continue"sv,
             "print"sv,
         }) {
        QVERIFY2(!isLuaReservedWord(name), show(name).constData());
        QVERIFY2(isLuaName(name), show(name).constData());
    }
    QVERIFY(!isLuaReservedWord(""));
    QVERIFY(!isLuaReservedWord("and\0"sv));
}

void TestSchemaSyntax::luaNames()
{
    for (const std::string_view good : {"a"sv, "_"sv, "gaps_in"sv, "A1"sv, "__x__"sv}) {
        QVERIFY2(isLuaName(good), show(good).constData());
        QVERIFY2(isLuaPathSegment(good), show(good).constData());
    }
    // Valid path segments that Lua cannot take as a bare key.
    for (const std::string_view segment : {"tap-to-click"sv, "a-"sv, "while"sv}) {
        QVERIFY2(isPathSegment(segment), show(segment).constData());
        QVERIFY2(!isLuaPathSegment(segment), show(segment).constData());
    }
    // A Lua name longer than a path segment may be.
    const std::string longName(kMaxPathSegmentLength + 1, 'a');
    QVERIFY(isLuaName(longName));
    QVERIFY(!isLuaPathSegment(longName));
}

void TestSchemaSyntax::everySingleByte()
{
    for (int byte = 0; byte < 256; ++byte) {
        const char c = static_cast<char>(byte);
        const std::string_view text(&c, 1);
        const bool lower = byte >= 'a' && byte <= 'z';
        const bool letter = lower || (byte >= 'A' && byte <= 'Z');
        const QByteArray name = QByteArray::number(byte);

        QVERIFY2(isIdSegment(text) == lower, name.constData());
        QVERIFY2(isId(text) == lower, name.constData());
        QVERIFY2(isPathSegment(text) == (letter || c == '_'), name.constData());
        QVERIFY2(isLuaName(text) == (letter || c == '_'), name.constData());

        // As the second character: digits and `_` everywhere, `-` only in path segments.
        const std::string two = std::string("a") + c;
        const bool digit = byte >= '0' && byte <= '9';
        QVERIFY2(isId(two) == (letter || digit || c == '_'), name.constData());
        QVERIFY2(isPathSegment(two) == (letter || digit || c == '_' || c == '-'), name.constData());
        QVERIFY2(isLuaName(two) == (letter || digit || c == '_'), name.constData());
    }
}

void TestSchemaSyntax::hostileInputs()
{
    for (const std::string_view text : kHostile) {
        QVERIFY2(!isIdSegment(text), show(text).constData());
        QVERIFY2(!isId(text), show(text).constData());
        QVERIFY2(!isPathSegment(text), show(text).constData());
        QVERIFY2(!isLuaName(text), show(text).constData());
        QVERIFY2(!isLuaPathSegment(text), show(text).constData());
        QVERIFY2(!parseVersion(text), show(text).constData());
    }
    // Very long input is rejected, not read past the limit in a way that matters.
    const std::string huge(std::size_t{1024} * 1024, 'a');
    QVERIFY(!isId(huge));
    QVERIFY(!isPathSegment(huge));
    QVERIFY(!parseVersion(huge));
    QVERIFY(!parseVersion(huge + ".0.0"));
}

void TestSchemaSyntax::versions()
{
    struct Good
    {
        std::string_view text;
        Version version;
    };
    for (const Good &good : {
             Good{.text = "0.0.0", .version = {}},
             Good{.text = "0.56.2", .version = {.major = 0, .minor = 56, .patch = 2}},
             Good{.text = "0.57.1", .version = {.major = 0, .minor = 57, .patch = 1}},
             Good{.text = "10.20.30", .version = {.major = 10, .minor = 20, .patch = 30}},
             Good{
                 .text = "4294967295.4294967295.4294967295",
                 .version = {.major = 4294967295U, .minor = 4294967295U, .patch = 4294967295U},
             },
         }) {
        const std::optional<Version> parsed = parseVersion(good.text);
        if (!parsed) {
            QFAIL(show(good.text).constData());
        }
        QVERIFY2(*parsed == good.version, show(good.text).constData());
    }

    for (const std::string_view bad : {
             // Leading zeros.
             "1.02.0"sv,
             "01.0.0"sv,
             "1.0.00"sv,
             "00.0.0"sv,
             // Past 2^32 - 1.
             "4294967296.0.0"sv,
             "0.4294967296.0"sv,
             "0.0.4294967296"sv,
             "99999999999999999999.0.0"sv,
             "0.0.18446744073709551616"sv,
             // Not three parts, or not only digits.
             "1"sv,
             "1.0"sv,
             "1.0.0.0"sv,
             "1..0"sv,
             ".1.0.0"sv,
             "1.0.0."sv,
             ".."sv,
             "1.0.0-rc1"sv,
             "1.0.0+git"sv,
             "v1.0.0"sv,
             "+1.0.0"sv,
             "-1.0.0"sv,
             " 1.0.0"sv,
             "1.0.0 "sv,
             "1. 0.0"sv,
             "1.0.0\n"sv,
             "1.0.0\0"sv,
             "1.0\0.0"sv,
             "1,0,0"sv,
             "1.0.a"sv,
             "0x1.0.0"sv,
             "1e3.0.0"sv,
             "\xd9\xa1.0.0"sv, // Arabic-Indic digit one
         }) {
        QVERIFY2(!parseVersion(bad), show(bad).constData());
    }
}

void TestSchemaSyntax::versionOrder()
{
    const auto v = [](std::string_view text) {
        const std::optional<Version> parsed = parseVersion(text);
        if (!parsed) {
            qFatal("bad version in test: %s", show(text).constData());
        }
        return *parsed;
    };
    // Compared as numbers, not as text.
    QVERIFY(v("0.10.0") > v("0.9.0"));
    QVERIFY(v("0.56.10") > v("0.56.9"));
    QVERIFY(v("1.0.0") > v("0.999.999"));
    QVERIFY(v("0.57.0") > v("0.56.2"));
    QVERIFY(v("0.56.2") == v("0.56.2"));
    QVERIFY(v("0.56.2") < v("0.56.3"));
    QVERIFY(v("4294967295.0.0") > v("4294967294.4294967295.4294967295"));
}

void TestSchemaSyntax::versionRanges()
{
    const Version v0562{.major = 0, .minor = 56, .patch = 2};
    const Version v0570{.major = 0, .minor = 57, .patch = 0};
    const Version v0571{.major = 0, .minor = 57, .patch = 1};

    const std::optional<VersionRange> closed = makeVersionRange(v0562, v0570);
    if (!closed) {
        QFAIL("0.56.2 to 0.57.0 is a valid range");
    }
    QCOMPARE(closed->min(), v0562);
    QCOMPARE(closed->max(), std::optional<Version>(v0570));
    QVERIFY(closed->contains(v0562)); // min included
    QVERIFY(closed->contains({.major = 0, .minor = 56, .patch = 99}));
    QVERIFY(!closed->contains(v0570)); // max excluded
    QVERIFY(!closed->contains({.major = 0, .minor = 56, .patch = 1}));
    QVERIFY(!closed->contains(v0571));

    const std::optional<VersionRange> open = makeVersionRange(v0570, std::nullopt);
    if (!open) {
        QFAIL("0.57.0 with no upper bound is a valid range");
    }
    QVERIFY(!open->max().has_value());
    QVERIFY(open->contains(v0570));
    QVERIFY(open->contains(v0571));
    QVERIFY(open->contains({.major = 4294967295U, .minor = 4294967295U, .patch = 4294967295U}));
    QVERIFY(!open->contains(v0562));

    // max must be greater than min.
    QVERIFY(!makeVersionRange(v0570, v0570));
    QVERIFY(!makeVersionRange(v0571, v0570));
    QVERIFY(makeVersionRange(v0570, v0571).has_value());
    QVERIFY(makeVersionRange(Version{}, Version{.major = 0, .minor = 0, .patch = 1}).has_value());
}

void TestSchemaSyntax::issueCodeNames()
{
    QSet<QByteArray> seen;
    for (std::size_t i = 0; i < kIssueCodeCount; ++i) {
        const std::string_view name = issueCodeName(static_cast<IssueCode>(i));
        QVERIFY2(!name.empty(), QByteArray::number(static_cast<qulonglong>(i)).constData());
        const QByteArray bytes(name.data(), static_cast<qsizetype>(name.size()));
        QVERIFY2(!seen.contains(bytes), bytes.constData());
        seen.insert(bytes);
    }
    // Of those that ui-bridge §9.4 lists, the ones that the core has so far.
    QCOMPARE(kIssueCodeCount, std::size_t{61});
    QCOMPARE(issueCodeName(IssueCode::WrongType), "WrongType"sv);
    QCOMPARE(issueCodeName(IssueCode::OwnFileNotLoaded), "OwnFileNotLoaded"sv);
    QCOMPARE(issueCodeName(IssueCode::BadChoice), "BadChoice"sv);
    QCOMPARE(issueCodeName(IssueCode::OldConfigFormat), "OldConfigFormat"sv);
    QCOMPARE(issueCodeName(IssueCode::TryFailed), "TryFailed"sv);
    QVERIFY(issueCodeName(static_cast<IssueCode>(kIssueCodeCount)).empty());

    const Issue issue;
    QCOMPARE(issue.code, IssueCode::WrongType);
    QVERIFY(issue.path.empty());
    QVERIFY(issue.optionId.empty());
}

// Real Lua decides, for each input, whether it is a name: it must compile as a local variable,
// as a bare table key and as a label (`::name::`, where only a single name fits; `a;b` passes
// the first two as two statements or two fields), and hold none of the whitespace bytes Lua's lexer
// skips between tokens (otherwise `\tA` would count, as the single name `A`). The chunks are only
// compiled, in text mode with an empty environment, and never called.
void TestSchemaSyntax::luaAgreesOnNames()
{
    const QString lua = qEnvironmentVariable("HYPRCONFIG_TEST_LUA");
    if (lua.isEmpty()) {
        QSKIP("No Lua interpreter configured (HYPRCONFIG_TEST_LUA is not set)");
    }

    QList<std::string> inputs;
    for (int a = 0; a < 256; ++a) {
        inputs.append(std::string(1, static_cast<char>(a)));
        for (int b = 0; b < 256; ++b) {
            inputs.append(std::string{static_cast<char>(a), static_cast<char>(b)});
        }
    }
    for (const std::string_view word : kReservedWords) {
        inputs.append(std::string(word));
    }
    for (const std::string_view text : kHostile) {
        inputs.append(std::string(text));
    }
    for (const std::string_view text :
         {"gaps_in"sv, "tap-to-click"sv, "_ENV"sv, "Global"sv, "and1"sv, "a1_b2"sv}) {
        inputs.append(std::string(text));
    }

    QByteArray script = "local inputs = {\n";
    for (const std::string &input : inputs) {
        script += QByteArray::fromStdString(luaStringLiteral(input)) + ",\n";
    }
    script += "}\n"
              "local function compiles(chunk)\n"
              "  return load(chunk, '=name', 't', {}) ~= nil\n"
              "end\n"
              "for _, name in ipairs(inputs) do\n"
              "  local ok = not name:find('[ \\t\\n\\v\\f\\r]')\n"
              "    and compiles('local ' .. name .. ' = 1')\n"
              "    and compiles('local t = { ' .. name .. ' = 1 }')\n"
              "    and compiles('::' .. name .. '::')\n"
              "  io.write(ok and '1' or '0', '\\n')\n"
              "end\n";

    QTemporaryFile file;
    QVERIFY(file.open());
    QCOMPARE(file.write(script), script.size());
    QVERIFY(file.flush());

    // -E: ignore LUA_INIT and other environment variables. Arguments are passed as a list.
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.start(lua, {QStringLiteral("-E"), file.fileName()});
    QVERIFY2(process.waitForStarted(), qPrintable(QStringLiteral("could not start %1").arg(lua)));
    QVERIFY(process.waitForFinished(60000));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QVERIFY2(process.exitCode() == 0, process.readAllStandardError().constData());

    QList<QByteArray> lines = process.readAllStandardOutput().split('\n');
    QCOMPARE(lines.takeLast(), QByteArray()); // output ends with a newline
    QCOMPARE(lines.size(), inputs.size());
    for (qsizetype i = 0; i < inputs.size(); ++i) {
        const std::string &input = inputs.at(i);
        const bool luaAccepts = lines.at(i) == "1";
        if (input == "global") {
            // Lua built with LUA_COMPAT_GLOBAL accepts it; HyprConfig always rejects it.
            QVERIFY(!isLuaName(input));
            continue;
        }
        QVERIFY2(isLuaName(input) == luaAccepts, show(input).constData());
    }
}

} // namespace

QTEST_GUILESS_MAIN(TestSchemaSyntax)

#include "tst_schemasyntax.moc"

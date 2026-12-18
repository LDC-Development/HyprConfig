// Tests for hyprconfig::core::luaStringLiteral, the single Lua string escaping function.
//
// Three layers:
// 1. Exact output for known inputs, including attack strings.
// 2. For every input (known, attack, every one- and two-byte string, long and random), the
//    literal is read back by a small decoder that follows Lua's lexer rules. It must end exactly
//    at its last character and give back the same bytes. This needs no Lua installed.
// 3. When a Lua interpreter is available (HYPRCONFIG_TEST_LUA), real Lua reads every literal and
//    must give back the same bytes. The script first blocks every standard function that could
//    act outside the Lua process, and a separate test checks that each of them is blocked.
//    Skipped when no interpreter is configured.

#include "core/luaescape.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <QByteArray>
#include <QList>
#include <QProcess>
#include <QString>
#include <QTemporaryFile>
#include <QTest>
#include <random>
#include <string_view>

using hyprconfig::core::luaStringLiteral;
using namespace std::string_view_literals;

namespace {

struct KnownCase
{
    const char *name;
    std::string_view input;
    std::string_view expected;
};

// Like Lua's \ddd, a C++ octal escape stops after three digits: "\0001" is a NUL byte then '1'.
constexpr std::array knownCases{
    KnownCase{.name = "empty", .input = ""sv, .expected = R"("")"sv},
    KnownCase{.name = "plain text", .input = "hello world"sv, .expected = R"("hello world")"sv},
    KnownCase{
        .name = "printable punctuation",
        .input = "'[]{}()<>=+-*/%^~#&|,;:.!?@$_`"sv,
        .expected = R"("'[]{}()<>=+-*/%^~#&|,;:.!?@$_`")"sv,
    },
    KnownCase{.name = "double quote", .input = R"(say "hi")"sv, .expected = R"("say \"hi\"")"sv},
    KnownCase{.name = "backslash", .input = R"(C:\path\to)"sv, .expected = R"("C:\\path\\to")"sv},
    KnownCase{
        .name = "newline, carriage return and tab",
        .input = "a\nb\rc\td"sv,
        .expected = R"("a\nb\rc\td")"sv,
    },
    KnownCase{.name = "NUL byte", .input = "a\0b"sv, .expected = R"("a\000b")"sv},
    KnownCase{.name = "NUL byte before a digit", .input = "\0001"sv, .expected = R"("\0001")"sv},
    KnownCase{
        .name = "control bytes",
        .input = "\x01\x07\x08\x0B\x0C\x1B\x1F\x7F"sv,
        .expected = R"("\001\007\008\011\012\027\031\127")"sv,
    },
    KnownCase{.name = "UTF-8 text", .input = "\xC3\x81rea"sv, .expected = R"("\195\129rea")"sv},
    KnownCase{
        .name = "UTF-8 emoji",
        .input = "\xF0\x9F\x9A\x80"sv,
        .expected = R"("\240\159\154\128")"sv,
    },
    KnownCase{.name = "invalid UTF-8: byte 0xFF", .input = "\xFF"sv, .expected = R"("\255")"sv},
    KnownCase{
        .name = "invalid UTF-8: lone continuation byte",
        .input = "\x80"sv,
        .expected = R"("\128")"sv,
    },
    KnownCase{
        .name = "invalid UTF-8: truncated sequence",
        .input = "\xE2\x82"sv,
        .expected = R"("\226\130")"sv,
    },
    KnownCase{
        .name = "invalid UTF-8: overlong slash",
        .input = "\xC0\xAF"sv,
        .expected = R"("\192\175")"sv,
    },
    KnownCase{
        .name = "invalid UTF-8: encoded surrogate",
        .input = "\xED\xA0\x80"sv,
        .expected = R"("\237\160\128")"sv,
    },
    KnownCase{
        .name = "attack: close a long bracket",
        .input = "]] os.execute('x') --"sv,
        .expected = R"("]] os.execute('x') --")"sv,
    },
    KnownCase{
        .name = "attack: close the quote",
        .input = R"(" .. os.execute('x') .. ")"sv,
        .expected = R"("\" .. os.execute('x') .. \"")"sv,
    },
    KnownCase{
        .name = "attack: pre-escaped quote",
        .input = R"(\" .. os.execute('x') .. \")"sv,
        .expected = R"("\\\" .. os.execute('x') .. \\\"")"sv,
    },
    KnownCase{
        .name = "attack: trailing backslash",
        .input = R"(abc\)"sv,
        .expected = R"("abc\\")"sv,
    },
    KnownCase{
        .name = "attack: newline then code",
        .input = "x\nos.execute('x')\n--"sv,
        .expected = R"("x\nos.execute('x')\n--")"sv,
    },
    KnownCase{
        .name = "attack: text that looks like Lua escapes",
        .input = R"(\x22\u{22}\z\034)"sv,
        .expected = R"("\\x22\\u{22}\\z\\034")"sv,
    },
};

struct AttackCase
{
    const char *name;
    std::string_view input;
};

// More attempts to end the string early or start code or a comment. Only the guarantees are
// checked here, not the exact output.
constexpr std::array attackCases{
    AttackCase{.name = "new statement", .input = R"("; os.execute('x'); local _ = ")"sv},
    AttackCase{.name = "quote after two backslashes", .input = R"(\\" os.execute('x') --)"sv},
    AttackCase{.name = "CRLF then code", .input = "\r\nos.execute('x') --"sv},
    AttackCase{.name = "NUL then quote", .input = "\0\" os.execute('x') --"sv},
    AttackCase{.name = "open a long comment", .input = "--[[ "sv},
    AttackCase{.name = "leveled long brackets", .input = "]==] os.execute('x') --[==["sv},
    AttackCase{.name = "single-quoted string", .input = "' .. os.execute('x') .. '"sv},
    AttackCase{.name = "line continuation", .input = "\\\n"sv},
    AttackCase{.name = "comment out the closing quote", .input = "--\""sv},
    AttackCase{.name = "overlong byte before a quote", .input = "\xC0\" os.execute('x') --"sv},
    // The bidi override is the point of this input. It is written as hex escapes, so the
    // source file itself contains no bidi character.
    // NOLINTNEXTLINE(misc-misleading-bidirectional)
    AttackCase{.name = "right-to-left override", .input = "\xE2\x80\xAE os.execute('x') --"sv},
    AttackCase{.name = "digit after every escape", .input = "\n1\t2\"3\\4\0015"sv},
};

QByteArray bytes(std::string_view text)
{
    return {text.data(), static_cast<qsizetype>(text.size())};
}

QByteArray quote(const QByteArray &text)
{
    return QByteArray::fromStdString(luaStringLiteral(
        std::string_view(text.constData(), static_cast<std::size_t>(text.size()))));
}

bool isDecimalDigit(char c)
{
    return c >= '0' && c <= '9';
}

// Reads `literal` the way Lua's lexer reads a double-quoted string (Lua 5.5 manual §3.1,
// read_string in llex.c), but accepts only the escapes luaStringLiteral may emit. Returns the
// bytes Lua would see, or nothing when the literal is malformed, uses any other escape, or ends
// before its last character (the rest would then be read as code).
std::optional<QByteArray> readLuaStringLiteral(const QByteArray &literal)
{
    if (literal.isEmpty() || literal.front() != '"') {
        return std::nullopt;
    }
    QByteArray value;
    qsizetype i = 1;
    while (i < literal.size()) {
        const char c = literal.at(i);
        if (c == '"') {
            // Lua ends the string here.
            if (i != literal.size() - 1) {
                return std::nullopt;
            }
            return value;
        }
        if (c == '\n' || c == '\r') {
            return std::nullopt; // Lua: "unfinished string"
        }
        ++i;
        if (c != '\\') {
            value += c;
            continue;
        }
        if (i == literal.size()) {
            return std::nullopt;
        }
        switch (literal.at(i)) {
        case '"':
            value += '"';
            ++i;
            break;
        case '\\':
            value += '\\';
            ++i;
            break;
        case 'n':
            value += '\n';
            ++i;
            break;
        case 'r':
            value += '\r';
            ++i;
            break;
        case 't':
            value += '\t';
            ++i;
            break;
        default: {
            // Lua reads up to three decimal digits, value at most 255. luaStringLiteral promises
            // always three, so a digit that follows is never absorbed: one or two is an error
            // here, even though Lua would accept them.
            int code = 0;
            int digits = 0;
            while (digits < 3 && i < literal.size() && isDecimalDigit(literal.at(i))) {
                code = (code * 10) + (literal.at(i) - '0');
                ++digits;
                ++i;
            }
            if (digits != 3 || code > 255) {
                return std::nullopt;
            }
            value += static_cast<char>(code);
            break;
        }
        }
    }
    return std::nullopt; // no closing quote
}

// Text for a failure message, cut short so that a long input does not flood the test log.
QString preview(const QByteArray &text)
{
    constexpr qsizetype maxShown = 200;
    if (text.size() <= maxShown) {
        return QString::fromLatin1(text);
    }
    return QStringLiteral("%1... (%2 bytes)")
        .arg(QString::fromLatin1(text.left(maxShown)), QString::number(text.size()));
}

// Checks the guarantees of luaStringLiteral for one input. Returns an empty string on success,
// otherwise what went wrong.
QString checkGuarantees(const QByteArray &input)
{
    const QByteArray literal = quote(input);
    const bool printableAscii = std::ranges::all_of(literal, [](char c) {
        const auto byte = static_cast<unsigned char>(c);
        return byte >= 0x20 && byte <= 0x7E;
    });
    if (!printableAscii) {
        return QStringLiteral("non-printable or non-ASCII byte in output for input %1")
            .arg(preview(input.toHex()));
    }
    const std::optional<QByteArray> value = readLuaStringLiteral(literal);
    if (!value) {
        return QStringLiteral("output %1 is not one closed string literal (input %2)")
            .arg(preview(literal), preview(input.toHex()));
    }
    if (*value != input) {
        return QStringLiteral("output %1 reads back as %2 instead of %3")
            .arg(preview(literal), preview(value->toHex()), preview(input.toHex()));
    }
    return {};
}

// Random byte strings. About half the bytes come from characters that matter to Lua's lexer,
// the rest from all 256 values.
QList<QByteArray> randomInputs(int count)
{
    constexpr std::string_view tricky = "\"\\\n\r\t\0'[]=-0123456789xuz{} "sv;
    // Fixed on purpose: every run tests the same inputs, so a failure can be reproduced.
    constexpr unsigned int seed = 20261217;
    // NOLINTNEXTLINE(bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp)
    std::mt19937 generator(seed);
    std::uniform_int_distribution<int> length(0, 64);
    std::uniform_int_distribution<int> anyByte(0, 255);
    std::uniform_int_distribution<std::size_t> trickyIndex(0, tricky.size() - 1);
    std::bernoulli_distribution pickTricky(0.5);

    QList<QByteArray> inputs;
    inputs.reserve(count);
    for (int n = 0; n < count; ++n) {
        QByteArray input;
        const int size = length(generator);
        for (int k = 0; k < size; ++k) {
            input += pickTricky(generator) ? tricky[trickyIndex(generator)]
                                           : static_cast<char>(anyByte(generator));
        }
        inputs.append(input);
    }
    return inputs;
}

// Long inputs. The schema format contract (docs/contracts/schema-format.md §5.2) allows string
// values of up to 4096 characters. The largest output it allows is that limit written with
// 4-byte UTF-8 characters: 16384 bytes, each escaped as \ddd, so the literal is four times the
// size of the input. Runs of '"' and '\' double in size, NUL bytes grow fourfold. One random input
// of 1 MiB goes far beyond the limit.
QList<QByteArray> longInputs()
{
    constexpr qsizetype contractMaxCharacters = 4096;
    constexpr std::string_view fourByteCharacter = "\xF0\x9F\x9A\x80"sv; // U+1F680

    QList<QByteArray> inputs;
    inputs.append(bytes(fourByteCharacter).repeated(contractMaxCharacters));
    inputs.append(QByteArray(contractMaxCharacters, '"'));
    inputs.append(QByteArray(contractMaxCharacters, '\\'));
    inputs.append(QByteArray(contractMaxCharacters, '\0'));

    constexpr qsizetype randomSize = 1'048'576; // 1 MiB
    // Fixed on purpose, like randomInputs().
    constexpr unsigned int seed = 20261218;
    // NOLINTNEXTLINE(bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp)
    std::mt19937 generator(seed);
    std::uniform_int_distribution<int> anyByte(0, 255);
    QByteArray random(randomSize, Qt::Uninitialized);
    for (char &c : random) {
        c = static_cast<char>(anyByte(generator));
    }
    inputs.append(random);
    return inputs;
}

QList<QByteArray> fixedInputs()
{
    QList<QByteArray> inputs;
    for (const KnownCase &known : knownCases) {
        inputs.append(bytes(known.input));
    }
    for (const AttackCase &attack : attackCases) {
        inputs.append(bytes(attack.input));
    }
    // Every single byte value on its own.
    for (int byte = 0; byte <= 255; ++byte) {
        inputs.append(QByteArray(1, static_cast<char>(byte)));
    }
    return inputs;
}

// Runs first in every Lua script the tests generate, so that code injected by a broken literal
// raises an error instead of acting on the machine that runs the tests. It replaces each
// standard function that could start a command, read, write or delete a file, read the
// environment, load code or end Lua early by one that raises an error, and removes the package
// and debug libraries, which can load native libraries (package.loadlib, package.searchers) or
// reach package again (debug.getregistry). The scripts need none of these: they only build
// strings and print them with io.write.
//
// The interpreter can be Lua 5.2 or later, or LuaJIT, since find_program also accepts a plain
// `lua` (Lua 5.1 does not know the -E option that runLua passes). loadstring, the old name of
// load, still exists in LuaJIT and in Lua 5.2 built with its compatibility options, and accepts
// precompiled chunks too; where it does not exist, the stub is just an unused global.
constexpr std::string_view luaGuard = R"lua(local function blocked(name)
  return function() error('injected code ran: ' .. name, 2) end
end
os.execute = blocked('os.execute')
os.exit = blocked('os.exit')
os.getenv = blocked('os.getenv')
os.remove = blocked('os.remove')
os.rename = blocked('os.rename')
os.tmpname = blocked('os.tmpname')
io.input = blocked('io.input')
io.lines = blocked('io.lines')
io.open = blocked('io.open')
io.output = blocked('io.output')
io.popen = blocked('io.popen')
io.tmpfile = blocked('io.tmpfile')
dofile = blocked('dofile')
load = blocked('load')
loadfile = blocked('loadfile')
loadstring = blocked('loadstring')
require = blocked('require')
package = nil
debug = nil
)lua";

struct GuardCase
{
    const char *call;
    const char *expectedError;
};

// Every call that luaGuard must stop. Written out separately from luaGuard on purpose, so a name
// misspelled in either list makes the test fail. The calls pass no arguments: if a function were
// not blocked, the real one would only complain about the missing argument or do nothing harmful
// (at worst os.tmpname leaves an empty temporary file), and the test would fail.
//
// For the two removed libraries, the expected text is the part of the "attempt to index a nil
// value" error that every supported Lua prints: Lua 5.3 and later say `(global 'package')`,
// Lua 5.2 and LuaJIT say `global 'package' (a nil value)`.
constexpr std::array guardCases{
    GuardCase{.call = "os.execute()", .expectedError = "injected code ran: os.execute"},
    GuardCase{.call = "os.exit()", .expectedError = "injected code ran: os.exit"},
    GuardCase{.call = "os.getenv()", .expectedError = "injected code ran: os.getenv"},
    GuardCase{.call = "os.remove()", .expectedError = "injected code ran: os.remove"},
    GuardCase{.call = "os.rename()", .expectedError = "injected code ran: os.rename"},
    GuardCase{.call = "os.tmpname()", .expectedError = "injected code ran: os.tmpname"},
    GuardCase{.call = "io.input()", .expectedError = "injected code ran: io.input"},
    GuardCase{.call = "io.lines()", .expectedError = "injected code ran: io.lines"},
    GuardCase{.call = "io.open()", .expectedError = "injected code ran: io.open"},
    GuardCase{.call = "io.output()", .expectedError = "injected code ran: io.output"},
    GuardCase{.call = "io.popen()", .expectedError = "injected code ran: io.popen"},
    GuardCase{.call = "io.tmpfile()", .expectedError = "injected code ran: io.tmpfile"},
    GuardCase{.call = "dofile()", .expectedError = "injected code ran: dofile"},
    GuardCase{.call = "load()", .expectedError = "injected code ran: load"},
    GuardCase{.call = "loadfile()", .expectedError = "injected code ran: loadfile"},
    GuardCase{.call = "loadstring()", .expectedError = "injected code ran: loadstring"},
    GuardCase{.call = "require()", .expectedError = "injected code ran: require"},
    GuardCase{.call = "package.loadlib()", .expectedError = "global 'package'"},
    GuardCase{.call = "package.searchers[3]()", .expectedError = "global 'package'"},
    GuardCase{.call = "debug.getregistry()", .expectedError = "global 'debug'"},
};

// One Lua chunk holding every literal, after luaGuard. Lua prints each value back as hex, one
// per line. If a value broke out of its string, Lua would fail to parse the chunk, or the
// injected code would raise an error instead of acting outside Lua.
QByteArray luaRoundTripScript(const QList<QByteArray> &inputs)
{
    QByteArray script = bytes(luaGuard);
    script += "local values = {\n";
    for (const QByteArray &input : inputs) {
        script += quote(input) + ",\n";
    }
    script +=
        "}\n"
        "for _, value in ipairs(values) do\n"
        "  local hex = value:gsub('.', function(c) return string.format('%02x', c:byte()) end)\n"
        "  io.write(hex, '\\n')\n"
        "end\n";
    return script;
}

struct LuaResult
{
    int exitCode = -1;
    QByteArray standardOutput;
    QByteArray standardError;
};

// Runs `script` with the Lua interpreter `lua`. Uses QVERIFY, so the caller must check
// QTest::currentTestFailed() afterwards.
void runLua(const QString &lua, const QByteArray &script, LuaResult &result)
{
    QTemporaryFile file;
    QVERIFY(file.open());
    QCOMPARE(file.write(script), script.size());
    QVERIFY(file.flush());

    // -E: ignore LUA_INIT and other environment variables. Arguments are passed as a list.
    // Standard input is empty, so nothing in the script can wait for input.
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.start(lua, {QStringLiteral("-E"), file.fileName()});
    QVERIFY2(process.waitForStarted(), qPrintable(QStringLiteral("could not start %1").arg(lua)));
    QVERIFY(process.waitForFinished(60000));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    result.exitCode = process.exitCode();
    result.standardOutput = process.readAllStandardOutput();
    result.standardError = process.readAllStandardError();
}

class TestLuaEscape : public QObject
{
    Q_OBJECT

  private slots:
    void knownInputs_data();
    void knownInputs();
    void attacksStayInsideTheString_data();
    void attacksStayInsideTheString();
    void everySingleByte();
    void everyPairOfBytes();
    void longInputsStayInsideTheString();
    void randomBytes();
    void luaGuardBlocksEveryWayOut_data();
    void luaGuardBlocksEveryWayOut();
    void luaReadsBackTheSameBytes();
};

void TestLuaEscape::knownInputs_data()
{
    QTest::addColumn<QByteArray>("input");
    QTest::addColumn<QByteArray>("expected");
    for (const KnownCase &known : knownCases) {
        QTest::newRow(known.name) << bytes(known.input) << bytes(known.expected);
    }
}

void TestLuaEscape::knownInputs()
{
    QFETCH(const QByteArray, input);
    QFETCH(const QByteArray, expected);

    QCOMPARE(quote(input), expected);
    const QString error = checkGuarantees(input);
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

void TestLuaEscape::attacksStayInsideTheString_data()
{
    QTest::addColumn<QByteArray>("input");
    for (const AttackCase &attack : attackCases) {
        QTest::newRow(attack.name) << bytes(attack.input);
    }
}

void TestLuaEscape::attacksStayInsideTheString()
{
    QFETCH(const QByteArray, input);

    const QString error = checkGuarantees(input);
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

void TestLuaEscape::everySingleByte()
{
    for (int byte = 0; byte <= 255; ++byte) {
        const QString error = checkGuarantees(QByteArray(1, static_cast<char>(byte)));
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }
}

// Every byte followed by every byte (65536 inputs), so an escape that absorbs or hides the byte
// after it is caught for every combination, not only for the ones the random inputs happen to hit.
void TestLuaEscape::everyPairOfBytes()
{
    QByteArray input(2, Qt::Uninitialized);
    for (int first = 0; first <= 255; ++first) {
        for (int second = 0; second <= 255; ++second) {
            input[0] = static_cast<char>(first);
            input[1] = static_cast<char>(second);
            const QString error = checkGuarantees(input);
            QVERIFY2(error.isEmpty(), qPrintable(error));
        }
    }
}

void TestLuaEscape::longInputsStayInsideTheString()
{
    const QList<QByteArray> inputs = longInputs();
    for (const QByteArray &input : inputs) {
        const QString error = checkGuarantees(input);
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }
    // The contract's largest case: every one of the 16384 bytes becomes four characters.
    const QByteArray &largest = inputs.front();
    QCOMPARE(quote(largest).size(), (largest.size() * 4) + 2);
}

void TestLuaEscape::randomBytes()
{
    const QList<QByteArray> inputs = randomInputs(5000);
    for (const QByteArray &input : inputs) {
        const QString error = checkGuarantees(input);
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }
}

void TestLuaEscape::luaGuardBlocksEveryWayOut_data()
{
    QTest::addColumn<QByteArray>("call");
    QTest::addColumn<QByteArray>("expectedError");
    for (const GuardCase &guardCase : guardCases) {
        QTest::newRow(guardCase.call)
            << QByteArray(guardCase.call) << QByteArray(guardCase.expectedError);
    }
}

void TestLuaEscape::luaGuardBlocksEveryWayOut()
{
    QFETCH(const QByteArray, call);
    QFETCH(const QByteArray, expectedError);

    const QString lua = qEnvironmentVariable("HYPRCONFIG_TEST_LUA");
    if (lua.isEmpty()) {
        QSKIP("No Lua interpreter configured (HYPRCONFIG_TEST_LUA is not set)");
    }

    LuaResult result;
    runLua(lua, bytes(luaGuard) + call + '\n', result);
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY2(result.exitCode != 0, "the call did not raise an error");
    QVERIFY2(result.standardError.contains(expectedError), result.standardError.constData());
}

void TestLuaEscape::luaReadsBackTheSameBytes()
{
    const QString lua = qEnvironmentVariable("HYPRCONFIG_TEST_LUA");
    if (lua.isEmpty()) {
        QSKIP("No Lua interpreter configured (HYPRCONFIG_TEST_LUA is not set)");
    }

    QList<QByteArray> inputs = fixedInputs();
    inputs.append(longInputs());
    inputs.append(randomInputs(1000));

    LuaResult result;
    runLua(lua, luaRoundTripScript(inputs), result);
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY2(result.exitCode == 0, result.standardError.constData());

    QList<QByteArray> lines = result.standardOutput.split('\n');
    QCOMPARE(lines.takeLast(), QByteArray()); // output ends with a newline
    QCOMPARE(lines.size(), inputs.size());
    for (qsizetype i = 0; i < inputs.size(); ++i) {
        QCOMPARE(lines.at(i), inputs.at(i).toHex());
    }
}

} // namespace

QTEST_GUILESS_MAIN(TestLuaEscape)

#include "tst_luaescape.moc"

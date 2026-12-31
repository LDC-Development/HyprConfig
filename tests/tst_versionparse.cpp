// Tests for reading version output and choosing a schema file (core/versiondetect.h,
// core/schemachoice.h). Pure functions only: no process is started and no file is touched.
// Starting the version programs is tested in tst_versiondetect.cpp.

#include "core/schemachoice.h"
#include "core/schemasyntax.h"
#include "core/versiondetect.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <QByteArray>
#include <QTest>
#include <string>
#include <string_view>
#include <vector>

using namespace hyprconfig::core;
using namespace hyprconfig::core::version;
using namespace std::string_view_literals;
using schema::Version;

namespace {

// Printable form of a test input for failure messages.
QByteArray show(std::string_view text)
{
    return QByteArray(text.data(), static_cast<qsizetype>(text.size())).toPercentEncoding();
}

constexpr Version v(std::uint32_t major, std::uint32_t minor, std::uint32_t patch)
{
    return Version{.major = major, .minor = minor, .patch = patch};
}

std::optional<schema::VersionRange> range(Version min, std::optional<Version> max)
{
    return schema::makeVersionRange(min, max);
}

Result detected(Version version)
{
    Result result;
    result.failure = Failure::None;
    result.version = version;
    result.reported = "test";
    return result;
}

struct ReportedCase
{
    std::string_view text;
    std::optional<Version> expected;
};

struct OutputCase
{
    const char *name;
    std::string_view output;
    bool valid;
    std::string_view reported;
};

// Checks one parser against a table of outputs.
template <typename Parser> void checkOutputs(Parser parser, const std::vector<OutputCase> &cases)
{
    for (const OutputCase &c : cases) {
        const Result result = parser(c.output);
        QVERIFY2(result.failure == (c.valid ? Failure::None : Failure::NotDetected), c.name);
        QVERIFY2(result.version.has_value() == c.valid, c.name);
        QVERIFY2(show(result.reported) == show(c.reported), c.name);
    }
}

class TestVersionParse : public QObject
{
    Q_OBJECT

  private slots:
    void versionFromReported();
    void hyprctlVersion();
    void caelestiaVersion();
    void caelestiaDistributor();
    void caelestiaVersionFile();
    void caelestiaVersionFileDistributor();
    void chooseReasonsComeFirst();
    void hyprctlStatus();
    void chooseByRange();
    void newerThanEveryRangeIsUntested();
    void overlappingRangesDoNotDependOnOrder();
};

void TestVersionParse::versionFromReported()
{
    const std::vector<ReportedCase> cases = {
        {.text = "0.56.2", .expected = v(0, 56, 2)},
        {.text = "2.6.0", .expected = v(2, 6, 0)},
        {.text = "0.57.0-rc1", .expected = v(0, 57, 0)},
        {.text = "2.6.0+local", .expected = v(2, 6, 0)},
        {.text = "0.56.2-12-gabc", .expected = v(0, 56, 2)},
        {.text = "4294967295.0.0", .expected = v(4294967295U, 0, 0)},

        {.text = "", .expected = std::nullopt},
        {.text = "v0.56.2", .expected = std::nullopt},
        {.text = "0.56", .expected = std::nullopt},
        {.text = "0.56.2.1", .expected = std::nullopt},
        {.text = "0.056.2", .expected = std::nullopt},
        {.text = "0.56.2-", .expected = std::nullopt},
        {.text = "0.56.2+", .expected = std::nullopt},
        {.text = "-0.56.2", .expected = std::nullopt},
        {.text = "0.56.2rc1", .expected = std::nullopt},
        {.text = "0.56.2 ", .expected = std::nullopt},
        {.text = "0.56.2\n", .expected = std::nullopt},
        {.text = "4294967296.0.0", .expected = std::nullopt},
        {.text = "0.56.2\0"sv, .expected = std::nullopt},
        {.text = "unknown", .expected = std::nullopt},
    };
    for (const ReportedCase &c : cases) {
        QVERIFY2(version::versionFromReported(c.text) == c.expected, show(c.text).constData());
    }
}

void TestVersionParse::hyprctlVersion()
{
    const std::string tooLong = R"({"version":"0.56.2-)" + std::string(200, 'a') + R"("})";
    // Not raw strings: moc misreads a backslash escape inside a raw string. Both are JSON
    // escapes, so the parsed string holds a newline or an ESC.
    const std::string_view withNewline =
        "{\"version\":\"0.56.2\\n\"}"; // NOLINT(modernize-raw-string-literal)
    const std::string_view withEscape =
        "{\"version\":\"\\u001b[31m0.56.2\"}"; // NOLINT(modernize-raw-string-literal)

    checkOutputs(
        parseHyprctlVersion,
        {
            // Shaped like Hyprland 0.56.2's `hyprctl -j version`, with made-up values.
            {
                .name = "full",
                .output = R"({"branch": "", "commit": "0000000", "version": "0.56.2",
                          "dirty": false, "commit_message": "made up", "commit_date": "",
                          "tag": "v0.56.2-3-g0000000", "commits": "1", "flags": []})"
                          "\n",
                .valid = true,
                .reported = "0.56.2",
            },
            {
                .name = "only version",
                .output = R"({"version":"0.57.1"})",
                .valid = true,
                .reported = "0.57.1",
            },
            {
                .name = "suffix",
                .output = R"({"version":"0.57.0-rc1"})",
                .valid = true,
                .reported = "0.57.0-rc1",
            },

            {
                .name = "not a version, kept for display",
                .output = R"({"version":"unknown"})",
                .valid = false,
                .reported = "unknown",
            },
            {.name = "empty output", .output = "", .valid = false, .reported = ""},
            {
                .name = "plain text mode",
                .output = "Hyprland 0.56.2 built from branch  at commit 0000000  (x).\n",
                .valid = false,
                .reported = "",
            },
            {
                .name = "not running",
                .output = "HYPRLAND_INSTANCE_SIGNATURE not set!\n",
                .valid = false,
                .reported = "",
            },
            {.name = "array", .output = R"(["0.56.2"])", .valid = false, .reported = ""},
            {
                .name = "no version",
                .output = R"({"tag":"v0.56.2"})",
                .valid = false,
                .reported = "",
            },
            {
                .name = "version is a number",
                .output = R"({"version":0.56})",
                .valid = false,
                .reported = "",
            },
            {
                .name = "duplicate key",
                .output = R"({"version":"0.56.2","version":"9.9.9"})",
                .valid = false,
                .reported = "",
            },
            {
                .name = "trailing text",
                .output = R"({"version":"0.56.2"} x)",
                .valid = false,
                .reported = "",
            },
            {.name = "control character", .output = withNewline, .valid = false, .reported = ""},
            {.name = "escape sequence", .output = withEscape, .valid = false, .reported = ""},
            {
                .name = "non-ASCII",
                .output = R"({"version":"0.56.2é"})",
                .valid = false,
                .reported = "",
            },
            {.name = "too long", .output = tooLong, .valid = false, .reported = ""},
            {
                .name = "too deep",
                .output = R"({"version":"0.56.2","a":[[[[1]]]]})",
                .valid = false,
                .reported = "",
            },
        });
}

void TestVersionParse::caelestiaDistributor()
{
    struct Case
    {
        const char *name;
        std::string_view afterVersion;
        std::string_view expected;
    };
    const std::string tooLong = "rev\n" + std::string(129, 'a') + "\n";
    const std::vector<Case> cases = {
        {
            .name = "git build",
            .afterVersion = "rev\nAUR (package: caelestia-shell-git)\n",
            .expected = "AUR (package: caelestia-shell-git)",
        },
        {.name = "unset", .afterVersion = "\nUnset\n", .expected = "Unset"},
        {.name = "more lines", .afterVersion = "rev\nUnset\nmore\n", .expected = "Unset"},
        {.name = "no lines", .afterVersion = "", .expected = ""},
        {.name = "revision only", .afterVersion = "rev\n", .expected = ""},
        {.name = "empty line", .afterVersion = "rev\n\n", .expected = ""},
        {.name = "cut short", .afterVersion = "rev\nAUR (pack", .expected = ""},
        {.name = "escape sequence", .afterVersion = "rev\n\x1b[2JAUR\n", .expected = ""},
        {.name = "not ASCII", .afterVersion = "rev\nAUR \xc3\xa9\n", .expected = ""},
        {.name = "too long", .afterVersion = tooLong, .expected = ""},
    };
    for (const Case &c : cases) {
        const std::string output = "caelestia-shell\n2.6.0\n" + std::string(c.afterVersion);
        const Result result = parseCaelestiaVersion(output);
        // Whatever these lines say, the version is still found.
        QVERIFY2(result.failure == Failure::None, c.name);
        QVERIFY2(result.version == v(2, 6, 0), c.name);
        QVERIFY2(show(result.distributor) == show(c.expected), c.name);
    }
}

void TestVersionParse::caelestiaVersion()
{
    checkOutputs(
        parseCaelestiaVersion,
        {
            {
                .name = "AUR package",
                .output = "caelestia-shell\n2.6.0\n0000000000000000000000000000000000000000\n"
                          "AUR (package: caelestia-shell)\n",
                .valid = true,
                .reported = "2.6.0",
            },
            {
                .name = "only two lines",
                .output = "caelestia-shell\n2.6.1\n",
                .valid = true,
                .reported = "2.6.1",
            },

            {.name = "empty", .output = "", .valid = false, .reported = ""},
            {
                .name = "other project",
                .output = "other-shell\n2.6.0\nrev\nUnset\n",
                .valid = false,
                .reported = "",
            },
            {
                .name = "short form",
                .output = "caelestia-shell 2.6.0, revision 0000000, distributed by: Unset\n",
                .valid = false,
                .reported = "",
            },
            {
                .name = "labelled form",
                .output = "Project: caelestia-shell\nVersion: 2.6.0\n",
                .valid = false,
                .reported = "",
            },
            {
                .name = "no newline after version",
                .output = "caelestia-shell\n2.6.0",
                .valid = false,
                .reported = "",
            },
            {
                .name = "CRLF",
                .output = "caelestia-shell\r\n2.6.0\r\n",
                .valid = false,
                .reported = "",
            },
            {
                .name = "leading v kept for display",
                .output = "caelestia-shell\nv2.6.0\n",
                .valid = false,
                .reported = "v2.6.0",
            },
            {
                .name = "escape sequence",
                .output = "caelestia-shell\n\x1b[2J2.6.0\n",
                .valid = false,
                .reported = "",
            },
        });
}

void TestVersionParse::caelestiaVersionFile()
{
    checkOutputs(
        parseCaelestiaVersionFile,
        {
            {
                .name = "AUR package",
                .output = "[Component]\nVersion=2.7.0\n"
                          "Distributor=AUR (package: caelestia-shell)\n"
                          "GitRevision=0000000000000000000000000000000000000000\n",
                .valid = true,
                .reported = "2.7.0",
            },
            {
                .name = "only the version",
                .output = "[Component]\nVersion=2.7.0\n",
                .valid = true,
                .reported = "2.7.0",
            },
            {
                .name = "other lines and sections",
                .output = "; note\nVersion=1.0.0\n[Other]\nVersion=1.1.0\n\n[Component]\nName=x\n"
                          "Version=2.7.0\n[Last]\nVersion=1.2.0\n",
                .valid = true,
                .reported = "2.7.0",
            },

            {.name = "empty", .output = "", .valid = false, .reported = ""},
            {
                .name = "no section",
                .output = "Version=2.7.0\n",
                .valid = false,
                .reported = "",
            },
            {
                .name = "other section",
                .output = "[Components]\nVersion=2.7.0\n",
                .valid = false,
                .reported = "",
            },
            {
                .name = "no version",
                .output = "[Component]\nDistributor=Unset\n",
                .valid = false,
                .reported = "",
            },
            {
                .name = "empty version",
                .output = "[Component]\nVersion=\n",
                .valid = false,
                .reported = "",
            },
            {
                .name = "two versions",
                .output = "[Component]\nVersion=2.7.0\nVersion=2.8.0\n",
                .valid = false,
                .reported = "",
            },
            {
                .name = "cut short",
                .output = "[Component]\nVersion=2.7.1",
                .valid = false,
                .reported = "",
            },
            {
                .name = "CRLF",
                .output = "[Component]\r\nVersion=2.7.0\r\n",
                .valid = false,
                .reported = "",
            },
            {
                .name = "leading v kept for display",
                .output = "[Component]\nVersion=v2.7.0\n",
                .valid = false,
                .reported = "v2.7.0",
            },
            {
                .name = "escape sequence",
                .output = "[Component]\nVersion=\x1b[2J2.7.0\n",
                .valid = false,
                .reported = "",
            },
        });
}

void TestVersionParse::caelestiaVersionFileDistributor()
{
    struct Case
    {
        const char *name;
        std::string_view line;
        std::string_view expected;
    };
    const std::string tooLong = "Distributor=" + std::string(129, 'a') + "\n";
    const std::vector<Case> cases = {
        {
            .name = "git build",
            .line = "Distributor=AUR (package: caelestia-shell-git)\n",
            .expected = "AUR (package: caelestia-shell-git)",
        },
        {.name = "missing", .line = "", .expected = ""},
        {.name = "empty", .line = "Distributor=\n", .expected = ""},
        {.name = "cut short", .line = "Distributor=AUR (pack", .expected = ""},
        {.name = "escape sequence", .line = "Distributor=\x1b[2JAUR\n", .expected = ""},
        {.name = "not ASCII", .line = "Distributor=AUR \xc3\xa9\n", .expected = ""},
        {.name = "too long", .line = tooLong, .expected = ""},
    };
    for (const Case &c : cases) {
        const std::string text = "[Component]\nVersion=2.7.0\n" + std::string(c.line);
        const Result result = parseCaelestiaVersionFile(text);
        // Whatever this line says, the version is still found.
        QVERIFY2(result.version == v(2, 7, 0), c.name);
        QVERIFY2(show(result.distributor) == show(c.expected), c.name);
    }
}

void TestVersionParse::chooseReasonsComeFirst()
{
    const auto r = range(v(0, 56, 0), v(0, 57, 0));
    if (!r) {
        QFAIL("bad test range");
    }
    const std::vector<schema::VersionRange> ranges = {*r};

    Result notInstalled;
    notInstalled.failure = Failure::NotInstalled;
    SchemaChoice choice = chooseSchema(notInstalled, ranges);
    QCOMPARE(choice.state, VersionState::Unsupported);
    QCOMPARE(choice.reason, UnsupportedReason::NotInstalled);
    QVERIFY(!choice.index);
    // Not installed wins over having no schema.
    QCOMPARE(chooseSchema(notInstalled, {}).reason, UnsupportedReason::NotInstalled);

    Result notDetected;
    notDetected.failure = Failure::NotDetected;
    notDetected.reported = "unknown";
    choice = chooseSchema(notDetected, ranges);
    QCOMPARE(choice.state, VersionState::Unsupported);
    QCOMPARE(choice.reason, UnsupportedReason::NotDetected);
    QCOMPARE(chooseSchema(notDetected, {}).reason, UnsupportedReason::NotDetected);

    // A result that claims success without a version is not trusted.
    Result noVersion;
    noVersion.failure = Failure::None;
    QCOMPARE(chooseSchema(noVersion, ranges).reason, UnsupportedReason::NotDetected);

    choice = chooseSchema(detected(v(0, 56, 2)), {});
    QCOMPARE(choice.state, VersionState::Unsupported);
    QCOMPARE(choice.reason, UnsupportedReason::NoSchema);
    QVERIFY(!choice.index);

    // The old configuration format comes after everything about the version.
    Result old = detected(v(0, 56, 2));
    old.oldConfigFormat = true;
    choice = chooseSchema(old, ranges);
    QCOMPARE(choice.state, VersionState::Unsupported);
    QCOMPARE(choice.reason, UnsupportedReason::OldConfigFormat);
    QVERIFY(!choice.index);
    QCOMPARE(chooseSchema(old, {}).reason, UnsupportedReason::NoSchema);
    old.version = v(0, 57, 0); // untested
    QCOMPARE(chooseSchema(old, ranges).reason, UnsupportedReason::OldConfigFormat);
    old.version = v(0, 55, 0);
    QCOMPARE(chooseSchema(old, ranges).reason, UnsupportedReason::TooOld);
}

void TestVersionParse::hyprctlStatus()
{
    const auto says = [](std::string_view provider) {
        return "\n{\n    \"configProvider\": \"" + std::string(provider) +
               "\",\n    \"backend\": \"drm\"\n}\n\n";
    };
    QVERIFY(saysOldConfigFormat(says("hyprlang")));
    QVERIFY(!saysOldConfigFormat(says("lua")));
    for (const char *other : {
             "",
             "unknown request\n",
             "configProvider: hyprlang",
             "{}",
             R"(["hyprlang"])",
             R"({"configProvider": ["hyprlang"]})",
             R"({"provider": "hyprlang"})",
             R"({"configProvider": "hyprlang", "configProvider": "lua"})",
             R"({"configProvider": "Hyprlang"})",
             R"({"configProvider": "hyprlang")",
         }) {
        QVERIFY2(!saysOldConfigFormat(other), other);
    }
}

void TestVersionParse::chooseByRange()
{
    // Listed out of order on purpose, with a gap at [0.58.0, 0.60.0).
    const auto r0 = range(v(0, 57, 0), v(0, 58, 0));
    const auto r1 = range(v(0, 56, 0), v(0, 57, 0));
    const auto r2 = range(v(0, 60, 0), std::nullopt);
    if (!r0 || !r1 || !r2) {
        QFAIL("bad test range");
    }
    const std::vector<schema::VersionRange> ranges = {*r0, *r1, *r2};

    struct Case
    {
        const char *name;
        Version version;
        VersionState state;
        std::optional<std::size_t> index;
    };
    const std::vector<Case> cases = {
        {.name = "min of a file", .version = v(0, 56, 0), .state = VersionState::Exact, .index = 1},
        {.name = "inside a file", .version = v(0, 56, 2), .state = VersionState::Exact, .index = 1},
        {
            .name = "max is excluded",
            .version = v(0, 57, 0),
            .state = VersionState::Exact,
            .index = 0,
        },
        {
            .name = "last before max",
            .version = v(0, 57, 4294967295U),
            .state = VersionState::Exact,
            .index = 0,
        },
        {.name = "open range", .version = v(0, 60, 0), .state = VersionState::Exact, .index = 2},
        {
            .name = "far in open range",
            .version = v(9, 0, 0),
            .state = VersionState::Exact,
            .index = 2,
        },
        {.name = "gap start", .version = v(0, 58, 0), .state = VersionState::Untested, .index = 0},
        {.name = "in gap", .version = v(0, 59, 9), .state = VersionState::Untested, .index = 0},
        {
            .name = "too old",
            .version = v(0, 55, 9),
            .state = VersionState::Unsupported,
            .index = std::nullopt,
        },
        {
            .name = "zero",
            .version = v(0, 0, 0),
            .state = VersionState::Unsupported,
            .index = std::nullopt,
        },
    };
    for (const Case &c : cases) {
        const SchemaChoice choice = chooseSchema(detected(c.version), ranges);
        QVERIFY2(choice.state == c.state, c.name);
        QVERIFY2(choice.index == c.index, c.name);
        const UnsupportedReason reason =
            c.index ? UnsupportedReason::None : UnsupportedReason::TooOld;
        QVERIFY2(choice.reason == reason, c.name);
    }
}

void TestVersionParse::newerThanEveryRangeIsUntested()
{
    const auto r0 = range(v(0, 56, 0), v(0, 57, 0));
    const auto r1 = range(v(0, 57, 0), v(0, 58, 0));
    if (!r0 || !r1) {
        QFAIL("bad test range");
    }
    const std::vector<schema::VersionRange> ranges = {*r0, *r1};
    const SchemaChoice choice = chooseSchema(detected(v(1, 0, 0)), ranges);
    QCOMPARE(choice.state, VersionState::Untested);
    QCOMPARE(choice.index, std::optional<std::size_t>(1));
}

void TestVersionParse::overlappingRangesDoNotDependOnOrder()
{
    // Not allowed in shipped schemas, but the choice must still be stable.
    const auto wide = range(v(0, 50, 0), v(1, 0, 0));
    const auto narrow = range(v(0, 56, 0), v(0, 57, 0));
    if (!wide || !narrow) {
        QFAIL("bad test range");
    }
    const std::vector<schema::VersionRange> forward = {*wide, *narrow};
    const std::vector<schema::VersionRange> backward = {*narrow, *wide};
    const std::vector<schema::VersionRange> same = {*narrow, *narrow};

    SchemaChoice choice = chooseSchema(detected(v(0, 56, 2)), forward);
    QCOMPARE(choice.state, VersionState::Exact);
    QCOMPARE(choice.index, std::optional<std::size_t>(1));
    choice = chooseSchema(detected(v(0, 56, 2)), backward);
    QCOMPARE(choice.state, VersionState::Exact);
    QCOMPARE(choice.index, std::optional<std::size_t>(0));
    choice = chooseSchema(detected(v(0, 56, 2)), same);
    QCOMPARE(choice.index, std::optional<std::size_t>(0));
}

} // namespace

QTEST_GUILESS_MAIN(TestVersionParse)

#include "tst_versionparse.moc"

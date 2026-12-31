// Tests for asking Hyprland for its monitors (modules/hyprland/monitorreader.h). They run the fake
// hyprctl of tests/fakes/fake_version_program.cpp, which knows only `-j monitors all` and never
// contacts Hyprland.

#include "core/monitors.h"
#include "modules/hyprland/monitorreader.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>
#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QString>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>
#include <QTest>
#include <string>
#include <string_view>
#include <vector>

using namespace hyprconfig;
using core::ConnectedMonitor;
using core::ConnectedMonitors;
using modules::hyprland::MonitorReader;
using modules::hyprland::parseMonitors;
using Texts = std::vector<std::string>;

namespace {

// As Hyprland prints one (0.56.2 and 0.57.2), with most of what the app doesn't read left out.
std::string monitor(std::string_view name, std::string_view place,
                    std::string_view look = R"("scale": 1, "transform": 0)")
{
    return R"({ "id": 0, "name": ")" + std::string(name) + R"(", "description": "Some Screen",
        "refreshRate": 143.97300, "activeWorkspace": { "id": 1, "name": "1" },
        "reserved": [0, 40, 0, 0], "focused": true, "mirrorOf": "none",
        "availableModes": ["2560x1440@143.97Hz","1920x1080@60.00Hz"], )" +
           std::string(place) + ", " + std::string(look) + " }";
}

constexpr std::string_view kFullHd = R"("width": 1920, "height": 1080, "x": 0, "y": 0)";

// "DP-1 1920x1080 at 0,0 | …", or "unknown".
std::string shown(const ConnectedMonitors &monitors)
{
    if (!monitors.has_value()) {
        return "unknown";
    }
    std::string text;
    for (const ConnectedMonitor &one : *monitors) {
        text += (text.empty() ? "" : " | ") + one.name + ' ' + std::to_string(one.width) + 'x' +
                std::to_string(one.height) + " at " + std::to_string(one.x) + ',' +
                std::to_string(one.y);
    }
    return text;
}

std::string parsed(const std::string &items)
{
    return shown(parseMonitors('[' + items + ']'));
}

// With ' in place of ", which moc does not always read well in raw strings.
std::string quoted(std::string text)
{
    std::ranges::replace(text, '\'', '"');
    return text;
}

// One monitor with these members, and what the app needs besides them.
std::string monitorsWith(const std::string &members)
{
    const std::string name =
        members.find("\"name\"") == std::string::npos ? "'name': 'DP-1', " : "";
    return "[{" + quoted(name + "'scale': 1, 'transform': 0, ") + std::string(kFullHd) + ", " +
           members + "}]";
}

// The one monitor in the answer, or one without a name.
ConnectedMonitor theOne(const std::string &output)
{
    const ConnectedMonitors found = parseMonitors(output);
    return found.has_value() && found->size() == 1 ? found->front() : ConnectedMonitor();
}

class TestMonitorReader : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_home;
    std::string m_hyprctl;

    void writeHomeFile(const char *name, const std::string &content) const
    {
        QFile file(
            m_home->filePath(QStringLiteral("fake_hyprctl_monitors.") + QString::fromLatin1(name)));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write(content.data(), static_cast<qint64>(content.size())),
                 static_cast<qint64>(content.size()));
    }

    // The arguments of every call of the fake, one line for each call.
    [[nodiscard]] QByteArray calls() const
    {
        QFile file(m_home->filePath(QStringLiteral("fake_hyprctl_monitors.calls")));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

  private slots:
    void init()
    {
        m_home = std::make_unique<QTemporaryDir>();
        QVERIFY(m_home->isValid());
        qputenv("HOME", QFile::encodeName(m_home->path()));
        m_hyprctl = qgetenv("HYPRCONFIG_TEST_HYPRCTL").toStdString();
        QVERIFY2(!m_hyprctl.empty(), "run this test with ctest");
    }

    void theMonitors()
    {
        QCOMPARE(parsed(""), std::string());
        QCOMPARE(parsed(monitor("DP-1", R"("width": 2560, "height": 1440, "x": -2560, "y": 180)") +
                        "," + monitor("eDP-1", kFullHd)),
                 "DP-1 2560x1440 at -2560,180 | eDP-1 1920x1080 at 0,0");
        // A name that no option can use is still a monitor.
        QCOMPARE(parsed(monitor("a\\\"b", kFullHd)), "a\"b 1920x1080 at 0,0");
        QCOMPARE(parsed(monitor("a/b", kFullHd)), "a/b 1920x1080 at 0,0");
    }

    void scaleAndRotation_data()
    {
        QTest::addColumn<std::string>("pixels");
        QTest::addColumn<std::string>("look");
        QTest::addColumn<std::string>("size");

        const auto row = [](const char *name, const char *pixels, const char *look,
                            const char *size) {
            QTest::newRow(name) << std::string(pixels) << std::string(look) << std::string(size);
        };
        const char *const uhd = R"("width": 3840, "height": 2160)";
        const char *const qhd = R"("width": 2560, "height": 1440)";
        row("twice", uhd, R"("scale": 2, "transform": 0)", "1920x1080");
        row("a quarter more", qhd, R"("scale": 1.25, "transform": 0)", "2048x1152");
        // The scale is a float, and prints as one.
        row("two thirds more", qhd, R"("scale": 1.6666666, "transform": 0)", "1536x864");
        row("smaller", qhd, R"("scale": 0.5, "transform": 0)", "5120x2880");
        row("a quarter turn", uhd, R"("scale": 2, "transform": 1)", "1080x1920");
        row("a half turn", uhd, R"("scale": 2, "transform": 2)", "1920x1080");
        row("mirrored", uhd, R"("scale": 2, "transform": 4)", "1920x1080");
        row("mirrored and turned", uhd, R"("scale": 2, "transform": 7)", "1080x1920");
    }

    void scaleAndRotation()
    {
        QFETCH(const std::string, pixels);
        QFETCH(const std::string, look);
        QFETCH(const std::string, size);
        QCOMPARE(parsed(monitor("DP-1", pixels + R"(, "x": 5, "y": 6)", look)),
                 "DP-1 " + size + " at 5,6");
    }

    void whatIsNotExpected_data()
    {
        QTest::addColumn<std::string>("output");

        const auto row = [](const char *name, const std::string &output) {
            QTest::newRow(name) << output;
        };
        const auto one = [](std::string_view place,
                            std::string_view look = R"("scale": 1, "transform": 0)") {
            return '[' + monitor("DP-1", place, look) + ']';
        };
        row("nothing", "");
        row("another answer", "HYPRLAND_INSTANCE_SIGNATURE not set!");
        row("no list", monitor("DP-1", kFullHd));
        row("no monitor", "[1]");
        row("half of it", '[' + monitor("DP-1", kFullHd));
        row("no name",
            R"([{"width": 1, "height": 1, "x": 0, "y": 0, "scale": 1, "transform": 0}])");
        row("an empty name", '[' + monitor("", kFullHd) + ']');
        row("a long name", '[' + monitor(std::string(257, 'a'), kFullHd) + ']');
        row("a name twice", '[' + monitor("DP-1", kFullHd) + ',' + monitor("DP-1", kFullHd) + ']');
        row("a name that is not UTF-8", '[' + monitor("\xFF", kFullHd) + ']');
        row("no size", one(R"("x": 0, "y": 0)"));
        row("an empty size", one(R"("width": 0, "height": 1080, "x": 0, "y": 0)"));
        row("a size that is text", one(R"("width": "1", "height": 1080, "x": 0, "y": 0)"));
        row("a place too far away", one(R"("width": 1, "height": 1, "x": 9999999999, "y": 0)"));
        row("a place between pixels", one(R"("width": 1, "height": 1, "x": 0.5, "y": 0)"));
        row("no scale", one(kFullHd, R"("transform": 0)"));
        row("a scale of 0", one(kFullHd, R"("scale": 0, "transform": 0)"));
        row("a negative scale", one(kFullHd, R"("scale": -1, "transform": 0)"));
        row("a scale that is text", one(kFullHd, R"("scale": "1", "transform": 0)"));
        row("an unknown rotation", one(kFullHd, R"("scale": 1, "transform": 8)"));

        std::string many;
        for (int i = 0; i < 65; ++i) {
            many += (many.empty() ? "" : ",") + monitor("DP-" + std::to_string(i), kFullHd);
        }
        row("too many", '[' + many + ']');
    }

    // Then nothing of it is used.
    void whatIsNotExpected()
    {
        QFETCH(const std::string, output);
        QCOMPARE(shown(parseMonitors(output)), "unknown");
    }

    // What each monitor can do, and what it does now.
    void theModes()
    {
        const ConnectedMonitor one =
            theOne('[' +
                   monitor("DP-1", R"("width": 2560, "height": 1440, "x": 0, "y": 0)",
                           R"("scale": 1.25, "transform": 3)") +
                   ']');
        QCOMPARE(one.description, "Some Screen");
        QVERIFY(one.turnedOn);
        QCOMPARE(one.modes, (Texts{"2560x1440@143.97", "1920x1080@60.00"}));
        QCOMPARE(one.mode, "2560x1440@143.97"); // of the screen itself, whatever the scale
        QCOMPARE(one.scale, 1.25);
        QCOMPARE(one.rotation, 3);
        QCOMPARE(one.mirrorOf, "");
    }

    void whichModes_data()
    {
        QTest::addColumn<std::string>("members");
        QTest::addColumn<Texts>("modes");
        QTest::addColumn<std::string>("mode"); // the size in use is 1920x1080

        const auto row = [](const char *name, const char *members, const Texts &modes,
                            const char *mode) {
            QTest::newRow(name) << quoted(members) << modes << std::string(mode);
        };
        row("each once",
            "'refreshRate': 60.00000, 'availableModes': "
            "['1920x1080@60.00Hz','1280x720@59.94Hz','1920x1080@60.00Hz']",
            {"1920x1080@60.00", "1280x720@59.94"}, "1920x1080@60.00");
        row("rounded the other way",
            "'refreshRate': 59.95100, 'availableModes': ['1920x1080@59.94Hz','1920x1080@60.00Hz']",
            {"1920x1080@59.94", "1920x1080@60.00"}, "1920x1080@59.94");
        row("not in the list", "'refreshRate': 75.02600, 'availableModes': ['1920x1080@60.00Hz']",
            {"1920x1080@60.00"}, "1920x1080@75.03");
        row("no list", "'refreshRate': 60.00000", {}, "1920x1080@60.00");
        row("a list of something else", "'refreshRate': 60.00000, 'availableModes': {'a': 1}", {},
            "1920x1080@60.00");
        row("no rate", "'refreshRate': 0.00000, 'availableModes': ['1920x1080@60.00Hz']",
            {"1920x1080@60.00"}, "");
        row("a rate that is text", "'refreshRate': '60', 'availableModes': ['1920x1080@60.00Hz']",
            {"1920x1080@60.00"}, "");
        row("what is no mode",
            "'refreshRate': 60.00000, 'availableModes': ['1920x1080@60.00', '1920x1080Hz', "
            "'x1080@60.00Hz', '01920x1080@60.00Hz', '1920x1080@60.00Hz; exit', "
            "'123456x1080@60.00Hz', '', 5, null, '1920x1080@60.0000Hz', '-1920x1080@60.00Hz']",
            {}, "1920x1080@60.00");
    }

    void whichModes()
    {
        QFETCH(const std::string, members);
        QFETCH(const Texts, modes);
        QFETCH(const std::string, mode);
        const ConnectedMonitor one = theOne(monitorsWith(members));
        QCOMPARE(one.modes, modes);
        QCOMPARE(one.mode, mode);
    }

    // It has its modes, but no place: Hyprland still tells the one from before.
    void aMonitorThatIsTurnedOff()
    {
        ConnectedMonitor expected;
        expected.name = "DP-1";
        expected.description = "Off";
        expected.modes = {"1920x1080@60.00"};
        expected.turnedOn = false;
        const std::string off = quoted("[{'id': 3, 'name': 'DP-1', 'description': 'Off', "
                                       "'disabled': true, 'mirrorOf': '3', 'refreshRate': 60.0, "
                                       "'availableModes': ['1920x1080@60.00Hz'], ");
        for (const char *rest : {
                 "'width': 0, 'height': 0, 'x': 0, 'y': 0, 'scale': -1, 'transform': 0}]",
                 "'width': 1920, 'height': 1080, 'x': 5, 'y': 5, 'scale': 2, 'transform': 1}]",
             }) {
            QVERIFY(theOne(off + quoted(rest)) == expected);
        }
    }

    void whoseImageItShows()
    {
        const auto at = [](const char *members) {
            const std::string all = monitorsWith(quoted(members));
            return all.substr(1, all.size() - 2); // without the [ ]
        };
        const auto found =
            parseMonitors('[' + at("'id': 0, 'name': 'eDP-1', 'mirrorOf': 'none'") + ',' +
                          at("'id': 1, 'name': 'DP-1', 'mirrorOf': '0'") + ',' +
                          at("'id': 2, 'name': 'DP-2', 'mirrorOf': '7'") + ']');
        if (!found.has_value() || found->size() != 3) {
            QFAIL("not three monitors");
        }
        QCOMPARE(found->at(0).mirrorOf, "");
        QCOMPARE(found->at(1).mirrorOf, "eDP-1");
        QCOMPARE(found->at(2).mirrorOf, ""); // nobody knows that one
    }

    // Only for the user to read, so an odd one is left out and the monitor stays.
    void aDescriptionThatIsOdd()
    {
        const std::string text = quoted("'description': ");
        const std::string tooLong = quoted("'") + std::string(257, 'a') + quoted("'");
        for (const std::string &value : {std::string("5"), quoted("'a\\u0001b'"), tooLong}) {
            const ConnectedMonitor one = theOne(monitorsWith(text + value));
            QCOMPARE(one.name, "DP-1");
            QCOMPARE(one.description, "");
        }
    }

    void asksHyprland()
    {
        writeHomeFile("reply", '[' + monitor("DP-1", kFullHd) + ']');
        MonitorReader reader(m_hyprctl);
        std::vector<std::string> answers;
        connect(&reader, &MonitorReader::answered, this,
                [&answers](const ConnectedMonitors &found) { answers.push_back(shown(found)); });
        QTest::qWait(2 * static_cast<int>(MonitorReader::kSettleTime.count()));
        QCOMPARE(calls(), QByteArray()); // never by itself

        // Several changes in a row are one question.
        reader.read();
        reader.read();
        reader.read();
        QVERIFY(answers.empty());
        QTRY_COMPARE(answers.size(), 1);
        QCOMPARE(answers.back(), "DP-1 1920x1080 at 0,0");
        QCOMPARE(calls(), QByteArray("-j\tmonitors\tall\n"));

        writeHomeFile("exit", "1");
        reader.read();
        QTRY_COMPARE(answers.size(), 2);
        QCOMPARE(answers.back(), "unknown");
    }

    // A change during a run: that answer may be old, so only the next one counts.
    void aChangeDuringARun()
    {
        writeHomeFile("reply", "[]");
        MonitorReader reader(m_hyprctl);
        std::vector<std::string> answers;
        connect(&reader, &MonitorReader::answered, this,
                [&answers](const ConnectedMonitors &found) { answers.push_back(shown(found)); });
        writeHomeFile("mode", "wait");
        reader.read();
        QTRY_VERIFY(!calls().isEmpty()); // it has started
        reader.read();
        writeHomeFile("mode", "reply");
        QTRY_COMPARE(answers.size(), 1);
        QTest::qWait(2 * static_cast<int>(MonitorReader::kSettleTime.count()));
        QCOMPARE(answers.size(), 1);
        QCOMPARE(calls(), QByteArray("-j\tmonitors\tall\n-j\tmonitors\tall\n"));
    }

    void withoutHyprctl()
    {
        MonitorReader reader("/nowhere/hyprctl");
        std::optional<std::string> answer;
        connect(&reader, &MonitorReader::answered, this,
                [&answer](const ConnectedMonitors &found) { answer = shown(found); });
        reader.read();
        QTRY_VERIFY(answer.has_value());
        QCOMPARE(answer.value_or(""), "unknown");
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestMonitorReader)

#include "tst_monitorreader.moc"

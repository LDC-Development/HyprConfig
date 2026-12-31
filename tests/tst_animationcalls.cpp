// Tests for the calls for the animations (modules/hyprland/animationcalls.h), as they are in
// hyprconfig.lua. No file is written and no program of Hyprland runs. The values go the way of a
// save: the shipped schemas check them first.

#include "core/luawriter.h"
#include "listcallstext.h"
#include "modules/hyprland/configtext.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <QByteArray>
#include <QList>
#include <QTest>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

using namespace hyprconfig;
using namespace hyprconfig::modules::hyprland;
using namespace hyprconfig::tests;

namespace {

std::vector<std::string> linesOf(const std::string &text)
{
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        lines.push_back(line);
    }
    return lines;
}

// The lines for that speed, without the empty one above them.
std::vector<std::string> linesAt(const schema::SchemaFile &file, const char *speed)
{
    std::vector<std::string> lines =
        linesOf(textFor(file, R"({"calls": {"animation_speed": )" + std::string(speed) + "}}"));
    if (!lines.empty()) {
        lines.erase(lines.begin());
    }
    return lines;
}

bool has(const std::vector<std::string> &lines, const char *line)
{
    return std::ranges::find(lines, quoted(line)) != lines.end();
}

// The text for one animation, in the newer schema.
std::string textOfOne(const char *fields)
{
    return textForOne(schemas().back(), "animations", quoted("{") + quoted(fields) + "}");
}

// What Hyprland takes as the style of an animation: styleValidInConfigVar() of 0.56.2 and 0.57.2.
bool takesStyle(std::string_view animation, std::string_view style)
{
    if (animation.starts_with("window")) {
        return style.starts_with("slide") || style == "gnomed" || style.starts_with("popin");
    }
    if (animation.starts_with("workspaces") || animation.starts_with("specialWorkspace")) {
        return style == "fade" || style.starts_with("slide");
    }
    if (animation.ends_with("angle")) {
        return style == "loop" || style == "once";
    }
    if (animation.starts_with("layers")) {
        return style == "fade" || style.starts_with("slide") || style.starts_with("popin");
    }
    return false;
}

class AnimationCallsTest : public QObject
{
    Q_OBJECT

  private slots:
    void theExampleOfHyprland();
    void otherSpeeds();
    void theSpeedChangesAllOfThem();
    void wrongSpeeds_data();
    void wrongSpeeds();
    void one_data();
    void one();
    void everyFieldOfTheSchemas();
    void everyCurveIsDefined();
    void aCurveIsDefinedOnce();
    void everyStyleIsForItsAnimations();
    void theirPlaceInTheFile();
    void realLuaRunsThem();
};

// With 1, they are those of `example/hyprland.lua` in Hyprland's source.
void AnimationCallsTest::theExampleOfHyprland()
{
    for (const schema::SchemaFile &file : schemas()) {
        const std::vector<std::string> lines = linesAt(file, "1");
        QCOMPARE(lines.size(), std::size_t{5 + 31});
        for (const char *line : {
                 "hl.curve('hyprconfig_quint', "
                 "{ type = 'bezier', points = { { 0.23, 1 }, { 0.32, 1 } } })",
                 "hl.curve('hyprconfig_even', "
                 "{ type = 'bezier', points = { { 0, 0 }, { 1, 1 } } })",
                 "hl.curve('hyprconfig_almost', "
                 "{ type = 'bezier', points = { { 0.5, 0.5 }, { 0.75, 1 } } })",
                 "hl.curve('hyprconfig_quick', "
                 "{ type = 'bezier', points = { { 0.15, 0 }, { 0.1, 1 } } })",
                 "hl.curve('hyprconfig_spring', "
                 "{ type = 'spring', mass = 1, stiffness = 238.119, dampening = 24.213 })",
             }) {
            QVERIFY2(has(lines, line), line);
        }
        const auto animation = [&lines](const char *name, const char *speed, const char *curve,
                                        const char *style = "") {
            const std::string line = std::string("hl.animation({ leaf = '") + name +
                                     "', enabled = true, speed = " + speed + ", " + curve + "'" +
                                     style + " })";
            QVERIFY2(has(lines, line.c_str()), line.c_str());
        };
        constexpr const char *kPopin = ", style = 'popin 87%'";
        constexpr const char *kFade = ", style = 'fade'";
        animation("global", "10", "bezier = 'default");
        animation("border", "5.39", "bezier = 'hyprconfig_quint");
        animation("windows", "4.79", "spring = 'hyprconfig_spring");
        animation("windowsIn", "4.1", "spring = 'hyprconfig_spring", kPopin);
        animation("windowsOut", "1.49", "bezier = 'hyprconfig_even", kPopin);
        animation("fadeIn", "1.73", "bezier = 'hyprconfig_almost");
        animation("fadeOut", "1.46", "bezier = 'hyprconfig_almost");
        animation("fade", "3.03", "bezier = 'hyprconfig_quick");
        animation("layers", "3.81", "bezier = 'hyprconfig_quint");
        animation("layersIn", "4", "bezier = 'hyprconfig_quint", kFade);
        animation("layersOut", "1.5", "bezier = 'hyprconfig_even", kFade);
        animation("fadeLayersIn", "1.79", "bezier = 'hyprconfig_almost");
        animation("fadeLayersOut", "1.39", "bezier = 'hyprconfig_almost");
        animation("workspaces", "1.94", "bezier = 'hyprconfig_almost", kFade);
        animation("workspacesIn", "1.21", "bezier = 'hyprconfig_almost", kFade);
        animation("workspacesOut", "1.94", "bezier = 'hyprconfig_almost", kFade);
        animation("zoomFactor", "7", "bezier = 'hyprconfig_quick");
        // The example leaves these out. In Hyprland they follow the one that they are a part of.
        animation("monitorAdded", "10", "bezier = 'default");
        animation("windowsMove", "4.79", "spring = 'hyprconfig_spring");
        for (const char *name : {
                 "fadeSwitch",
                 "fadeShadow",
                 "fadeGlow",
                 "fadeDim",
                 "fadeLayers",
                 "fadePopups",
                 "fadePopupsIn",
                 "fadePopupsOut",
                 "fadeDpms",
             }) {
            animation(name, "3.03", "bezier = 'hyprconfig_quick");
        }
        for (const char *name : {"specialWorkspace", "specialWorkspaceIn", "specialWorkspaceOut"}) {
            animation(name, "1.94", "bezier = 'hyprconfig_almost", kFade);
        }
    }
}

// Hyprland does not use the speed of an animation with a spring, so the spring itself changes: for
// twice as fast, 4 times the stiffness and twice the damping.
void AnimationCallsTest::otherSpeeds()
{
    const std::vector<std::string> twice = linesAt(schemas().back(), "2");
    QVERIFY(has(twice, "hl.curve('hyprconfig_spring', "
                       "{ type = 'spring', mass = 1, stiffness = 952.476, dampening = 48.426 })"));
    QVERIFY(has(twice, "hl.animation({ leaf = 'border', enabled = true, speed = 2.695, "
                       "bezier = 'hyprconfig_quint' })"));
    const std::vector<std::string> slowest = linesAt(schemas().back(), "0.25");
    QVERIFY(has(slowest, "hl.curve('hyprconfig_spring', "
                         "{ type = 'spring', mass = 1, stiffness = 14.882, dampening = 6.053 })"));
    QVERIFY(
        has(slowest,
            "hl.animation({ leaf = 'global', enabled = true, speed = 40, bezier = 'default' })"));
    QVERIFY(has(linesAt(schemas().back(), "3"),
                "hl.animation({ leaf = 'global', enabled = true, speed = 3.333, "
                "bezier = 'default' })"));
}

// One that is missing would keep the speed that a file of the user gives it. The three that turn
// colors around are no movement, and are off in Hyprland until somebody wants them.
void AnimationCallsTest::theSpeedChangesAllOfThem()
{
    for (const schema::SchemaFile &file : schemas()) {
        const std::vector<std::string> all = choicesOf(file, "animations.each", "animation");
        QCOMPARE(all.size(), std::size_t{34});
        const std::vector<std::string> lines = linesAt(file, "1.5");
        for (const std::string &animation : all) {
            const auto count = std::ranges::count_if(lines, [&animation](const std::string &line) {
                return line.starts_with("hl.animation({ leaf = \"" + animation + "\", ");
            });
            QVERIFY2(count == (animation.ends_with("angle") ? 0 : 1), animation.c_str());
        }
    }
}

void AnimationCallsTest::wrongSpeeds_data()
{
    QTest::addColumn<QByteArray>("speed");
    for (const char *speed : {"0", "-1", "0.2", "4.1", "\"2\"", "[2]", "true"}) {
        QTest::newRow(speed) << QByteArray(speed);
    }
}

void AnimationCallsTest::wrongSpeeds()
{
    QFETCH(const QByteArray, speed);
    for (const schema::SchemaFile &file : schemas()) {
        QVERIFY(linesAt(file, speed.constData()).empty());
    }
}

// ---- one animation -----------------------------------------------------------------------------

void AnimationCallsTest::one_data()
{
    QTest::addColumn<QByteArray>("fields");
    QTest::addColumn<QByteArray>("text");
    const auto row = [](const char *fields, const char *text) {
        QTest::newRow(fields) << QByteArray(fields) << QByteArray::fromStdString(quoted(text));
    };
    row("'animation': 'border'",
        "hl.animation({ leaf = 'border', enabled = true, speed = 4, bezier = 'default' })\n");
    row("'animation': 'border', 'duration': 1234",
        "hl.animation({ leaf = 'border', enabled = true, speed = 12.34, bezier = 'default' })\n");
    row("'animation': 'windows', 'enabled': false, 'duration': 10, 'window_style': 'slide'",
        "hl.animation({ leaf = 'windows', enabled = false })\n");
    row("'animation': 'windows', 'curve': 'overshoot', 'window_style': 'popin 80%'",
        "hl.curve('hyprconfig_overshoot', "
        "{ type = 'bezier', points = { { 0.34, 1.56 }, { 0.64, 1 } } })\n"
        "hl.animation({ leaf = 'windows', enabled = true, speed = 4, "
        "bezier = 'hyprconfig_overshoot', style = 'popin 80%' })\n");
    row("'animation': 'fade', 'curve': 'custom', 'points': [0, -1, 2, 1.5]",
        "hl.curve('hyprconfig_fade', { type = 'bezier', points = { { 0, -1 }, { 2, 1.5 } } })\n"
        "hl.animation({ leaf = 'fade', enabled = true, speed = 4, bezier = 'hyprconfig_fade' })\n");
    row("'animation': 'fade', 'curve': 'custom', 'duration': 100",
        "hl.curve('hyprconfig_fade', "
        "{ type = 'bezier', points = { { 0.25, 0.1 }, { 0.25, 1 } } })\n"
        "hl.animation({ leaf = 'fade', enabled = true, speed = 1, bezier = 'hyprconfig_fade' })\n");
    // The duration means nothing with a spring, but Hyprland wants a number.
    row("'animation': 'layers', 'curve': 'spring', 'stiffness': 100, 'duration': 700",
        "hl.curve('hyprconfig_layers', "
        "{ type = 'spring', stiffness = 100, dampening = 24, mass = 1 })\n"
        "hl.animation({ leaf = 'layers', enabled = true, speed = 1, "
        "spring = 'hyprconfig_layers' })\n");
    // A style that the animation does not have.
    row("'animation': 'fade', 'window_style': 'slide', 'angle_style': 'loop'",
        "hl.animation({ leaf = 'fade', enabled = true, speed = 4, bezier = 'default' })\n");
    // What the schema does not have.
    row("'animation': '__internal_fadeCTM'", "");
    row("'animation': 'fade', 'curve': 'easeOutQuint'", "");
    row("'animation': 'fade', 'curve': 'spring', 'mass': 0.5", "");
    row("'animation': 'fade', 'curve': 'custom', 'points': [0, 0, 1]", "");
    row("'animation': 'fade', 'curve': 'custom', 'points': [0, 0, 1, 2.1]", "");
}

void AnimationCallsTest::one()
{
    QFETCH(const QByteArray, fields);
    QFETCH(const QByteArray, text);
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textForOne(file, "animations", "{" + quoted(fields.constData()) + "}"),
                 text.toStdString());
    }
}

void AnimationCallsTest::everyFieldOfTheSchemas()
{
    const std::set<std::string> known = {
        "animation", "enabled",      "curve",           "duration",    "points",      "stiffness",
        "damping",   "window_style", "workspace_style", "layer_style", "angle_style", "mass",
    };
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(fieldsOf(file, "animations.each"), known);
    }
}

// Hyprland refuses an animation with a curve that it does not know.
void AnimationCallsTest::everyCurveIsDefined()
{
    for (const schema::SchemaFile &file : schemas()) {
        for (const std::string &curve : choicesOf(file, "animations.each", "curve")) {
            const std::vector<std::string> lines = linesOf(textForOne(
                file, "animations", quoted("{'animation': 'fade', 'curve': '") + curve + "\"}"));
            QCOMPARE(lines.size(), curve == "default" ? std::size_t{1} : std::size_t{2});
            const std::string &animation = lines.back();
            const std::string kind = curve == "spring" ? "spring" : "bezier";
            const std::size_t at = animation.find(kind + " = \"");
            QVERIFY2(at != std::string::npos, animation.c_str());
            const std::size_t start = at + kind.size() + 4;
            const std::string name = animation.substr(start, animation.find('"', start) - start);
            if (curve == "default") {
                QCOMPARE(name, "default");
                continue;
            }
            // Never one that the user's own files can have.
            QVERIFY2(name.starts_with("hyprconfig_"), name.c_str());
            std::string definition = quoted("hl.curve('");
            definition.append(name).append(quoted("', { type = '")).append(kind);
            QVERIFY(lines.front().starts_with(definition));
        }
    }
}

// The lines lead back to the items, the one with the curve too.
void AnimationCallsTest::aCurveIsDefinedOnce()
{
    const auto ready = readyFor(schemas().back(), quoted(R"({'calls': {
      'animation_speed': 1,
      'animations': [
        {'animation': 'fadeIn', 'curve': 'linear'},
        {'animation': 'fade', 'curve': 'default'},
        {'animation': 'fadeOut', 'curve': 'linear'},
        {'animation': 'windows', 'curve': 'spring'}
      ]
    }})"));
    std::vector<std::string> found;
    std::size_t withoutItem = 0;
    for (const FileLine &line : configLines(ready).value_or(std::vector<FileLine>())) {
        if (line.from.has_value()) {
            found.push_back(std::to_string(line.from->item) + ' ' +
                            line.text.substr(0, line.text.find(',')));
        } else if (line.text.starts_with("hl.")) {
            ++withoutItem; // the speed is one number, and no list
        }
    }
    QCOMPARE(withoutItem, std::size_t{36});
    QCOMPARE(found, (std::vector<std::string>{
                        quoted("0 hl.curve('hyprconfig_linear'"),
                        quoted("0 hl.animation({ leaf = 'fadeIn'"),
                        quoted("1 hl.animation({ leaf = 'fade'"),
                        quoted("2 hl.animation({ leaf = 'fadeOut'"),
                        quoted("3 hl.curve('hyprconfig_windows'"),
                        quoted("3 hl.animation({ leaf = 'windows'"),
                    }));
}

// Hyprland refuses an animation with a style that it does not have.
void AnimationCallsTest::everyStyleIsForItsAnimations()
{
    for (const schema::SchemaFile &file : schemas()) {
        for (const char *field :
             {"window_style", "workspace_style", "layer_style", "angle_style"}) {
            for (const std::string &animation : choicesOf(file, "animations.each", "animation")) {
                bool isWritten = false;
                for (const std::string &style : choicesOf(file, "animations.each", field)) {
                    std::string item = quoted("{'animation': '") + animation + quoted("', '");
                    item.append(field).append(quoted("': '")).append(style).append("\"}");
                    isWritten = textForOne(file, "animations", item).find("style = \"" + style) !=
                                std::string::npos;
                    QVERIFY2(!isWritten || takesStyle(animation, style), item.c_str());
                }
                const std::string_view name = animation;
                const bool isItsField =
                    (name.starts_with("window") && field[2] == 'n') ||
                    (name.find("orkspace") != std::string_view::npos && field[2] == 'r') ||
                    (name.starts_with("layers") && field[0] == 'l') ||
                    (name.ends_with("angle") && field[0] == 'a');
                QVERIFY2(isWritten == isItsField, (animation + ' ' + field).c_str());
            }
        }
    }
}

// Those of the user after those of the speed: the last one wins.
void AnimationCallsTest::theirPlaceInTheFile()
{
    const std::vector<std::string> lines = linesOf(textFor(schemas().back(), quoted(R"({
      'misc': {'vrr': 1},
      'calls': {
        'monitors': [{'monitor': 'DP-1'}],
        'animations': [{'animation': 'global', 'duration': 100}],
        'animation_speed': 4
      }
    })")));
    const auto at = [&lines](const char *start) {
        return std::ranges::find_if(lines,
                                    [text = quoted(start)](const std::string &line) {
                                        return line.starts_with(text);
                                    }) -
               lines.begin();
    };
    const auto config = at("hl.config(");
    const auto all = at("hl.animation({ leaf = 'global', enabled = true, speed = 2.5,");
    const auto own = at("hl.animation({ leaf = 'global', enabled = true, speed = 1,");
    const auto monitor = at("hl.monitor(");
    QVERIFY(config < all && all < own && own < monitor);
    QVERIFY(monitor < std::ssize(lines));
}

void AnimationCallsTest::realLuaRunsThem()
{
    if (qEnvironmentVariable("HYPRCONFIG_TEST_LUA").isEmpty()) {
        QSKIP("No Lua interpreter configured (HYPRCONFIG_TEST_LUA is not set)");
    }
    QList<QByteArray> calls;
    runInLua(textFor(schemas().back(), R"({"calls": {"animation_speed": 0.7}})") +
                 textOfOne("'animation': 'windows', 'curve': 'custom', 'window_style': 'slide'") +
                 textOfOne("'animation': 'layers', 'curve': 'spring'"),
             calls);
    if (QTest::currentTestFailed()) {
        return;
    }
    QCOMPARE(calls.size(), 5 + 31 + 4);
    QCOMPARE(calls.at(36),
             "hl.curve(" + shown("hyprconfig_windows") +
                 ", {points={1={1=0.25 2=0.1} 2={1=0.25 2=1}} type=" + shown("bezier") + "})");
    QCOMPARE(calls.at(37), "hl.animation({bezier=" + shown("hyprconfig_windows") +
                               " enabled=true leaf=" + shown("windows") +
                               " speed=4 style=" + shown("slide") + "})");
    QCOMPARE(calls.at(38), "hl.curve(" + shown("hyprconfig_layers") +
                               ", {dampening=24 mass=1 stiffness=240 type=" + shown("spring") +
                               "})");
}

} // namespace

QTEST_GUILESS_MAIN(AnimationCallsTest)
#include "tst_animationcalls.moc"

// Tests for asking Hyprland which options are set (modules/hyprland/optionanswer.h and
// optionquery.h). The answers are written as Hyprland 0.56.2 and 0.57.2 write them
// (docs/hyprland-module.md §5). The program is tests/fakes/fake_hyprctl_query.cpp, which never
// contacts Hyprland.

#include "core/issue.h"
#include "core/json.h"
#include "core/module.h"
#include "core/outsidecall.h"
#include "core/outsidevalues.h"
#include "core/schemaloader.h"
#include "core/valuecheck.h"
#include "core/valueschema.h"
#include "modules/hyprland/hyprland.h"
#include "modules/hyprland/hyprlandmodule.h"
#include "modules/hyprland/optionanswer.h"
#include "modules/hyprland/optionquery.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>
#include <QTest>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig;
using namespace hyprconfig::modules::hyprland;
using namespace std::chrono_literals;
using core::OutsideAnswer;
using State = OutsideAnswer::Value::State;
namespace json = core::json;
namespace schema = core::schema;

namespace {

constexpr const char *kNoErrors = "[\n\t\"\"\n]\n\n";

const std::vector<schema::SchemaFile> &schemas()
{
    static const std::vector<schema::SchemaFile> files = [] {
        auto read = schema::loadSchemas(HYPRCONFIG_SCHEMA_DIR, kId, locations());
        auto *loaded = std::get_if<std::vector<schema::SchemaFile>>(&read);
        if (loaded == nullptr || loaded->size() != 2) {
            qFatal("the schemas of Hyprland are not valid");
        }
        return std::move(*loaded);
    }();
    return files;
}

// An option of the newest schema.
const schema::ValueSchema &schemaOf(const char *id)
{
    const schema::Option *option = schemas().back().catalog.find(id);
    if (option == nullptr) {
        qFatal("no option called %s", id);
    }
    return option->value;
}

json::Value parsed(const QByteArray &text)
{
    auto result = json::parse(text.toStdString(), json::schemaFileLimits);
    if (auto *value = std::get_if<json::Value>(&result)) {
        return std::move(*value);
    }
    qFatal("bad JSON in test: %s", text.constData());
}

QByteArray answer(const QByteArray &name, const QByteArray &value, const char *set = "true")
{
    return R"({"option": ")" + name + R"(", )" + value + R"(, "set": )" + set + " }\n";
}

class TestOptionQuery : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_home;
    std::filesystem::path m_config;
    std::filesystem::path m_hyprctl;

    [[nodiscard]] QString place(const QString &name) const
    {
        return m_home->filePath(QStringLiteral("query/") + name);
    }

    void reply(const char *name, const QByteArray &text) const
    {
        QFile file(place(QString::fromLatin1(name)));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write(text), text.size());
    }

    [[nodiscard]] QByteArray calls() const
    {
        QFile file(place(QStringLiteral("calls")));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    static core::OutsideQuestion questionAbout(const std::vector<const char *> &ids)
    {
        core::OutsideQuestion question{.number = 5, .options = {}};
        for (const char *id : ids) {
            const QStringList path = QString::fromLatin1(id).split(u'.');
            std::vector<std::string> keys;
            for (const QString &key : path) {
                keys.push_back(key.toStdString());
            }
            question.options.push_back({.path = std::move(keys), .schema = &schemaOf(id)});
        }
        return question;
    }

    // The one answer to a question.
    static OutsideAnswer ask(core::Module &module, const core::OutsideQuestion &question)
    {
        QSignalSpy answered(&module, &core::Module::outsideAnswered);
        module.askOutside(question);
        const bool atOnce = !answered.isEmpty();
        if (atOnce || !answered.wait(15000)) {
            qWarning("the answer came at once, or not at all");
            return {.number = 0, .known = false, .values = {}};
        }
        QTest::qWait(30);
        if (answered.size() != 1) {
            qWarning("more than one answer");
        }
        return answered.front().front().value<OutsideAnswer>();
    }

  private slots:
    void init()
    {
        // Qt says that one when it stops hyprctl.
        QTest::failOnWarning(
            QRegularExpression(QStringLiteral("^(?!QProcess: Destroyed while process)")));
        m_home = std::make_unique<QTemporaryDir>();
        QVERIFY(m_home->isValid());
        qputenv("HOME", QFile::encodeName(m_home->path()));
        QVERIFY(QDir(m_home->path()).mkdir(QStringLiteral("query")));
        m_config = m_home->filePath(QStringLiteral(".config")).toStdString();
        const QString fake = qEnvironmentVariable("HYPRCONFIG_TEST_HYPRCTL");
        if (!QDir::isAbsolutePath(fake)) {
            QFAIL("HYPRCONFIG_TEST_HYPRCTL must name the fake; run this test through ctest");
        }
        m_hyprctl = fake.toStdString();
        reply("configerrors", kNoErrors);
    }

    // Every option of the schemas has a form that Hyprland can answer in, and a name.
    void everyOptionHasAForm()
    {
        for (const schema::SchemaFile &file : schemas()) {
            for (std::size_t i = 0; i < file.catalog.options.size(); ++i) {
                const schema::Option &option = file.catalog.options[i];
                QVERIFY2(answerForm(option.value).has_value(), option.id.c_str());
                const auto &place = file.bindings[i].global;
                QVERIFY2(place && optionName(place->path).has_value(), option.id.c_str());
            }
        }
    }

    void namesAreOnlyNames()
    {
        using Path = std::vector<std::string>;
        QCOMPARE(optionName(Path{"general", "col", "active_border"}).value_or(""),
                 "general.col.active_border");
        for (const Path &path : {
                 Path{},
                 Path{""},
                 Path{"-j"},
                 Path{"general", "a b"},
                 Path{"general", "a;b"},
                 Path{"general", "a.b"},
                 Path{"--batch"},
                 Path{"a", ""},
                 Path{"a\n"},
                 Path{"é"},
             }) {
            QVERIFY(!optionName(path).has_value());
        }
    }

    void values_data()
    {
        QTest::addColumn<QByteArray>("id");
        QTest::addColumn<QByteArray>("given");
        QTest::addColumn<QByteArray>("value"); // empty when it is unknown
        // With ' in place of ", which moc does not always read well in raw strings.
        const auto row = [](const char *name, const char *id, const char *given,
                            const char *value) {
            QTest::newRow(name) << QByteArray(id) << QByteArray(given).replace('\'', '"')
                                << QByteArray(value).replace('\'', '"');
        };
        row("true", "general.no_focus_fallback", "'bool': true", "true");
        row("bool as int", "general.no_focus_fallback", "'int': 1", "");
        row("bool as text", "general.no_focus_fallback", "'bool': 'true'", "");
        row("int", "decoration.rounding", "'int': 15", "15");
        row("int as float", "decoration.rounding", "'float': 15.000000", "");
        row("int with a fraction", "decoration.rounding", "'int': 1.5", "");
        row("weight", "group.groupbar.font_weight_active", "'font_weight': '700'", "700");
        row("weight by name", "group.groupbar.font_weight_active", "'font_weight': 'bold'", "");
        row("weight, spaced", "group.groupbar.font_weight_active", "'font_weight': ' 700'", "");
        row("float", "scrolling.column_width", "'float': 0.350000", "0.35");
        row("not a number", "scrolling.column_width", "'float': nan", "");
        row("text", "input.kb_layout", "'str': 'br,us'", "'br,us'");
        row("no text", "input.kb_layout", "'str': ''", "''");
        row("no text inside", "input.kb_layout", "'str': '[[EMPTY]]'", "''");
        // Hyprland does not escape it.
        row("quote", "misc.swallow_regex", "'str': 'a'b'", "");
        row("backslash", "misc.swallow_regex", "'str': '\\bkitty\\b'", "");
        row("two backslashes", "misc.swallow_regex", "'str': 'a\\\\b'", "");
        row("more members", "misc.swallow_regex", "'str': 'a', 'x': 'b'", "");
        row("a second set", "misc.swallow_regex", "'str': 'a', 'set': false, 'x': 'b'", "");
        row("ends it early", "misc.swallow_regex", "'str': 'a', 'set': true } {'x': 'b'", "");
        row("choice", "general.layout", "'str': 'master'", "'master'");
        row("choice as number", "decoration.blur.variant", "'int': 1", "");
        row("color", "group.groupbar.text_color", "'int': 4281584895", "'#33CCFFFF'");
        row("clear color", "group.groupbar.text_color", "'int': 51", "'#00003300'");
        row("negative color", "group.groupbar.text_color", "'int': -1", "");
        row("large color", "group.groupbar.text_color", "'int': 4294967296", "");
        row("pair", "decoration.shadow.offset", "'vec2': [2,-3.5]", "[2, -3.5]");
        row("three", "decoration.shadow.offset", "'vec2': [2,3,4]", "");
        row("pair of texts", "decoration.shadow.offset", "'vec2': ['2','3']", "");
        row("gaps", "general.gaps_in", "'css': '1 2 3 4'",
            "{'top': 1, 'right': 2, 'bottom': 3, 'left': 4}");
        row("gaps, one missing", "general.gaps_in", "'css': '1 2 3'", "");
        row("gaps, two spaces", "general.gaps_in", "'css': '1  2 3 4'", "");
        row("gaps with a unit", "general.gaps_in", "'css': '1 2 3 4px'", "");
        row("gaps too large", "general.gaps_in", "'css': '1 2 3 99999999999999999999'", "");
        row("gradient", "general.col.active_border", "'gradient': 'ee33ccff ee00ff99 45deg'",
            "{'colors': ['#33CCFFEE', '#00FF99EE'], 'angle': 45}");
        row("clear gradient", "general.col.active_border", "'gradient': '0 33 0deg'",
            "{'colors': ['#00000000', '#00003300'], 'angle': 0}");
        row("gradient without colors", "general.col.active_border", "'gradient': '45deg'", "");
        row("gradient without angle", "general.col.active_border", "'gradient': 'ee33ccff'", "");
        row("gradient, 0x", "general.col.active_border", "'gradient': '0xee33ccff 0deg'", "");
        row("gradient, long", "general.col.active_border", "'gradient': '1ee33ccff 0deg'", "");
        row("tab colors", "group.groupbar.col.active", "'gradient': '66ffff00 0deg'",
            "{'colors': ['#FFFF0066']}");
        row("another type", "general.gaps_in", "'custom': '1 2 3 4'", "");
        row("a type of its own", "general.gaps_in", "'gaps': '1 2 3 4'", "");
    }

    void values()
    {
        QFETCH(const QByteArray, id);
        QFETCH(const QByteArray, given);
        QFETCH(const QByteArray, value);
        const schema::ValueSchema &node = schemaOf(id.constData());
        const auto read =
            readOptionAnswer(answer(id, given).toStdString(), id.toStdString(), answerForm(node));
        QCOMPARE(read.state, value.isEmpty() ? State::Unknown : State::Set);
        QCOMPARE(read.value != nullptr, !value.isEmpty());
        if (read.value != nullptr) {
            QVERIFY(*read.value == parsed(value));
            QVERIFY(schema::validateValue(node, *read.value).empty());
        }
    }

    void notSet()
    {
        const auto read = [](const QByteArray &text, std::optional<AnswerForm> form) {
            return readOptionAnswer(text.toStdString(), "a.b", form).state;
        };
        const QByteArray unset = answer("a.b", R"("int": 1)", "false");
        QCOMPARE(read(unset, AnswerForm::Integer), State::NotSet);
        // What it is does not matter then.
        QCOMPARE(read(unset, AnswerForm::Text), State::NotSet);
        QCOMPARE(read(unset, std::nullopt), State::NotSet);
        QCOMPARE(read(answer("a.b", R"("int": 1)"), std::nullopt), State::Unknown);

        QCOMPARE(read(answer("a.c", R"("int": 1)", "false"), AnswerForm::Integer), State::Unknown);
        QCOMPARE(read(answer("a.b", R"("x": 1)", "false"), AnswerForm::Integer), State::Unknown);
        QCOMPARE(read(answer("a.b", R"("int": 1)", "0"), AnswerForm::Integer), State::Unknown);
        QCOMPARE(read(R"({"option": "a.b", "set": false})", AnswerForm::Integer), State::Unknown);
        QCOMPARE(read("no such option\n", AnswerForm::Integer), State::Unknown);
        QCOMPARE(read("", AnswerForm::Integer), State::Unknown);
        QCOMPARE(read("[]", AnswerForm::Integer), State::Unknown);
        QCOMPARE(read(unset + unset, AnswerForm::Integer), State::Unknown);
    }

    void errors()
    {
        QVERIFY(saysNoErrors(kNoErrors));
        QVERIFY(saysNoErrors("[]"));
        QVERIFY(!saysNoErrors("[\n\t\"hyprland.lua:3: oops\"\n]\n"));
        QVERIFY(!saysNoErrors("[\n\t\"\",\n\t\"oops\"\n]\n"));
        QVERIFY(!saysNoErrors("[0]"));
        QVERIFY(!saysNoErrors(""));
        QVERIFY(!saysNoErrors("unknown request"));
        QVERIFY(!saysNoErrors("{}"));
    }

    void oneAfterTheOther()
    {
        HyprlandModule module(m_config, m_hyprctl);
        QVERIFY(module.info().hasOutsideConfig);
        reply("decoration.rounding", answer("decoration.rounding", R"("int": 15)"));
        reply("general.border_size", answer("general.border_size", R"("int": 1)", "false"));
        core::OutsideQuestion question =
            questionAbout({"decoration.rounding", "general.border_size", "input.kb_layout"});
        // The core never sends one like this.
        question.options.insert(question.options.begin() + 1,
                                {.path = {"-j"}, .schema = &schemaOf("input.kb_layout")});
        const OutsideAnswer said = ask(module, question);
        QCOMPARE(said.number, std::uint64_t{5});
        QVERIFY(said.known);
        QCOMPARE(said.values.size(), std::size_t{4});
        QCOMPARE(said.values[0].state, State::Set);
        QVERIFY(*said.values[0].value == parsed("15"));
        QCOMPARE(said.values[1].state, State::Unknown);
        QCOMPARE(said.values[2].state, State::NotSet);
        QCOMPARE(said.values[3].state, State::Unknown); // Hyprland has no such option
        QCOMPARE(calls(), QByteArray("-j configerrors\n"
                                     "-j getoption decoration.rounding\n"
                                     "-j getoption general.border_size\n"
                                     "-j getoption input.kb_layout\n"));
    }

    void withErrorsNothingIsKnown()
    {
        HyprlandModule module(m_config, m_hyprctl);
        reply("configerrors", "[\n\t\"oops\"\n]\n");
        const OutsideAnswer said = ask(module, questionAbout({"decoration.rounding"}));
        QCOMPARE(said.number, std::uint64_t{5});
        QVERIFY(!said.known);
        QVERIFY(said.values.empty());
        QCOMPARE(calls(), QByteArray("-j configerrors\n"));
    }

    void withoutHyprlandNothingIsKnown()
    {
        HyprlandModule module(m_config, m_hyprctl.parent_path() / "missing");
        QVERIFY(!ask(module, questionAbout({"decoration.rounding"})).known);
        QCOMPARE(calls(), QByteArray());
    }

    // It stops at the first call that gets no answer.
    void oneThatHangs()
    {
        reply("decoration.rounding", answer("decoration.rounding", R"("int": 15)"));
        reply("general.border_size", "");
        const core::OutsideQuestion question =
            questionAbout({"decoration.rounding", "general.border_size", "input.kb_layout"});
        OptionQuery query(question, QString::fromStdString(m_hyprctl.string()), 300ms);
        QSignalSpy finished(&query, &OptionQuery::finished);
        query.start();
        query.start();
        QVERIFY(finished.wait(15000));
        const auto said = finished.front().front().value<OutsideAnswer>();
        QVERIFY(!said.known);
        QVERIFY(said.values.empty());
        QTest::qWait(30);
        QCOMPARE(finished.size(), 1);
        QCOMPARE(calls().count('\n'), 3);
    }

    // The question before gets no answer, and neither does one that a save ends.
    void onlyTheLastQuestion()
    {
        HyprlandModule module(m_config, m_hyprctl);
        reply("general.border_size", ""); // hangs
        reply("decoration.rounding", answer("decoration.rounding", R"("int": 15)"));
        QSignalSpy answered(&module, &core::Module::outsideAnswered);
        core::OutsideQuestion question = questionAbout({"general.border_size"});
        module.askOutside(question);
        QTRY_COMPARE(calls().count('\n'), 2);
        question = questionAbout({"decoration.rounding"});
        question.number = 6;
        module.askOutside(question);
        QVERIFY(answered.wait(15000));
        QCOMPARE(answered.front().front().value<OutsideAnswer>().number, std::uint64_t{6});

        module.askOutside(question);
        module.apply({.number = 1, .files = {}, .newFolders = {}, .needsReload = false});
        QTest::qWait(200);
        QCOMPARE(answered.size(), 1);
    }

    // The core has gone on without the answer by then.
    void itStopsAtTheLimit()
    {
        HyprlandModule module(m_config, m_hyprctl);
        for (const char *id : {"decoration.rounding", "general.border_size"}) {
            reply(id, answer(id, R"("int": 15)"));
        }
        const core::OutsideQuestion question =
            questionAbout({"decoration.rounding", "general.border_size"});
        QSignalSpy answered(&module, &core::Module::outsideAnswered);
        module.setOutsideTimeLimit(1ms); // less than the three programs need
        module.askOutside(question);
        QVERIFY(!answered.wait(1000));
        QVERIFY(calls().count('\n') < 3);

        module.setOutsideTimeLimit(core::kOutsideTimeLimit);
        QVERIFY(ask(module, question).known);
    }

    // Also when the question before still runs.
    void theLimitCountsFromTheLastQuestion()
    {
        HyprlandModule module(m_config, m_hyprctl);
        reply("general.border_size", ""); // hangs, until kQueryTimeout ends it
        core::OutsideQuestion question = questionAbout({"general.border_size"});
        QSignalSpy answered(&module, &core::Module::outsideAnswered);
        module.setOutsideTimeLimit(3200ms);
        module.askOutside(question);
        QTest::qWait(1600);
        question.number = 6;
        module.askOutside(question);
        // More than 3200 ms after the first question, and less than that after this one.
        QVERIFY(answered.wait(15000));
        QCOMPARE(answered.front().front().value<OutsideAnswer>().number, std::uint64_t{6});
    }

    void whichFileLoadsIt()
    {
        HyprlandModule module(m_config, m_hyprctl);
        QCOMPARE(ask(module, questionAbout({})).userConfig, OutsideAnswer::UserConfig::Own);
        QVERIFY(QDir().mkpath(QString::fromStdString((m_config / "caelestia").string())));
        QFile file(QString::fromStdString((m_config / "caelestia" / "hypr-user.lua").string()));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(ask(module, questionAbout({})).userConfig,
                 OutsideAnswer::UserConfig::CaelestiaDotfiles);
    }

    // All the options of the schema, through the core. One of them is set.
    void theWholeSchemaInTime()
    {
        const schema::SchemaFile &file = schemas().back();
        const schema::OptionValues none(file.catalog, file.catalog.versions.min(), {});
        const core::OutsideOptions options =
            core::outsideOptions(file, none, file.catalog.versions.min());
        QVERIFY(options.asked.size() > 300);
        for (const core::OutsideQuestion::Option &option : options.question) {
            const auto name = QByteArray::fromStdString(optionName(option.path).value_or(""));
            const bool set = name == "decoration.rounding";
            reply(name.constData(), answer(name, R"("int": 15)", set ? "true" : "false"));
        }
        HyprlandModule module(m_config, m_hyprctl);
        core::OutsideCall call(module);
        QSignalSpy finished(&call, &core::OutsideCall::finished);
        call.ask(options.question);
        QVERIFY(finished.wait(std::chrono::milliseconds(core::kOutsideTimeLimit)));
        const auto said = finished.front().front().value<OutsideAnswer>();
        QVERIFY(said.known);
        const core::OutsideReading reading = core::readOutside(file, none, options.asked, said);
        QCOMPARE(std::ranges::count(reading.values, schema::OutsideValue::State::Set,
                                    &schema::OutsideValue::state),
                 1);
        QVERIFY(!reading.ownFileNotLoaded);
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestOptionQuery)
#include "tst_optionquery.moc"

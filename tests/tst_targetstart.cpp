// Tests for starting a target (core/bridge/targetstart.h), with the schemas of Hyprland that the
// app ships and the module of Hyprland. ctest passes the paths of three fake hyprctl, for the
// version, for the reload and for what is set outside HyprConfig: never the real one.

#include "core/appplaces.h"
#include "core/bridge/generatedfilebridge.h"
#include "core/bridge/operationbridge.h"
#include "core/bridge/optionbridge.h"
#include "core/bridge/targetbridge.h"
#include "core/bridge/targetstart.h"
#include "core/schemaloader.h"
#include "core/schematranslation.h"
#include "core/versiondetect.h"
#include "fakemodule.h"
#include "modules/hyprland/hyprland.h"
#include "modules/hyprland/hyprlandmodule.h"

#include <chrono>
#include <filesystem>
#include <memory>
#include <QByteArray>
#include <QByteArrayList>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>
#include <QTest>
#include <QVariant>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig::bridge;
using hyprconfig::core::AppPlaces;
using hyprconfig::core::Module;
using hyprconfig::core::version::Detector;
using hyprconfig::core::version::Kind;
namespace fs = std::filesystem;
namespace hyprland = hyprconfig::modules::hyprland;

namespace {

const fs::path &shippedSchemas()
{
    static const fs::path folder = fs::path(HYPRCONFIG_SOURCE_DIR) / "schemas";
    return folder;
}

class TestTargetStart : public QObject
{
    Q_OBJECT

  private slots:
    void init();
    void cleanup();
    void versions_data();
    void versions();
    void hyprlandIsNotThere();
    void theOldConfiguration();
    void badSchema();
    void noSchemas();
    void targetThatIsGone();
    void aModuleThatBreaksARule();
    void inTheLanguageOfTheUser();
    void aBadTranslation();
    void aSave();
    void whatTheUsersFilesSet();

  private:
    void write(const QString &name, const QByteArray &content);
    // Starts `target` with the fake, which answers as Hyprland `version`.
    void start(TargetBridge &target, const QByteArray &version, const fs::path &schemas,
               const QString &language = {});

    // Asks the fake for the version.
    [[nodiscard]] static StartingTarget starting(TargetBridge &target, Module &module);
    [[nodiscard]] AppPlaces placesWith(const fs::path &schemas) const
    {
        return {
            .schemas = schemas,
            .hyprctl = {},
            .state = at("state"),
            .config = at("config"),
            .programs = {},
        };
    }

    // A path in the test's folder.
    [[nodiscard]] fs::path at(const char *name) const
    {
        return fs::path(m_home->path().toStdString()) / name;
    }
    // What a file in the test's folder holds.
    [[nodiscard]] QByteArray contentOf(const char *name) const
    {
        QFile file(m_home->filePath(QString::fromLatin1(name)));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<none>");
    }

    // How often Hyprland was asked to reload. It may also have been asked for its options, which
    // that fake does not know, so nothing is known about what is set outside.
    [[nodiscard]] qsizetype reloads() const
    {
        QByteArrayList calls = contentOf("fake_hyprctl_reload.calls").split('\n');
        calls.removeIf([](const QByteArray &call) { return call.startsWith("-j\t--batch\t"); });
        calls.removeAll("");
        return calls.count("reload") == calls.size() ? calls.size() : -1;
    }

    std::unique_ptr<QTemporaryDir> m_home;
    std::unique_ptr<hyprland::HyprlandModule> m_module;
    std::unique_ptr<TargetBridge> m_target;
};

void TestTargetStart::init()
{
    // Qt says that one when it stops hyprctl, which the next question or a save can do.
    QTest::failOnWarning(
        QRegularExpression(QStringLiteral("^(?!QProcess: Destroyed while process)")));
    m_home = std::make_unique<QTemporaryDir>();
    QVERIFY(m_home->isValid());
    qputenv("HOME", QFile::encodeName(m_home->path()));
    const QByteArray reload = qgetenv("HYPRCONFIG_TEST_HYPRCTL_RELOAD");
    QVERIFY2(!reload.isEmpty(), "run this test through ctest");
    m_module = std::make_unique<hyprland::HyprlandModule>(at("config"), reload.toStdString());
    m_target = std::make_unique<TargetBridge>(QString::fromLatin1(hyprland::kId),
                                              QString::fromLatin1(hyprland::kName));
}

// The target first, because it uses the module. The module stops the programs that still run, which
// write to the test's folder.
void TestTargetStart::cleanup()
{
    m_target.reset();
    m_module.reset();
}

void TestTargetStart::write(const QString &name, const QByteArray &content)
{
    const QString path = m_home->filePath(name);
    QVERIFY(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(content), content.size());
}

void TestTargetStart::start(TargetBridge &target, const QByteArray &version,
                            const fs::path &schemas, const QString &language)
{
    QVERIFY2(qEnvironmentVariableIsSet("HYPRCONFIG_TEST_HYPRCTL"), "run this test through ctest");
    write(QStringLiteral("fake_hyprctl.reply"), R"({"version": ")" + version + R"("})");
    std::vector<StartingTarget> targets;
    targets.push_back(starting(target, *m_module));
    startTargets(std::move(targets), placesWith(schemas), language);
    QCOMPARE(target.status(), TargetBridge::Detecting); // it does not wait
}

StartingTarget TestTargetStart::starting(TargetBridge &target, Module &module)
{
    return {
        .target = &target,
        .module = &module,
        .detector = std::make_unique<Detector>(Kind::Hyprland,
                                               qEnvironmentVariable("HYPRCONFIG_TEST_HYPRCTL")),
    };
}

void TestTargetStart::versions_data()
{
    QTest::addColumn<QByteArray>("version");
    QTest::addColumn<bool>("tested");
    QTest::addColumn<QString>("schemaMin");
    QTest::addColumn<bool>("hasNewOption"); // one that came with 0.57
    QTest::newRow("0.56.2") << QByteArray("0.56.2") << true << QStringLiteral("0.56.2") << false;
    QTest::newRow("0.57.2") << QByteArray("0.57.2") << true << QStringLiteral("0.57.0") << true;
    QTest::newRow("newer") << QByteArray("0.99.0") << false << QStringLiteral("0.57.0") << true;
}

void TestTargetStart::versions()
{
    QFETCH(const QByteArray, version);
    QFETCH(const bool, tested);
    QFETCH(const QString, schemaMin);
    QFETCH(const bool, hasNewOption);
    start(*m_target, version, shippedSchemas());
    QTRY_COMPARE(m_target->status(), TargetBridge::Ready);
    QCOMPARE(m_target->detectedVersion(), QString::fromLatin1(version));
    QCOMPARE(m_target->versionState(),
             tested ? TargetBridge::VersionExact : TargetBridge::VersionUntested);
    QCOMPARE(m_target->schemaMin(), schemaMin);
    QVERIFY(!m_target->pages().isEmpty());

    const OptionBridge *gaps = m_target->option(QStringLiteral("general.gaps_in"));
    QVERIFY(gaps != nullptr);
    QVERIFY(gaps->editable());
    QVERIFY(!gaps->isSet());
    QCOMPARE(m_target->option(QStringLiteral("decoration.wobble.enabled")) != nullptr,
             hasNewOption);

    // hyprctl was asked for its version and its configuration, and nothing else.
    QCOMPARE(contentOf("fake_hyprctl.calls"), QByteArray("-j\tversion\n-j\tstatus\n"));
}

void TestTargetStart::hyprlandIsNotThere()
{
    std::vector<StartingTarget> targets;
    targets.push_back({
        .target = m_target.get(),
        .module = m_module.get(),
        .detector = std::make_unique<Detector>(Kind::Hyprland,
                                               m_home->filePath(QStringLiteral("no-such-program"))),
    });
    startTargets(std::move(targets), placesWith(shippedSchemas()));
    QTRY_COMPARE(m_target->status(), TargetBridge::Unsupported);
    QCOMPARE(m_target->unsupportedReason(), TargetBridge::NotInstalled);
}

// Hyprland 0.56 with hyprland.conf would never load what the user saves, so there is nothing to
// change, and nothing of it is read or written.
void TestTargetStart::theOldConfiguration()
{
    write(QStringLiteral("fake_hyprctl.status"), R"({"configProvider": "hyprlang"})");
    start(*m_target, "0.56.2", shippedSchemas());
    QTRY_COMPARE(m_target->status(), TargetBridge::Unsupported);
    QCOMPARE(m_target->unsupportedReason(), TargetBridge::OldConfigFormat);
    QCOMPARE(m_target->detectedVersion(), QStringLiteral("0.56.2"));
    QCOMPARE(m_target->problems().size(), 1);
    QCOMPARE(m_target->problems().constFirst().code, IssueCodes::OldConfigFormat);
    QVERIFY(m_target->problems().constFirst().message.contains(QStringLiteral("hyprland.lua")));
    QVERIFY(m_target->pages().isEmpty());
    QVERIFY(!m_target->save().ok());
    QCOMPARE(contentOf("fake_hyprctl_reload.calls"), QByteArray("<none>"));
    QVERIFY(!fs::exists(at("config")));
    QVERIFY(!fs::exists(at("state")));
}

// A mistake in a schema is for whoever writes it, so the log says where it is.
void TestTargetStart::badSchema()
{
    write(QStringLiteral("schemas/hyprland/0.57.json"), "{\n\n  \"target\" 1 }");
    QTest::ignoreMessage(QtWarningMsg, "HyprConfig: the schema file \"0.57.json\" of hyprland is "
                                       "not valid, at line 3.");
    start(*m_target, "0.57.2", m_home->filePath(QStringLiteral("schemas")).toStdString());
    QTRY_COMPARE(m_target->status(), TargetBridge::Failed);
    QCOMPARE(m_target->problems().constFirst().message,
             QStringLiteral("HyprConfig's own file hyprland/0.57.json is not valid."));
}

// Never from the folder the app was started in.
void TestTargetStart::noSchemas()
{
    const QString before = QDir::currentPath();
    QVERIFY(QDir::setCurrent(QString::fromStdString(shippedSchemas().string())));
    start(*m_target, "0.57.2", fs::path());
    QTRY_COMPARE(m_target->status(), TargetBridge::Unsupported);
    QCOMPARE(m_target->unsupportedReason(), TargetBridge::NoSchema);
    QVERIFY(QDir::setCurrent(before));
}

// The app can quit before hyprctl answers.
void TestTargetStart::targetThatIsGone()
{
    start(*m_target, "0.57.2", shippedSchemas());
    m_target.reset();
    QTest::qWait(50);
}

// It is a mistake in the app, and the core would write where the module says. So nothing of that
// target is read or written, and the others start as always.
void TestTargetStart::aModuleThatBreaksARule()
{
    const QByteArray mine = "-- mine";
    write(QStringLiteral("elsewhere/hyprconfig.lua"), mine);
    hyprconfig::core::ModuleInfo info = m_module->info();
    info.id = "other";
    for (hyprconfig::core::LocationFile &file : info.files) {
        file.path = at("elsewhere/hyprconfig.lua"); // not in the config folder
    }
    FakeModule module(info);
    TargetBridge other(QStringLiteral("other"), QStringLiteral("Other"));

    write(QStringLiteral("fake_hyprctl.reply"), R"({"version": "0.57.2"})");
    QTest::ignoreMessage(QtWarningMsg,
                         "HyprConfig: the module of other breaks the rule OutsideConfig "
                         "of core/modulecheck.h, so it is not used.");
    std::vector<StartingTarget> targets;
    targets.push_back(starting(other, module));
    targets.push_back(starting(*m_target, *m_module));
    startTargets(std::move(targets), placesWith(shippedSchemas()));

    QCOMPARE(other.status(), TargetBridge::Failed);
    QCOMPARE(other.versionState(), TargetBridge::VersionUnknown);
    QCOMPARE(other.problems().size(), 1);
    QCOMPARE(other.problems().constFirst().code, IssueCodes::SchemaInvalid);
    QCOMPARE(other.problems().constFirst().message,
             QStringLiteral("HyprConfig can't work with the files of Other."));
    QTRY_COMPARE(m_target->status(), TargetBridge::Ready);

    // Only the other target asked for the version.
    QCOMPARE(contentOf("fake_hyprctl.calls"), QByteArray("-j\tversion\n-j\tstatus\n"));
    QCOMPARE(other.status(), TargetBridge::Failed);
    QVERIFY(other.pages().isEmpty());
    QVERIFY(other.backups().isEmpty());
    for (const EditResultValue &result :
         {other.save(), other.undoLastSave(), other.acceptChangedOwnFile()}) {
        QVERIFY(!result.ok());
        QCOMPARE(result.issues.constFirst().code, IssueCodes::TargetNotReady);
    }
    QCOMPARE(contentOf("elsewhere/hyprconfig.lua"), mine);
    QVERIFY(!fs::exists(at("state")));
}

void TestTargetStart::inTheLanguageOfTheUser()
{
    using namespace hyprconfig::core::schema;
    const auto read = loadTranslation(shippedSchemas(), hyprland::kId, "pt_BR");
    const auto *portuguese = std::get_if<Translation>(&read);
    QVERIFY(portuguese != nullptr);
    const std::string_view title = portuguese->text("general.border_size", "title", "none");
    QVERIFY(title != "none");

    start(*m_target, "0.57.2", shippedSchemas(), QStringLiteral("pt_BR"));
    QTRY_COMPARE(m_target->status(), TargetBridge::Ready);
    const OptionBridge *border = m_target->option(QStringLiteral("general.border_size"));
    QCOMPARE(border->title(), QString::fromUtf8(title));

    // Nobody has written this one.
    TargetBridge other(QString::fromLatin1(hyprland::kId), QString::fromLatin1(hyprland::kName));
    start(other, "0.57.2", shippedSchemas(), QStringLiteral("xx"));
    QTRY_COMPARE(other.status(), TargetBridge::Ready);
    const QString english = other.option(QStringLiteral("general.border_size"))->title();
    QVERIFY(!english.isEmpty() && english != border->title());
}

// The options still work, in English.
void TestTargetStart::aBadTranslation()
{
    write(QStringLiteral("schemas/hyprland/i18n/pt_BR.json"), "{\n  \"locale\" }");
    const fs::path schemas = at("schemas");
    fs::copy_file(shippedSchemas() / "hyprland" / "0.57.json", schemas / "hyprland" / "0.57.json");
    QTest::ignoreMessage(
        QtWarningMsg, "HyprConfig: the translation \"i18n/pt_BR.json\" of hyprland is not valid, "
                      "at line 2. Its texts are in English.");
    start(*m_target, "0.57.2", schemas, QStringLiteral("pt_BR"));
    QTRY_COMPARE(m_target->status(), TargetBridge::Ready);
    QVERIFY(!m_target->option(QStringLiteral("general.border_size"))->title().isEmpty());
}

// From the first start to the next one: Hyprland's options go to the file that it loads, Hyprland
// is asked to reload, and an undo gives back a file that it can load too.
void TestTargetStart::aSave()
{
    write(QStringLiteral("fake_hyprctl_reload.reply"), "ok\n");
    start(*m_target, "0.57.2", shippedSchemas());
    QTRY_COMPARE(m_target->status(), TargetBridge::Ready);
    // A start writes nothing.
    QVERIFY(!fs::exists(at("config")));
    QVERIFY(!fs::exists(at("state")));

    QSignalSpy finished(m_target.get(), &TargetBridge::operationFinished);
    QVERIFY(m_target->option(QStringLiteral("general.border_size"))->set(7).ok());
    QVERIFY(m_target->option(QStringLiteral("decoration.rounding"))->set(12).ok());
    QVERIFY(m_target->save().ok());
    QTRY_COMPARE(finished.size(), 1);
    const auto saved = finished.takeFirst().constFirst().value<OperationResultValue>();
    QCOMPARE(saved.outcome, Operations::Done);
    QCOMPARE(saved.reload, Operations::ReloadDone);
    QCOMPARE(reloads(), 1);
    const QByteArray text = contentOf("config/hypr/hyprconfig.lua");
    QVERIFY(text.contains("border_size = 7"));
    QVERIFY(text.contains("rounding = 12"));
    const GeneratedFileValue shown = m_target->generatedFiles().value(0);
    QCOMPARE(shown.name, QStringLiteral("~/config/hypr/hyprconfig.lua"));
    QCOMPARE(shown.state, GeneratedFiles::Written);
    QCOMPARE(shown.text.toUtf8(), text);

    // The next start of the app.
    m_target = std::make_unique<TargetBridge>(QString::fromLatin1(hyprland::kId),
                                              QString::fromLatin1(hyprland::kName));
    start(*m_target, "0.57.2", shippedSchemas());
    QTRY_COMPARE(m_target->status(), TargetBridge::Ready);
    const OptionBridge *border = m_target->option(QStringLiteral("general.border_size"));
    QCOMPARE(border->savedValue(), QVariant(7));

    const QSignalSpy undone(m_target.get(), &TargetBridge::operationFinished);
    QVERIFY(m_target->undoLastSave().ok());
    QTRY_COMPARE(undone.size(), 1);
    QCOMPARE(undone.constFirst().constFirst().value<OperationResultValue>().outcome,
             Operations::Done);
    QVERIFY(!border->isSet());
    // The user's own config loads the file, so it stays.
    QVERIFY(fs::exists(at("config/hypr/hyprconfig.lua")));
    QVERIFY(!contentOf("config/hypr/hyprconfig.lua").contains("border_size"));
    QCOMPARE(reloads(), 2);
}

// From the text of hyprctl to the option that QML sees.
void TestTargetStart::whatTheUsersFilesSet()
{
    write(QStringLiteral("query/configerrors"), "[\n\t\"\"\n]\n");
    write(QStringLiteral("query/general.gaps_in"),
          R"({"option": "general.gaps_in", "css": "1 2 3 4", "set": true })");
    write(QStringLiteral("query/decoration.rounding"),
          R"({"option": "decoration.rounding", "int": 0, "set": false })");
    m_target.reset();
    const QByteArray hyprctl = qgetenv("HYPRCONFIG_TEST_HYPRCTL_QUERY");
    QVERIFY2(!hyprctl.isEmpty(), "run this test through ctest");
    m_module = std::make_unique<hyprland::HyprlandModule>(at("config"), hyprctl.toStdString());
    m_target = std::make_unique<TargetBridge>(QString::fromLatin1(hyprland::kId),
                                              QString::fromLatin1(hyprland::kName));
    start(*m_target, "0.57.2", shippedSchemas());
    QVERIFY(m_target->hasOutsideConfig());
    QTRY_COMPARE(m_target->status(), TargetBridge::Ready);
    QVERIFY(!m_target->outsideConfigKnown()); // Ready does not wait for it
    const OptionBridge *gaps = m_target->option(QStringLiteral("general.gaps_in"));
    QCOMPARE(gaps->effectiveSource(), OptionBridge::NotSetHere);
    constexpr std::chrono::milliseconds limit = hyprconfig::core::kOutsideTimeLimit;
    QTRY_VERIFY_WITH_TIMEOUT(m_target->outsideConfigKnown(), static_cast<int>(limit.count()));
    QCOMPARE(gaps->effectiveSource(), OptionBridge::FromOutside);
    const QVariantMap expected{
        {QStringLiteral("top"), 1},
        {QStringLiteral("right"), 2},
        {QStringLiteral("bottom"), 3},
        {QStringLiteral("left"), 4},
    };
    QCOMPARE(gaps->outsideValue().toMap(), expected);
    QCOMPARE(m_target->option(QStringLiteral("decoration.rounding"))->effectiveSource(),
             OptionBridge::FromDefault);
    // The fake does not have this one.
    QCOMPARE(m_target->option(QStringLiteral("general.border_size"))->outside(),
             OptionBridge::OutsideUnknown);
    QVERIFY(m_target->notices().isEmpty());
}

} // namespace

QTEST_GUILESS_MAIN(TestTargetStart)
#include "tst_targetstart.moc"

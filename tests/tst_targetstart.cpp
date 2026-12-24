// Tests for starting a target (core/bridge/targetstart.h), with the schemas of Hyprland that the
// app ships. ctest passes the path of a fake hyprctl in HYPRCONFIG_TEST_HYPRCTL: never the real
// one.

#include "core/bridge/optionbridge.h"
#include "core/bridge/targetbridge.h"
#include "core/bridge/targetstart.h"
#include "core/versiondetect.h"
#include "modules/hyprland/hyprland.h"

#include <filesystem>
#include <memory>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>
#include <QTest>

using namespace hyprconfig::bridge;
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
    void versions_data();
    void versions();
    void hyprlandIsNotThere();
    void badSchema();
    void noSchemas();
    void targetThatIsGone();

  private:
    void write(const QString &name, const QByteArray &content);
    // Starts `target` with the fake, which answers as Hyprland `version`.
    void start(TargetBridge &target, const QByteArray &version, const fs::path &schemas);

    std::unique_ptr<QTemporaryDir> m_home;
    std::unique_ptr<TargetBridge> m_target;
};

void TestTargetStart::init()
{
    QTest::failOnWarning(QRegularExpression(QStringLiteral(".")));
    m_home = std::make_unique<QTemporaryDir>();
    QVERIFY(m_home->isValid());
    qputenv("HOME", QFile::encodeName(m_home->path()));
    m_target = std::make_unique<TargetBridge>(QString::fromLatin1(hyprland::kId),
                                              QString::fromLatin1(hyprland::kName));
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
                            const fs::path &schemas)
{
    const QString fake = qEnvironmentVariable("HYPRCONFIG_TEST_HYPRCTL");
    QVERIFY2(!fake.isEmpty(), "run this test through ctest");
    write(QStringLiteral("fake_hyprctl.reply"), R"({"version": ")" + version + R"("})");
    startTarget(target, std::make_unique<Detector>(Kind::Hyprland, fake), schemas,
                hyprland::locations());
    QCOMPARE(target.status(), TargetBridge::Detecting); // it does not wait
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

    // hyprctl was asked once, and only for its version.
    QFile calls(m_home->filePath(QStringLiteral("fake_hyprctl.calls")));
    QVERIFY(calls.open(QIODevice::ReadOnly));
    QCOMPARE(calls.readAll(), QByteArray("-j\tversion\n"));
}

void TestTargetStart::hyprlandIsNotThere()
{
    startTarget(*m_target,
                std::make_unique<Detector>(Kind::Hyprland,
                                           m_home->filePath(QStringLiteral("no-such-program"))),
                shippedSchemas(), hyprland::locations());
    QTRY_COMPARE(m_target->status(), TargetBridge::Unsupported);
    QCOMPARE(m_target->unsupportedReason(), TargetBridge::NotInstalled);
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
    // Qt says this when it stops hyprctl.
    QTest::ignoreMessage(QtWarningMsg,
                         QRegularExpression(QStringLiteral("^QProcess: Destroyed while process")));
    m_target.reset();
    QTest::qWait(50);
}

} // namespace

QTEST_GUILESS_MAIN(TestTargetStart)
#include "tst_targetstart.moc"

// Tests for starting the version programs and reading Caelestia's version file
// (core/versiondetect.h, Detector).
//
// Never the real hyprctl or Caelestia helper: ctest passes the paths of two fakes built from
// tests/fakes/fake_version_program.cpp, in HYPRCONFIG_TEST_HYPRCTL and
// HYPRCONFIG_TEST_CAELESTIA_VERSION. Without them each test fails; there is no fallback to a
// default path or a PATH lookup (docs/testing.md). Every test runs in a new temporary HOME,
// where the fakes read what to answer and log the arguments of each call.

#include "core/versiondetect.h"

#include <chrono>
#include <memory>
#include <optional>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <string>

using namespace hyprconfig::core::version;
using namespace std::chrono_literals;

namespace {

class TestVersionDetect : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_home;
    std::unique_ptr<QTemporaryDir> m_runtime;
    QByteArray m_savedPath;

    // The fake's path from ctest, or an empty string after QFAIL.
    static QString fakePath(const char *variable)
    {
        QString path = qEnvironmentVariable(variable);
        if (path.isEmpty() || !QDir::isAbsolutePath(path)) {
            return {};
        }
        return path;
    }

    [[nodiscard]] QString homeFile(const QString &name) const { return m_home->filePath(name); }

    void writeHomeFile(const QString &name, const QByteArray &content) const
    {
        QFile file(homeFile(name));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write(content), content.size());
    }

    [[nodiscard]] QByteArray calls(const QString &fakeName) const
    {
        QFile file(homeFile(fakeName + QStringLiteral(".calls")));
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        return file.readAll();
    }

    // Starts `detector`, waits for finished() and returns its result.
    static std::optional<Result> run(Detector &detector)
    {
        std::optional<Result> result;
        int count = 0;
        // Disconnected before returning: the lambda refers to these locals.
        const QMetaObject::Connection connection =
            QObject::connect(&detector, &Detector::finished, &detector, [&](const Result &r) {
                result = r;
                ++count;
            });
        QSignalSpy spy(&detector, &Detector::finished);
        detector.start();
        const bool fromInsideStart = spy.count() != 0;
        const bool finished = !fromInsideStart && spy.wait(10000);
        // Exactly once: give a second emission a chance to show up.
        QTest::qWait(50);
        QObject::disconnect(connection);
        if (!finished || count != 1) {
            return std::nullopt;
        }
        return result;
    }

  private slots:
    void init()
    {
        m_home = std::make_unique<QTemporaryDir>();
        m_runtime = std::make_unique<QTemporaryDir>();
        QVERIFY(m_home->isValid());
        QVERIFY(m_runtime->isValid());
        qputenv("HOME", QFile::encodeName(m_home->path()));
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_home->filePath(".config")));
        qputenv("XDG_DATA_HOME", QFile::encodeName(m_home->filePath(".local/share")));
        qputenv("XDG_STATE_HOME", QFile::encodeName(m_home->filePath(".local/state")));
        qputenv("XDG_CACHE_HOME", QFile::encodeName(m_home->filePath(".cache")));
        qputenv("XDG_RUNTIME_DIR", QFile::encodeName(m_runtime->path()));
        qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
        m_savedPath = qgetenv("PATH");

        if (fakePath("HYPRCONFIG_TEST_HYPRCTL").isEmpty() ||
            fakePath("HYPRCONFIG_TEST_CAELESTIA_VERSION").isEmpty()) {
            QFAIL("HYPRCONFIG_TEST_HYPRCTL and HYPRCONFIG_TEST_CAELESTIA_VERSION must name the "
                  "fakes; run this test through ctest");
        }
    }

    void cleanup()
    {
        qputenv("PATH", m_savedPath);
        if (QTest::currentTestFailed()) {
            m_home->setAutoRemove(false);
            qInfo("Test home kept at %s", qUtf8Printable(m_home->path()));
        }
        m_home.reset();
        m_runtime.reset();
    }

    void hyprlandVersionIsDetected()
    {
        writeHomeFile(QStringLiteral("fake_hyprctl.reply"),
                      R"({"version": "0.56.2", "tag": "v0.56.2-3-g0000000", "flags": []})"
                      "\n");
        Detector detector(Kind::Hyprland, fakePath("HYPRCONFIG_TEST_HYPRCTL"));
        const auto result = run(detector);
        if (!result) {
            QFAIL("no single finished()");
        }
        QCOMPARE(result->failure, Failure::None);
        if (!result->version) {
            QFAIL("no version");
        }
        QCOMPARE(result->version->minor, 56U);
        QCOMPARE(result->version->patch, 2U);
        QCOMPARE(QByteArray::fromStdString(result->reported), QByteArray("0.56.2"));
        // Exactly these calls, with exactly the fixed arguments. Hyprland does not know the second
        // one here, and that says nothing against it.
        QCOMPARE(calls(QStringLiteral("fake_hyprctl")), QByteArray("-j\tversion\n-j\tstatus\n"));
        QVERIFY(!result->oldConfigFormat);
        QVERIFY(!detector.isRunning());
    }

    void whichConfigurationHyprlandUses_data()
    {
        QTest::addColumn<QByteArray>("status");
        QTest::addColumn<bool>("old");
        QTest::newRow("hyprland.lua") << QByteArray(R"({"configProvider": "lua"})") << false;
        QTest::newRow("hyprland.conf") << QByteArray(R"({"configProvider": "hyprlang"})") << true;
        QTest::newRow("no request like it") << QByteArray("unknown request\n") << false;
        QTest::newRow("no answer") << QByteArray("hang") << false;
    }

    // Whatever it says, the version is known.
    void whichConfigurationHyprlandUses()
    {
        QFETCH(const QByteArray, status);
        QFETCH(const bool, old);
        writeHomeFile(QStringLiteral("fake_hyprctl.reply"), R"({"version": "0.56.2"})");
        writeHomeFile(QStringLiteral("fake_hyprctl.status"), status);
        Detector detector(Kind::Hyprland, fakePath("HYPRCONFIG_TEST_HYPRCTL"));
        detector.setTimeout(500ms);
        const auto result = run(detector);
        if (!result) {
            QFAIL("no single finished()");
        }
        QCOMPARE(result->failure, Failure::None);
        QVERIFY(result->version.has_value());
        QCOMPARE(result->oldConfigFormat, old);
    }

    void caelestiaVersionIsDetected()
    {
        writeHomeFile(QStringLiteral("fake_caelestia_version.reply"),
                      "caelestia-shell\n2.6.0\n0000000000000000000000000000000000000000\nUnset\n");
        Detector detector(Kind::Caelestia, fakePath("HYPRCONFIG_TEST_CAELESTIA_VERSION"));
        const auto result = run(detector);
        if (!result) {
            QFAIL("no single finished()");
        }
        QCOMPARE(result->failure, Failure::None);
        if (!result->version) {
            QFAIL("no version");
        }
        QCOMPARE(result->version->major, 2U);
        QCOMPARE(result->version->minor, 6U);
        QCOMPARE(QByteArray::fromStdString(result->reported), QByteArray("2.6.0"));
        QCOMPARE(QByteArray::fromStdString(result->distributor), QByteArray("Unset"));
        QCOMPARE(calls(QStringLiteral("fake_caelestia_version")), QByteArray("-t\n"));
    }

    void caelestiaVersionFileComesFirst()
    {
        // The old program is still there and would give another version.
        writeHomeFile(QStringLiteral("fake_caelestia_version.reply"),
                      "caelestia-shell\n2.6.0\nrev\nUnset\n");
        writeHomeFile(QStringLiteral("shell.ini"),
                      "[Component]\nVersion=2.7.0\nDistributor=Made up\nGitRevision=0000000\n");
        Detector detector(Kind::Caelestia, fakePath("HYPRCONFIG_TEST_CAELESTIA_VERSION"),
                          homeFile(QStringLiteral("shell.ini")));
        const auto result = run(detector);
        if (!result) {
            QFAIL("no single finished()");
        }
        QCOMPARE(result->failure, Failure::None);
        QCOMPARE(QByteArray::fromStdString(result->reported), QByteArray("2.7.0"));
        QCOMPARE(QByteArray::fromStdString(result->distributor), QByteArray("Made up"));
        QVERIFY(calls(QStringLiteral("fake_caelestia_version")).isEmpty());
        QVERIFY(!detector.isRunning());
    }

    void caelestiaVersionFileIsEnough()
    {
        writeHomeFile(QStringLiteral("shell.ini"), "[Component]\nVersion=2.7.0\n");
        Detector detector(Kind::Caelestia, homeFile(QStringLiteral("no-such-program")),
                          homeFile(QStringLiteral("shell.ini")));
        const auto result = run(detector);
        if (!result) {
            QFAIL("no single finished()");
        }
        QCOMPARE(QByteArray::fromStdString(result->reported), QByteArray("2.7.0"));
    }

    void withoutTheFileTheProgramIsUsed()
    {
        writeHomeFile(QStringLiteral("fake_caelestia_version.reply"),
                      "caelestia-shell\n2.6.0\nrev\nUnset\n");
        // A relative path counts as missing, even when a file is there.
        writeHomeFile(QStringLiteral("shell.ini"), "[Component]\nVersion=2.7.0\n");
        const QString savedDir = QDir::currentPath();
        QVERIFY(QDir::setCurrent(m_home->path()));
        for (const QString &file :
             {QString(), QStringLiteral("shell.ini"), homeFile(QStringLiteral("no-such.ini"))}) {
            Detector detector(Kind::Caelestia, fakePath("HYPRCONFIG_TEST_CAELESTIA_VERSION"), file);
            const auto result = run(detector);
            if (!result) {
                QDir::setCurrent(savedDir);
                QFAIL(qPrintable(file));
            }
            QVERIFY2(result->reported == "2.6.0", qPrintable(file));
        }
        QDir::setCurrent(savedDir);
        QCOMPARE(calls(QStringLiteral("fake_caelestia_version")), QByteArray("-t\n-t\n-t\n"));
    }

    void unusableVersionFileIsNotDetected()
    {
        // The file is there, so Caelestia is installed, and the old program is not asked.
        writeHomeFile(QStringLiteral("fake_caelestia_version.reply"),
                      "caelestia-shell\n2.6.0\nrev\nUnset\n");
        writeHomeFile(QStringLiteral("broken.ini"), "not a version file\n");
        writeHomeFile(QStringLiteral("large.ini"),
                      "[Component]\nVersion=2.7.0\n" +
                          QByteArray(static_cast<qsizetype>(kMaxOutputBytes), '\n'));
        QVERIFY(QDir().mkpath(homeFile(QStringLiteral("folder.ini"))));
        for (const char *name : {"broken.ini", "large.ini", "folder.ini"}) {
            Detector detector(Kind::Caelestia, fakePath("HYPRCONFIG_TEST_CAELESTIA_VERSION"),
                              homeFile(QString::fromLatin1(name)));
            const auto result = run(detector);
            if (!result) {
                QFAIL(name);
            }
            QVERIFY2(result->failure == Failure::NotDetected, name);
            QVERIFY2(!result->version, name);
        }
        QVERIFY(calls(QStringLiteral("fake_caelestia_version")).isEmpty());
    }

    void hyprlandHasNoVersionFile()
    {
        writeHomeFile(QStringLiteral("fake_hyprctl.reply"), R"({"version": "0.56.2"})");
        writeHomeFile(QStringLiteral("shell.ini"), "[Component]\nVersion=2.7.0\n");
        Detector detector(Kind::Hyprland, fakePath("HYPRCONFIG_TEST_HYPRCTL"),
                          homeFile(QStringLiteral("shell.ini")));
        const auto result = run(detector);
        if (!result) {
            QFAIL("no single finished()");
        }
        QCOMPARE(QByteArray::fromStdString(result->reported), QByteArray("0.56.2"));
    }

    void failingProgramIsNotDetected()
    {
        // Like hyprctl when Hyprland is not running.
        writeHomeFile(QStringLiteral("fake_hyprctl.reply"), R"({"version": "0.56.2"})");
        writeHomeFile(QStringLiteral("fake_hyprctl.exit"), "1");
        Detector detector(Kind::Hyprland, fakePath("HYPRCONFIG_TEST_HYPRCTL"));
        const auto result = run(detector);
        if (!result) {
            QFAIL("no single finished()");
        }
        QCOMPARE(result->failure, Failure::NotDetected);
        QVERIFY(!result->version);
        QVERIFY(result->reported.empty());
    }

    void unreadableOutputIsNotDetected()
    {
        writeHomeFile(QStringLiteral("fake_hyprctl.reply"), "not json\n");
        Detector detector(Kind::Hyprland, fakePath("HYPRCONFIG_TEST_HYPRCTL"));
        const auto result = run(detector);
        if (!result) {
            QFAIL("no single finished()");
        }
        QCOMPARE(result->failure, Failure::NotDetected);
    }

    void tooMuchOutputIsNotDetected()
    {
        writeHomeFile(QStringLiteral("fake_hyprctl.mode"), "flood");
        Detector detector(Kind::Hyprland, fakePath("HYPRCONFIG_TEST_HYPRCTL"));
        const auto result = run(detector);
        if (!result) {
            QFAIL("no single finished()");
        }
        QCOMPARE(result->failure, Failure::NotDetected);
    }

    void hangingProgramIsKilled()
    {
        writeHomeFile(QStringLiteral("fake_hyprctl.mode"), "hang");
        Detector detector(Kind::Hyprland, fakePath("HYPRCONFIG_TEST_HYPRCTL"));
        detector.setTimeout(200ms);
        QElapsedTimer elapsed;
        elapsed.start();
        const auto result = run(detector);
        if (!result) {
            QFAIL("no single finished()");
        }
        QCOMPARE(result->failure, Failure::NotDetected);
        QVERIFY2(elapsed.elapsed() < 5000, "the timeout did not stop the program");
    }

    void missingProgramIsNotInstalled()
    {
        Detector detector(Kind::Hyprland, m_home->filePath(QStringLiteral("no-such-hyprctl")));
        const auto result = run(detector);
        if (!result) {
            QFAIL("no single finished()");
        }
        QCOMPARE(result->failure, Failure::NotInstalled);
        QVERIFY(!result->version);
    }

    void missingFileAndProgramAreNotInstalled()
    {
        Detector detector(Kind::Caelestia, homeFile(QStringLiteral("no-such-program")),
                          homeFile(QStringLiteral("no-such.ini")));
        const auto result = run(detector);
        if (!result) {
            QFAIL("no single finished()");
        }
        QCOMPARE(result->failure, Failure::NotInstalled);
    }

    void relativePathIsNeverStarted()
    {
        // A copy of the fake is reachable both through PATH and from the working directory,
        // so it would log a call if the detector ever looked it up.
        const QString bin = m_home->filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(bin));
        const QString copy = bin + QStringLiteral("/hyprctl");
        QVERIFY(QFile::copy(fakePath("HYPRCONFIG_TEST_HYPRCTL"), copy));
        QVERIFY(QFile::setPermissions(copy, QFile::ReadOwner | QFile::ExeOwner));
        qputenv("PATH", QFile::encodeName(bin));
        writeHomeFile(QStringLiteral("fake_hyprctl.reply"), R"({"version": "0.56.2"})");
        const QString savedDir = QDir::currentPath();
        QVERIFY(QDir::setCurrent(bin));

        for (const QString &program :
             {QStringLiteral("hyprctl"), QStringLiteral("./hyprctl"), QString()}) {
            Detector detector(Kind::Hyprland, program);
            const auto result = run(detector);
            if (!result) {
                QDir::setCurrent(savedDir);
                QFAIL(qPrintable(program));
            }
            QVERIFY2(result->failure == Failure::NotInstalled, qPrintable(program));
        }
        QDir::setCurrent(savedDir);
        QVERIFY(calls(QStringLiteral("fake_hyprctl")).isEmpty());
    }

    void programThatCannotStartIsNotDetected()
    {
        const QString path = m_home->filePath(QStringLiteral("not-executable"));
        writeHomeFile(QStringLiteral("not-executable"), "not a program\n");
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner));
        Detector detector(Kind::Hyprland, path);
        const auto result = run(detector);
        if (!result) {
            QFAIL("no single finished()");
        }
        QCOMPARE(result->failure, Failure::NotDetected);
    }

    void startWhileRunningIsIgnored()
    {
        writeHomeFile(QStringLiteral("fake_hyprctl.mode"), "hang");
        Detector detector(Kind::Hyprland, fakePath("HYPRCONFIG_TEST_HYPRCTL"));
        detector.setTimeout(500ms);
        int finished = 0;
        connect(&detector, &Detector::finished, this, [&] { ++finished; });
        QSignalSpy spy(&detector, &Detector::finished);
        detector.start();
        QVERIFY(detector.isRunning());
        detector.start();
        QVERIFY(spy.wait(10000));
        QTest::qWait(100);
        QCOMPARE(finished, 1);
        QCOMPARE(calls(QStringLiteral("fake_hyprctl")), QByteArray("-j\tversion\n"));
    }

    void canRunAgain()
    {
        writeHomeFile(QStringLiteral("fake_hyprctl.reply"), R"({"version": "0.56.2"})");
        Detector detector(Kind::Hyprland, fakePath("HYPRCONFIG_TEST_HYPRCTL"));
        if (!run(detector)) {
            QFAIL("no first result");
        }
        writeHomeFile(QStringLiteral("fake_hyprctl.reply"), R"({"version": "0.57.1"})");
        std::optional<Result> second;
        connect(&detector, &Detector::finished, this, [&](const Result &r) { second = r; });
        QSignalSpy spy(&detector, &Detector::finished);
        detector.start();
        QVERIFY(spy.wait(10000));
        if (!second) {
            QFAIL("no second result");
        }
        QCOMPARE(QByteArray::fromStdString(second->reported), QByteArray("0.57.1"));
    }

    void destroyingWhileRunningIsSafe()
    {
        writeHomeFile(QStringLiteral("fake_hyprctl.mode"), "hang");
        auto detector =
            std::make_unique<Detector>(Kind::Hyprland, fakePath("HYPRCONFIG_TEST_HYPRCTL"));
        int finished = 0;
        connect(detector.get(), &Detector::finished, this, [&] { ++finished; });
        detector->start();
        QTRY_VERIFY(!calls(QStringLiteral("fake_hyprctl")).isEmpty());
        detector.reset();
        QTest::qWait(100);
        QCOMPARE(finished, 0);
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestVersionDetect)
#include "tst_versiondetect.moc"

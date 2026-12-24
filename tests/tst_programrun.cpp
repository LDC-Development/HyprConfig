// Tests for running a program (core/programrun.h). The program is the fake hyprctl of
// tests/fakes/fake_version_program.cpp: it writes down its arguments, and knows only `-j version`.

#include "core/programrun.h"

#include <chrono>
#include <memory>
#include <optional>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <string>

using namespace hyprconfig::core;
using namespace std::chrono_literals;

namespace {

class TestProgramRun : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_home;
    QString m_fake;

    void writeHomeFile(const QString &name, const QByteArray &content) const
    {
        QFile file(m_home->filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write(content), content.size());
    }

    // The arguments of every call, separated by tabs, one line for each call.
    [[nodiscard]] QByteArray calls() const
    {
        QFile file(m_home->filePath(QStringLiteral("fake_hyprctl.calls")));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    [[nodiscard]] ProgramCall call() const
    {
        return {
            .program = m_fake,
            .arguments = {QStringLiteral("-j"), QStringLiteral("version")},
            .timeout = 10s,
            .maxOutputBytes = 1024,
        };
    }

    // The one result of a run, or nothing when it did not come exactly once and after start().
    static std::optional<ProgramResult> resultOf(const ProgramCall &call)
    {
        ProgramRun run(call);
        std::optional<ProgramResult> result;
        connect(&run, &ProgramRun::finished, &run,
                [&result](const ProgramResult &r) { result = r; });
        const QSignalSpy spy(&run, &ProgramRun::finished);
        run.start();
        run.start(); // does nothing
        if (!spy.isEmpty() || !QTest::qWaitFor([&spy] { return !spy.isEmpty(); }, 15000)) {
            return std::nullopt;
        }
        QTest::qWait(50); // a second result would come now
        return spy.count() == 1 ? result : std::nullopt;
    }

    static std::optional<ProgramEnd> endOf(const ProgramCall &call)
    {
        const auto result = resultOf(call);
        if (!result.has_value() || (result->end != ProgramEnd::Done && !result->output.empty())) {
            return std::nullopt; // output that may not be used
        }
        return result->end;
    }

  private slots:
    void init()
    {
        m_home = std::make_unique<QTemporaryDir>();
        QVERIFY(m_home->isValid());
        qputenv("HOME", QFile::encodeName(m_home->path()));
        m_fake = qEnvironmentVariable("HYPRCONFIG_TEST_HYPRCTL");
        if (!QDir::isAbsolutePath(m_fake)) {
            QFAIL("HYPRCONFIG_TEST_HYPRCTL must name the fake; run this test through ctest");
        }
    }

    void theOutputIsGiven()
    {
        writeHomeFile(QStringLiteral("fake_hyprctl.reply"), "one\ntwo\n");
        const auto result = resultOf(call());
        if (!result.has_value()) {
            QFAIL("no single result");
        }
        QCOMPARE(result->end, ProgramEnd::Done);
        QCOMPARE(result->output, std::string("one\ntwo\n"));
        QCOMPARE(calls(), QByteArray("-j\tversion\n"));
    }

    void anotherExitCodeFails()
    {
        writeHomeFile(QStringLiteral("fake_hyprctl.reply"), "some text");
        writeHomeFile(QStringLiteral("fake_hyprctl.exit"), "1");
        QCOMPARE(endOf(call()), ProgramEnd::Failed);
    }

    // The fake refuses these arguments, and writes them down as it got them.
    void argumentsAreNeverRead()
    {
        ProgramCall odd = call();
        odd.arguments = {QStringLiteral("$HOME; touch x"), QString(), QStringLiteral("a b")};
        QCOMPARE(endOf(odd), ProgramEnd::Failed);
        QCOMPARE(calls(), QByteArray("$HOME; touch x\t\ta b\n"));
    }

    void outputUpToTheLimit()
    {
        writeHomeFile(QStringLiteral("fake_hyprctl.reply"), QByteArray(1024, 'x'));
        QCOMPARE(endOf(call()), ProgramEnd::Done);
        writeHomeFile(QStringLiteral("fake_hyprctl.reply"), QByteArray(1025, 'x'));
        QCOMPARE(endOf(call()), ProgramEnd::Failed);
        writeHomeFile(QStringLiteral("fake_hyprctl.mode"), "flood");
        QCOMPARE(endOf(call()), ProgramEnd::Failed);
    }

    void aProgramThatHangsIsKilled()
    {
        writeHomeFile(QStringLiteral("fake_hyprctl.mode"), "hang");
        ProgramCall slow = call();
        slow.timeout = 300ms;
        QCOMPARE(endOf(slow), ProgramEnd::Failed);
        QCOMPARE(calls(), QByteArray("-j\tversion\n"));
    }

    // The limit is for the program, and not for a thread that is busy with something else.
    void aProgramThatEndsWhileNobodyLooks()
    {
        writeHomeFile(QStringLiteral("fake_hyprctl.reply"), "one");
        ProgramCall quick = call();
        quick.timeout = 1ms;
        ProgramRun run(quick);
        QSignalSpy finished(&run, &ProgramRun::finished);
        run.start();
        while (calls().isEmpty()) {
            QThread::msleep(10);
        }
        QThread::msleep(300);
        QVERIFY(finished.wait(15000));
        QTest::qWait(50);
        QCOMPARE(finished.size(), 1);
        const auto result = finished.front().front().value<ProgramResult>();
        QCOMPARE(result.end, ProgramEnd::Done);
        QCOMPARE(result.output, std::string("one"));
    }

    void nothingToStart()
    {
        ProgramCall missing = call();
        missing.program = m_home->filePath(QStringLiteral("missing"));
        QCOMPARE(endOf(missing), ProgramEnd::Missing);
        missing.program = QString();
        QCOMPARE(endOf(missing), ProgramEnd::Missing);
    }

    // Not even when it is in PATH and in the working directory.
    void aRelativePathIsNeverStarted()
    {
        const QByteArray path = qgetenv("PATH");
        const QString folder = QDir::currentPath();
        const QFileInfo fake(m_fake);
        qputenv("PATH", QFile::encodeName(fake.absolutePath()));
        QVERIFY(QDir::setCurrent(fake.absolutePath()));

        ProgramCall relative = call();
        relative.program = fake.fileName();
        const auto end = endOf(relative);

        qputenv("PATH", path);
        QVERIFY(QDir::setCurrent(folder));
        QCOMPARE(end, ProgramEnd::Missing);
        QCOMPARE(calls(), QByteArray());
    }

    void aFileThatIsNoProgramFails()
    {
        writeHomeFile(QStringLiteral("text"), "not a program");
        ProgramCall text = call();
        text.program = m_home->filePath(QStringLiteral("text"));
        QCOMPARE(endOf(text), ProgramEnd::Failed);
    }

    void destroyingItStopsTheProgram()
    {
        writeHomeFile(QStringLiteral("fake_hyprctl.mode"), "hang");
        int results = 0;
        auto run = std::make_unique<ProgramRun>(call());
        connect(run.get(), &ProgramRun::finished, this, [&results] { ++results; });
        run->start();
        QTRY_VERIFY(!calls().isEmpty());
        run.reset();
        QTest::qWait(50);
        QCOMPARE(results, 0);
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestProgramRun)
#include "tst_programrun.moc"

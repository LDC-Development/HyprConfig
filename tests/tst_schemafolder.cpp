// Tests for finding the schemas that come with the app (core/schemafolder.h), in the build tree and
// after an install. The install goes to a temporary folder, as a package build does.

#include "core/schemafolder.h"

#include <filesystem>
#include <fstream>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>
#include <QTest>
#include <set>

using hyprconfig::core::schema::findSchemaFolder;
namespace fs = std::filesystem;

namespace {

// Set by tests/CMakeLists.txt.
fs::path fromCMake(const char *name)
{
    return {QFile::encodeName(qEnvironmentVariable(name)).toStdString()};
}

std::set<fs::path> filesIn(const fs::path &folder)
{
    std::set<fs::path> files;
    for (const auto &entry : fs::recursive_directory_iterator(folder)) {
        if (entry.is_regular_file()) {
            files.insert(entry.path().lexically_relative(folder));
        }
    }
    return files;
}

class TestSchemaFolder : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

    [[nodiscard]] fs::path dir() const { return {m_dir.path().toStdString()}; }

  private slots:
    void initTestCase() { QVERIFY(m_dir.isValid()); }

    void fromTheBuildTree()
    {
        const fs::path found =
            findSchemaFolder(fromCMake("HYPRCONFIG_TEST_APP")).value_or(fs::path());
        QVERIFY(fs::is_directory(found));
        QVERIFY(fs::equivalent(found, fromCMake("HYPRCONFIG_TEST_SCHEMAS")));
    }

    void afterAnInstall()
    {
        const fs::path root = dir() / "package";
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("DESTDIR"), QString::fromStdString(root.string()));
        QProcess install;
        install.setProcessEnvironment(environment);
        install.start(qEnvironmentVariable("HYPRCONFIG_TEST_CMAKE"),
                      {QStringLiteral("--install"), qEnvironmentVariable("HYPRCONFIG_TEST_BUILD")});
        QVERIFY(install.waitForFinished());
        QCOMPARE(install.exitCode(), 0);

        const fs::path bin = fromCMake("HYPRCONFIG_TEST_BIN").relative_path();
        const fs::path app = root / bin / "hyprconfig";
        QVERIFY(fs::is_regular_file(app));
        const fs::path found = findSchemaFolder(app).value_or(fs::path());
        QVERIFY(found.string().starts_with(root.string()));

        // Every schema and translation, and nothing else of the folder.
        std::set<fs::path> expected = filesIn(fromCMake("HYPRCONFIG_TEST_SCHEMAS"));
        std::erase_if(expected, [](const fs::path &file) { return file.extension() != ".json"; });
        QVERIFY(!expected.empty());
        QCOMPARE(filesIn(found), expected);
    }

    void nowhereElse()
    {
        const fs::path bin = dir() / "alone/bin";
        fs::create_directories(bin);
        QVERIFY(!findSchemaFolder(bin / "hyprconfig"));
        // Not from the current folder, and not from a file with that name.
        QVERIFY(!findSchemaFolder("hyprconfig"));
        QVERIFY(!findSchemaFolder(fs::path()));
        std::ofstream(bin / "schemas") << "text";
        QVERIFY(!findSchemaFolder(bin / "hyprconfig"));
    }

    void ofTheRunningProgram()
    {
        // The tests are in a folder of their own, without schemas.
        QVERIFY(!findSchemaFolder());
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestSchemaFolder)

#include "tst_schemafolder.moc"

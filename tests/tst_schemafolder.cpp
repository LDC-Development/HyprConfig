// Tests for finding what the app needs (core/schemafolder.h and core/appplaces.h), in the build
// tree and after an install. The install goes to a temporary folder, as a package build does.

#include "core/appplaces.h"
#include "core/schemafolder.h"
#include "core/versiondetect.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <QByteArray>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>
#include <QTest>
#include <set>
#include <string>
#include <utility>
#include <vector>

using hyprconfig::core::AppPlaces;
using hyprconfig::core::findAppPlaces;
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

    // An app in the build tree never asks the Hyprland that is running.
    void placesInTheBuildTree()
    {
        const fs::path app = fromCMake("HYPRCONFIG_TEST_APP");
        const AppPlaces places = findAppPlaces(app);
        QCOMPARE(places.schemas, app.parent_path() / "schemas");
        QCOMPARE(places.hyprctl, app.parent_path() / "fake-hyprctl");
        QCOMPARE(places.state, app.parent_path() / "state");
        QCOMPARE(places.config, app.parent_path() / "config");
        // Only the programs of the system: it opens no file of the user.
        QCOMPARE(places.programs.entries, (std::vector<fs::path>{"/usr/local/share/applications",
                                                                 "/usr/share/applications"}));
        QCOMPARE(places.programs.programs, (std::vector<fs::path>{"/usr/local/bin", "/usr/bin"}));

        // The stand-in answers what the app asks, and nothing else.
        for (const auto &[arguments, code] : {
                 std::pair{QStringList{QStringLiteral("-j"), QStringLiteral("version")}, 0},
                 std::pair{QStringList{QStringLiteral("reload")}, 0},
                 std::pair{QStringList{QStringLiteral("dispatch"), QStringLiteral("exit")}, 64},
             }) {
            QProcess standIn;
            standIn.start(QString::fromStdString(places.hyprctl.string()), arguments);
            QVERIFY(standIn.waitForFinished());
            QCOMPARE(standIn.exitCode(), code);
            const QByteArray answer = standIn.readAllStandardOutput();
            QCOMPARE(hyprconfig::core::version::parseHyprctlVersion(answer.toStdString())
                         .version.has_value(),
                     arguments.size() == 2 && code == 0);
        }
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

        const AppPlaces places = findAppPlaces(app);
        QCOMPARE(places.schemas, found);
        QCOMPARE(places.hyprctl, fs::path("/usr/bin/hyprctl"));
        QCOMPARE(places.state, fromCMake("XDG_STATE_HOME") / "hyprconfig");
        QCOMPARE(places.config, fromCMake("XDG_CONFIG_HOME"));

        // Where the menus and the shell look for programs.
        const auto programsWith = [&app](const char *data, const char *path, const char *desktop) {
            qputenv("XDG_DATA_DIRS", data);
            qputenv("PATH", path);
            qputenv("XDG_CURRENT_DESKTOP", desktop);
            return findAppPlaces(app).programs;
        };
        const std::array kept{
            qgetenv("XDG_DATA_DIRS"),
            qgetenv("PATH"),
            qgetenv("XDG_CURRENT_DESKTOP"),
        };
        const auto some = programsWith("/one:two::/three/", "/bin/a:.::b:/c", "Hyprland:wlroots");
        const auto usual = programsWith("", "", "");
        programsWith(kept[0], kept[1], kept[2]);
        const fs::path own = fromCMake("XDG_DATA_HOME") / "applications";
        QCOMPARE(some.entries,
                 (std::vector<fs::path>{own, "/one/applications", "/three/applications"}));
        QCOMPARE(some.programs, (std::vector<fs::path>{"/bin/a", "/c"}));
        QCOMPARE(some.desktops, (std::vector<std::string>{"Hyprland", "wlroots"}));
        QCOMPARE(usual.entries, (std::vector<fs::path>{own, "/usr/local/share/applications",
                                                       "/usr/share/applications"}));
        QVERIFY(usual.programs.empty() && usual.desktops.empty());

        // `..` after a link leads to the folder above the one that the link names, for the app as
        // for Hyprland. Without it, the path stays as the user wrote it.
        const fs::path real = fs::canonical(root) / "real";
        fs::create_directories(real / "inside");
        fs::create_directory_symlink(real / "inside", root / "link");
        const QByteArray before = qgetenv("XDG_CONFIG_HOME");
        const auto configFrom = [&app](const fs::path &folder) {
            qputenv("XDG_CONFIG_HOME", QByteArray::fromStdString(folder.string()));
            return findAppPlaces(app).config;
        };
        const fs::path withSteps = configFrom(root / "link" / ".." / "config");
        const fs::path withLink = configFrom(root / "link");
        const fs::path twoSteps = configFrom(root / "link/../inside/./new/config");
        // Nothing can open this one, so it leads nowhere else.
        const fs::path nowhere = root / "missing/../config";
        const fs::path fromNowhere = configFrom(nowhere);

        // The same for the home folder.
        const QByteArray home = qgetenv("HOME");
        const QByteArray state = qgetenv("XDG_STATE_HOME");
        qputenv("HOME", QByteArray::fromStdString((root / "link" / "..").string()));
        const fs::path relative = configFrom("relative");
        qunsetenv("XDG_CONFIG_HOME");
        qunsetenv("XDG_STATE_HOME");
        const AppPlaces atHome = findAppPlaces(app);
        // Never the folder that the app was started in. Without a place for the backups, there is
        // no config folder either.
        std::vector<AppPlaces> homeless;
        for (const char *folder : {".", "..", "relative", ""}) {
            qputenv("HOME", folder);
            homeless.push_back(findAppPlaces(app));
        }
        qunsetenv("HOME");
        homeless.push_back(findAppPlaces(app));
        qputenv("XDG_CONFIG_HOME", before);
        homeless.push_back(findAppPlaces(app));
        qputenv("HOME", home);
        qputenv("XDG_STATE_HOME", state);
        qputenv("XDG_CONFIG_HOME", before);
        QCOMPARE(withSteps, real / "config");
        QCOMPARE(withLink, root / "link");
        QCOMPARE(twoSteps, real / "inside/new/config");
        QCOMPARE(fromNowhere, nowhere);
        QCOMPARE(relative, real / ".config");
        QCOMPARE(atHome.config, real / ".config");
        QCOMPARE(atHome.state, real / ".local/state/hyprconfig");
        for (const AppPlaces &none : homeless) {
            QCOMPARE(none.config, fs::path());
            QCOMPARE(none.state, fs::path());
        }

        // One sign of a build next to the program is enough to keep it away from the real ones,
        // also when the installed schemas are there.
        const fs::path standIn = root / bin / "fake-hyprctl";
        const auto isBuild = [&] {
            const AppPlaces now = findAppPlaces(app);
            return now.hyprctl == standIn && now.state == root / bin / "state" &&
                   now.config == root / bin / "config";
        };
        std::ofstream(standIn) << "text";
        QVERIFY(isBuild());
        fs::remove(standIn);
        QVERIFY(!isBuild());
        fs::create_directory(root / bin / "schemas");
        QVERIFY(isBuild());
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
        // A copy of the program somewhere else asks no real hyprctl either.
        QCOMPARE(findAppPlaces(bin / "hyprconfig").schemas, fs::path());
        QCOMPARE(findAppPlaces(bin / "hyprconfig").hyprctl, bin / "fake-hyprctl");
        QCOMPARE(findAppPlaces(bin / "hyprconfig").config, bin / "config");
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

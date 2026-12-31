// Tests for the programs that the user can pick a command from (core/installedprograms.h,
// docs/contracts/ui-bridge.md §4.2).
//
// Every program here is an empty file in a new temporary folder, and no test runs one. The only
// thing that runs is /bin/sh with its own `printf`, to see what a shell makes of the quotes.

#include "core/commandtext.h"
#include "core/installedprograms.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <QByteArray>
#include <QByteArrayList>
#include <QDir>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <string>
#include <string_view>
#include <vector>

using namespace hyprconfig::core;
namespace fs = std::filesystem;

namespace {

class InstalledProgramsTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_folder;
    fs::path m_root;
    ProgramPlaces m_places;

    static void put(const fs::path &path, std::string_view text)
    {
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    }
    void addProgram(const char *name) const
    {
        put(m_root / "bin" / name, "");
        fs::permissions(m_root / "bin" / name, fs::perms::owner_all);
    }
    // A `.desktop` file with these lines. `<root>` is the folder of the test.
    void putEntry(const char *path, const QByteArray &lines, const char *name = "X") const
    {
        put(m_root / path, "[Desktop Entry]\nType=Application\nName=" + std::string(name) + "\n" +
                               inPlace(lines).toStdString());
    }
    [[nodiscard]] QByteArray inPlace(QByteArray text) const
    {
        return text.replace("<root>", QByteArray::fromStdString(m_root.string()));
    }

    // Such as `Files: dolphin`.
    [[nodiscard]] QStringList choices(std::string_view language = {}) const
    {
        QStringList all;
        for (const CommandChoice &one : installedPrograms(m_places, language)) {
            all.append(QString::fromStdString(one.name + ": " + one.command));
        }
        return all;
    }

  private slots:
    void init()
    {
        m_folder = std::make_unique<QTemporaryDir>();
        QVERIFY(m_folder->isValid());
        m_root = m_folder->path().toStdString();
        m_places = {
            .entries = {m_root / "user", m_root / "system"},
            .programs = {m_root / "missing", m_root / "bin"},
            .desktops = {"Hyprland"},
        };
        for (const char *name : {"kitty", "sh", "env", "a=b", "time", "-x", "+x", "%x"}) {
            addProgram(name);
        }
        put(m_root / "bin" / "data", "not a program");
    }

    void commands_data()
    {
        QTest::addColumn<QByteArray>("lines");
        QTest::addColumn<QByteArray>("command"); // empty when the program is left out
        const auto row = [](const char *name, const char *lines, const char *command) {
            QTest::newRow(name) << QByteArray(lines) << QByteArray(command);
        };
        const char *const none = "";
        row("a program", "Exec=kitty\n", "kitty");
        row("its path", "Exec=<root>/bin/kitty -1\n", "<root>/bin/kitty -1");
        row("spaces", " Exec =  kitty   -1 \r\n", "kitty -1");
        row("a comment", "#Exec=sh\nExec=kitty", "kitty");
        row("only the last one", "Exec=sh\nExec=kitty\n", "kitty"); // as GLib does
        row("another command of it", "Exec=kitty\n[Desktop Action new]\nExec=sh\n", "kitty");

        // What a menu fills in when it opens no file.
        row("files", "Exec=kitty %U\n", "kitty");
        row("all of them", "Exec=kitty %f %F %u %U %i %d %D %n %N %v %m -1\n", "kitty -1");
        row("inside an argument", "Exec=kitty --open=%u\n", "kitty --open=");
        row("the name and the file", "Exec=kitty -T %c %k\n", "kitty -T X <root>/user/x.desktop");
        row("a percent sign", "Exec=kitty 100%%\n", "kitty 100%");
        row("no such code", "Exec=kitty %z\n", none);
        row("half a code", "Exec=kitty %\n", none);
        row("only codes", "Exec=%U\n", none);

        // Each argument stays one, and nothing in it means anything to the shell.
        // NOLINTNEXTLINE(modernize-raw-string-literal): moc does not read it as one.
        row("quotes", "Exec=kitty \"a b\" \"\\\\$HOME\" \"\\\\`id\\\\`\" \"\\\\\"\" \"\\\\\\\\\"",
            "kitty 'a b' '$HOME' '`id`' '\"' '\\'");
        row("single quotes", "Exec=sh -c 'echo \"$HOME\"; id'", "sh -c 'echo \"$HOME\"; id'");
        row("a single quote", "Exec=kitty \"it's\"", "kitty 'it'\\''s'");
        row("quotes inside", "Exec=kitty --title=\"a b\"c", "kitty '--title=a bc'");
        row("an empty argument", "Exec=kitty \"\"", "kitty ''");
        row("marks", "Exec=kitty ; id | x > y & ~ * ? # ! { } (z)\n",
            "kitty ';' id '|' x '>' y '&' '~' '*' '?' '#' '!' '{' '}' '(z)'");
        row("a quote that does not end", "Exec=kitty \"a b", none);
        row("a variable", "Exec=env A=b kitty\n", "env A=b kitty");
        row("a program like a variable", "Exec=a=b c=d\n", "'a=b' c=d");
        row("a program like a keyword", "Exec=time time\n", "'time' time");
        row("a folder to start in", "Exec=kitty\nPath=/opt/My App\n", "env -C '/opt/My App' kitty");
        row("no folder", "Exec=kitty\nPath=\n", "kitty");
        row("a program like an option", "Exec=-x -x\n", "'-x' -x");
        row("another one", "Exec=+x\n", "'+x'");
        row("a program like a job", "Exec=%%x\n", none);
        // For `env`, these are no programs.
        row("a folder, and like a variable", "Exec=a=b sh\nPath=/tmp\n", none);
        row("a folder, and like an option", "Exec=-x sh\nPath=/tmp\n", none);
        row("other letters", "Exec=kitty \u00C1rea\n", "kitty '\u00C1rea'");

        // What the app would refuse (docs/contracts/schema-format.md §5.3).
        row("a hidden character", "Exec=kitty a\u202Eb\n", none);
        // NOLINTNEXTLINE(modernize-raw-string-literal): as above.
        row("a line break", "Exec=kitty \"a\\nb\"", none);

        row("no command", "", none);
        row("an empty one", "Exec=\n", none);
        row("not installed", "Exec=foot\n", none);
        row("can't be run", "Exec=data\n", none);
        row("a relative path", "Exec=bin/kitty\n", none);
        row("what it tries is there", "Exec=kitty\nTryExec=sh\n", "kitty");
        row("what it tries is not", "Exec=kitty\nTryExec=foot\n", none);

        row("needs a terminal", "Exec=kitty\nTerminal=true\n", none);
        row("needs none", "Exec=kitty\nTerminal=false\n", "kitty");
        row("not for a menu", "Exec=kitty\nNoDisplay=true\n", none);
        row("removed", "Exec=kitty\nHidden=true\n", none);
        row("for another desktop", "Exec=kitty\nOnlyShowIn=KDE;GNOME;\n", none);
        row("for this one", "Exec=kitty\nOnlyShowIn=KDE;Hyprland;\n", "kitty");
        row("not for this one", "Exec=kitty\nNotShowIn=Hyprland\n", none);
        row("not for another", "Exec=kitty\nNotShowIn=KDE;\n", "kitty");
    }
    void commands()
    {
        QFETCH(const QByteArray, lines);
        QFETCH(const QByteArray, command);
        putEntry("user/x.desktop", lines);
        const auto all = installedPrograms(m_places, {});
        QCOMPARE(all.size(), command.isEmpty() ? std::size_t{0} : std::size_t{1});
        if (!all.empty()) {
            QCOMPARE(QByteArray::fromStdString(all.front().command), inPlace(command));
            QVERIFY(schema::isCommand(all.front().command));
        }
    }

    // The app promises that each argument is plain text for the shell. So this asks one.
    void aShellReadsEachArgumentAsText()
    {
        const std::vector<std::string> odd = {
            "a b",
            "$HOME",
            "$(touch made)",
            "`touch made`",
            "; touch made",
            "| touch made",
            "it's",
            "'",
            "''",
            "\"",
            "\\",
            "\\'",
            "~",
            "*",
            "a=b",
            "#",
            "!",
            "{a,b}",
            "[float]",
            "&& touch made",
            "> made",
            "",
            "%s %d",
            "-n",
            "a\nb\tc",
            "\u00C1rea \U0001F600",
            "$'x'",
            "\\n",
            "time",
        };
        std::vector<std::string> arguments{"printf", "%s\\0"};
        arguments.insert(arguments.end(), odd.begin(), odd.end());
        const QTemporaryDir empty;
        QVERIFY(empty.isValid());
        QProcess shell;
        shell.setWorkingDirectory(empty.path());
        shell.start(QStringLiteral("/bin/sh"),
                    {QStringLiteral("-c"), QString::fromStdString(shellCommand(arguments))});
        QVERIFY(shell.waitForFinished());
        QCOMPARE(shell.readAllStandardError(), QByteArray());
        QByteArrayList got = shell.readAllStandardOutput().split('\0');
        QCOMPARE(got.takeLast(), QByteArray());
        QByteArrayList expected;
        for (const std::string &one : odd) {
            expected.append(QByteArray::fromStdString(one));
        }
        QCOMPARE(got, expected);
        QVERIFY(fs::is_empty(empty.path().toStdString()));
    }

    void names()
    {
        putEntry("user/x.desktop",
                 "Exec=kitty\nName[pt]=Arquivos\nName[pt_BR]=Pastas\nName[de]=\nName[fr]=a\\nb\n",
                 "Files");
        QCOMPARE(choices(), QStringList{QStringLiteral("Files: kitty")});
        QCOMPARE(choices("pt_BR"), QStringList{QStringLiteral("Pastas: kitty")});
        QCOMPARE(choices("pt_PT"), QStringList{QStringLiteral("Arquivos: kitty")});
        QCOMPARE(choices("de"), QStringList{QStringLiteral("Files: kitty")});
        QCOMPARE(choices("fr"),
                 QStringList{QStringLiteral("Files: kitty")}); // that one has two lines
    }

    // It is shown next to the command, so it may not change how that one looks.
    void namesThatTurnTheTextAround()
    {
        // NOLINTBEGIN(misc-misleading-bidirectional): they are what this is about.
        for (const char *name :
             {"X \u202E", "\u202AX", "\u2066X", "X\u2069", "\u061CX", "\u200EX", "X\u200F"}) {
            // NOLINTEND(misc-misleading-bidirectional)
            putEntry("user/x.desktop", "Exec=kitty\n", name);
            QCOMPARE(choices(), QStringList());
        }
        // Then the name of another language counts.
        putEntry("user/x.desktop", "Exec=kitty\nName[he]=\u05D0\u200F\n", "Files");
        QCOMPARE(choices("he_IL"), QStringList{QStringLiteral("Files: kitty")});
        // Persian needs this one, and it stays where it is.
        putEntry("user/x.desktop", "Exec=kitty\n", "\u0646\u0631\u0645\u200C\u0627");
        QCOMPARE(choices(), QStringList{QStringLiteral("\u0646\u0631\u0645\u200C\u0627: kitty")});
    }

    void filesThatAreNoProgram()
    {
        put(m_root / "user/link.desktop", "[Desktop Entry]\nType=Link\nName=X\nExec=kitty\n");
        put(m_root / "user/group.desktop", "[Other]\nType=Application\nName=X\nExec=kitty\n");
        put(m_root / "user/bytes.desktop",
            "[Desktop Entry]\nType=Application\nName=\xFF\nExec=kitty\n");
        putEntry("user/no-name.desktop", "Exec=kitty\n", "");
        putEntry("user/other.txt", "Exec=kitty\n");
        putEntry("user/large.desktop", "Exec=kitty\n#" + QByteArray(qsizetype{1024} * 1024, 'x'));
        fs::create_directories(m_root / "user/folder.desktop");
        QCOMPARE(choices(), QStringList());
        put(m_root / "user/action.desktop",
            "[Desktop Entry]\nType=Application\nName=X\n[Desktop Action new]\nExec=kitty\n");
        QCOMPARE(choices(), QStringList());
        // Something before the group does not matter.
        put(m_root / "user/later.desktop",
            "# x\n\n[Other]\nExec=sh\n[Desktop Entry]\nType=Application\nName=X\nExec=kitty");
        QCOMPARE(choices(), QStringList{QStringLiteral("X: kitty")});
    }

    // As in a menu, a file of the user takes the place of the one of the system.
    void theFirstFolderCounts()
    {
        putEntry("system/a.desktop", "Exec=kitty\n", "System");
        putEntry("user/a.desktop", "Exec=sh\n", "User");
        putEntry("system/kde/b.desktop", "Exec=kitty\n", "Hidden by the user");
        putEntry("user/kde-b.desktop", "Hidden=true\n");
        putEntry("system/1/2/3/4/c.desktop", "Exec=kitty\n", "Deep");
        putEntry("system/1/2/3/4/5/d.desktop", "Exec=kitty\n", "Too deep");
        QCOMPARE(choices(),
                 (QStringList{QStringLiteral("Deep: kitty"), QStringLiteral("User: sh")}));
        m_places.entries.clear();
        QCOMPARE(choices(), QStringList());
    }

    void theOrderOfTheNames()
    {
        putEntry("user/1.desktop", "Exec=kitty\n", "Zebra");
        putEntry("user/2.desktop", "Exec=kitty\n", "banana");
        putEntry("user/3.desktop", "Exec=kitty\n", "\u00C1gua");
        putEntry("user/4.desktop", "Exec=kitty -2\n", "Banana");
        putEntry("user/5.desktop", "Exec=kitty\n", "Zebra"); // the same as the first one
        const QStringList all = choices("pt_BR");
        QCOMPARE(all.size(), 4);
        QCOMPARE(all.at(0), QStringLiteral("\u00C1gua: kitty"));
        QCOMPARE(all.at(1), QStringLiteral("banana: kitty"));
        QCOMPARE(all.at(2), QStringLiteral("Banana: kitty -2"));
        QCOMPARE(all.at(3), QStringLiteral("Zebra: kitty"));
    }

    void whatIsInstalled()
    {
        QVERIFY(isInstalled("kitty", m_places.programs));
        QVERIFY(!isInstalled("foot", m_places.programs));
        QVERIFY(!isInstalled("data", m_places.programs)); // no program
        QVERIFY(!isInstalled("", m_places.programs));
        QVERIFY(!isInstalled("..", m_places.programs));
        QVERIFY(!isInstalled("../bin/kitty", m_places.programs));
        QVERIFY(isInstalled((m_root / "bin/kitty").string(), {}));
        QVERIFY(!isInstalled((m_root / "bin").string(), {}));
        QVERIFY(!isInstalled("kitty", {}));
        // Not one in the folder that the app was started in.
        const QString before = QDir::currentPath();
        QVERIFY(QDir::setCurrent(m_folder->path()));
        const bool fromHere = isInstalled("bin/kitty", m_places.programs);
        QVERIFY(QDir::setCurrent(before));
        QVERIFY(!fromHere);
    }
};

} // namespace

QTEST_GUILESS_MAIN(InstalledProgramsTest)
#include "tst_installedprograms.moc"

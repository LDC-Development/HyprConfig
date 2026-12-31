// Tests for writing a whole file at once (core/atomicfile.h).

#include "core/atomicfile.h"
#include "core/json.h"

#include <filesystem>
#include <memory>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <string>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
namespace fs = std::filesystem;

namespace {

std::string contentOf(const fs::path &path)
{
    auto read = json::readFile(path, std::size_t{1024} * 1024);
    const auto *bytes = std::get_if<std::string>(&read);
    return bytes != nullptr ? *bytes : std::string("<unreadable>");
}

fs::perms modeOf(const fs::path &path)
{
    return fs::status(path).permissions() & fs::perms::mask;
}

class TestAtomicFile : public QObject
{
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> m_home;
    std::unique_ptr<QTemporaryDir> m_runtime;

    [[nodiscard]] fs::path home() const { return {m_home->path().toStdString()}; }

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
    }

    void cleanup()
    {
        if (QTest::currentTestFailed()) {
            m_home->setAutoRemove(false);
            qInfo("Test home kept at %s", qUtf8Printable(m_home->path()));
        }
        m_home.reset();
        m_runtime.reset();
    }

    void createsANewFile()
    {
        const auto path = home() / "new.json";
        QVERIFY(writeFileAtomically(path, "{}\n"));
        QCOMPARE(contentOf(path), std::string("{}\n"));
    }

    void writesAnEmptyFile()
    {
        const auto path = home() / "empty";
        QVERIFY(writeFileAtomically(path, ""));
        QVERIFY(fs::is_regular_file(path));
        QCOMPARE(fs::file_size(path), std::uintmax_t{0});
    }

    void replacesTheWholeContent()
    {
        const auto path = home() / "file";
        QVERIFY(writeFileAtomically(path, "a much longer first content\n"));
        QVERIFY(writeFileAtomically(path, "short"));
        QCOMPARE(contentOf(path), std::string("short"));
    }

    void keepsBytesAsTheyAre()
    {
        std::string bytes;
        for (int i = 0; i < 256; ++i) {
            bytes += static_cast<char>(i);
        }
        const auto path = home() / "binary";
        QVERIFY(writeFileAtomically(path, bytes));
        QCOMPARE(contentOf(path), bytes);
    }

    void keepsThePermissionsOfAnExistingFile()
    {
        const auto path = home() / "private";
        QVERIFY(writeFileAtomically(path, "old"));
        fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write);
        QVERIFY(writeFileAtomically(path, "new"));
        QCOMPARE(modeOf(path), fs::perms::owner_read | fs::perms::owner_write);
    }

    void usesTheGivenPermissions()
    {
        const auto path = home() / "given";
        QVERIFY(writeFileAtomically(path, "old"));
        fs::permissions(path, fs::perms::owner_all | fs::perms::group_read);
        QVERIFY(writeFileAtomically(path, "new", fs::perms::owner_read | fs::perms::owner_write));
        QCOMPARE(modeOf(path), fs::perms::owner_read | fs::perms::owner_write);

        const auto fresh = home() / "fresh";
        QVERIFY(writeFileAtomically(fresh, "x", fs::perms::owner_read));
        QCOMPARE(modeOf(fresh), fs::perms::owner_read);
    }

    void followsASymbolicLink()
    {
        // Dotfiles managed with stow and similar tools are links into another folder.
        const auto real = home() / "dotfiles" / "shell.json";
        fs::create_directories(real.parent_path());
        QVERIFY(writeFileAtomically(real, "old"));
        const auto link = home() / "shell.json";
        fs::create_symlink(real, link);

        QVERIFY(writeFileAtomically(link, "new"));
        QVERIFY(fs::is_symlink(fs::symlink_status(link)));
        QCOMPARE(contentOf(real), std::string("new"));
    }

    void failsWhenTheFolderIsMissing()
    {
        const auto path = home() / "missing" / "file";
        QVERIFY(!writeFileAtomically(path, "x"));
        QVERIFY(!fs::exists(path.parent_path()));
    }

    void createsTheMissingFolders()
    {
        fs::create_directory(home() / "there");
        std::vector<fs::path> created;
        QVERIFY(createParentFolders(home() / "there/a/b/file", created));
        QCOMPARE(created, (std::vector<fs::path>{home() / "there/a", home() / "there/a/b"}));
        // The same permissions as any other new folder.
        QCOMPARE(modeOf(home() / "there/a"), modeOf(home() / "there"));
        QCOMPARE(modeOf(home() / "there/a/b"), modeOf(home() / "there"));
        QVERIFY(!fs::exists(home() / "there/a/b/file"));

        // Nothing is left to do.
        created.clear();
        QVERIFY(createParentFolders(home() / "there/a/b/file", created));
        QVERIFY(created.empty());
    }

    void createsFoldersBehindALink()
    {
        fs::create_directory(home() / "dotfiles");
        fs::create_directory_symlink(home() / "dotfiles", home() / "config");
        std::vector<fs::path> created;
        QVERIFY(createParentFolders(home() / "config/a/file", created));
        QCOMPARE(created, (std::vector<fs::path>{home() / "config/a"}));
        QVERIFY(fs::is_directory(home() / "dotfiles/a"));
    }

    void createsNoFolderWhereSomethingElseIs()
    {
        QVERIFY(writeFileAtomically(home() / "file", "x"));
        fs::create_symlink(home() / "nowhere", home() / "broken");
        std::vector<fs::path> created;
        QVERIFY(!createParentFolders(home() / "file/a/b", created));
        QVERIFY(!createParentFolders(home() / "broken/a/b", created));
        QVERIFY(created.empty());
        QVERIFY(!fs::exists(home() / "nowhere"));
        QCOMPARE(contentOf(home() / "file"), std::string("x"));
    }

    void saysWhatCanBeReplaced()
    {
        if (geteuid() == 0) {
            QSKIP("root can write everywhere");
        }
        const fs::path folder = home() / "folder";
        const fs::path file = folder / "file";
        fs::create_directory(folder);
        QVERIFY(writeFileAtomically(file, "x"));
        fs::create_symlink("folder/file", home() / "link");
        fs::create_symlink("folder/later", home() / "broken");
        fs::create_symlink("circle", home() / "circle");
        QVERIFY(canReplaceFile(file) && canReplaceFile(home() / "link"));
        QVERIFY(canReplaceFile(home() / "broken") && canReplaceFile(folder / "a/b/file"));
        // Nobody forbids these. They fail for another reason.
        QVERIFY(canReplaceFile(home() / "circle") && canReplaceFile(file / "file"));

        fs::permissions(file, fs::perms::owner_read);
        QVERIFY(!canReplaceFile(file) && !canReplaceFile(home() / "link"));
        QVERIFY(canReplaceFile(home() / "broken"));

        fs::permissions(file, fs::perms::owner_all);
        fs::permissions(folder, fs::perms::owner_read | fs::perms::owner_exec);
        const bool any = canReplaceFile(file) || canReplaceFile(home() / "link") ||
                         canReplaceFile(home() / "broken") || canReplaceFile(folder / "a/b/file");
        fs::permissions(folder, fs::perms::none);
        const bool hidden = canReplaceFile(folder / "a/b/file");
        fs::permissions(folder, fs::perms::owner_all);
        QVERIFY(!any && !hidden);
    }

    void aLimitOnlyTakesAway()
    {
        constexpr fs::perms kPrivate = fs::perms::owner_read | fs::perms::owner_write;
        constexpr fs::perms kGroup = kPrivate | fs::perms::group_read;
        const mode_t old = ::umask(0022);
        const bool one = writeFileAtomically(home() / "one", "x", {}, kGroup);
        const bool two = writeFileAtomically(home() / "two", "x", {}, fs::perms::all);
        ::umask(0077);
        const bool three = writeFileAtomically(home() / "three", "x", {}, kGroup);
        ::umask(old);
        QVERIFY(one && two && three);
        QVERIFY(modeOf(home() / "one") == kGroup);
        QVERIFY(modeOf(home() / "two") == (kGroup | fs::perms::others_read));
        QVERIFY(modeOf(home() / "three") == kPrivate);
    }

    void leavesNoTemporaryFiles()
    {
        const auto path = home() / "file";
        QVERIFY(writeFileAtomically(path, "one"));
        QVERIFY(writeFileAtomically(path, "two"));
        QCOMPARE(
            QDir(m_home->path())
                .entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot),
            QStringList{"file"});
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestAtomicFile)

#include "tst_atomicfile.moc"

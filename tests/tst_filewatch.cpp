// Tests for noticing that a file changed (core/filewatch.h). They wait for the real watcher of the
// system, in a new temporary folder.

#include "core/filewatch.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <QFile>
#include <QIODevice>
#include <QObject>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>
#include <QTest>
#include <string_view>
#include <unistd.h>
#include <vector>

using hyprconfig::core::FileWatch;
namespace fs = std::filesystem;

// The two states of a test: how the files are before, and what another program does to them.
using Step = std::function<void(const fs::path &root)>;
Q_DECLARE_METATYPE(Step)

namespace {

constexpr int kLongEnough = 5000;
// Longer than a change takes to be told, to see that none is.
constexpr int kNothingComes = 200;

void write(const fs::path &path, std::string_view text)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

// As an atomic save does.
void replace(const fs::path &path, std::string_view text)
{
    const fs::path other = path.string() + ".new";
    write(other, text);
    fs::rename(other, path);
}

class TestFileWatch : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_folder;
    fs::path m_root;

  private slots:
    void init()
    {
        QTest::failOnWarning(QRegularExpression(QStringLiteral(".")));
        m_folder = std::make_unique<QTemporaryDir>();
        QVERIFY(m_folder->isValid());
        m_root = m_folder->path().toStdString();
    }

    // The watched file is always `app/file`, a link in some of them.
    void changes_data()
    {
        const Step file = [](const fs::path &root) { write(root / "app/file", "1"); };
        const Step folder = [](const fs::path &root) { fs::create_directory(root / "app"); };
        const Step none = [](const fs::path &) {};
        const Step link = [](const fs::path &root) {
            write(root / "dots/real", "1");
            fs::create_directory(root / "app");
            fs::create_symlink("../dots/real", root / "app/file");
        };
        QTest::addColumn<Step>("before");
        QTest::addColumn<Step>("change");
        QTest::newRow("written") << file << Step([](const fs::path &root) {
            write(root / "app/file", "2");
        });
        QTest::newRow("replaced") << file << Step([](const fs::path &root) {
            replace(root / "app/file", "2");
        });
        QTest::newRow("removed") << file << Step([](const fs::path &root) {
            fs::remove(root / "app/file");
        });
        QTest::newRow("new") << folder
                             << Step([](const fs::path &root) { write(root / "app/file", "2"); });
        QTest::newRow("new, with its folder")
            << none << Step([](const fs::path &root) { write(root / "app/file", "2"); });
        QTest::newRow("removed, with its folder")
            << file << Step([](const fs::path &root) { fs::remove_all(root / "app"); });
        QTest::newRow("written behind a link")
            << link << Step([](const fs::path &root) { write(root / "dots/real", "2"); });
        QTest::newRow("replaced behind a link")
            << link << Step([](const fs::path &root) { replace(root / "dots/real", "2"); });
        QTest::newRow("another link") << link << Step([](const fs::path &root) {
            fs::remove(root / "app/file");
            fs::create_symlink("/dev/null", root / "app/file");
        });
        QTest::newRow("another folder") << file << Step([](const fs::path &root) {
            write(root / "new/file", "2");
            fs::rename(root / "app", root / "old");
            fs::rename(root / "new", root / "app");
        });
        const Step folderLink = [](const fs::path &root) {
            write(root / "dots/one/file", "1");
            write(root / "dots/two/file", "2");
            fs::create_symlink("dots/one", root / "app");
        };
        QTest::newRow("another link to a folder") << folderLink << Step([](const fs::path &root) {
            fs::create_symlink("dots/two", root / "new");
            fs::rename(root / "new", root / "app");
        });
        QTest::newRow("another folder behind a link")
            << folderLink << Step([](const fs::path &root) {
                   fs::rename(root / "dots/one", root / "dots/old");
                   fs::rename(root / "dots/two", root / "dots/one");
               });
    }

    // Each change is told, and so is the next one, whatever the first did to the watch.
    void changes()
    {
        QFETCH(const Step, before);
        QFETCH(const Step, change);
        before(m_root);
        const std::vector<fs::path> paths{m_root / "app/file"};
        FileWatch watch;
        QSignalSpy changed(&watch, &FileWatch::changed);
        watch.watch(paths);
        change(m_root);
        QVERIFY(changed.wait(kLongEnough));
        watch.watch(paths);
        changed.clear();
        QVERIFY(!changed.wait(kNothingComes));

        fs::remove(m_root / "app/file");
        write(m_root / "app/file", "3");
        QVERIFY(changed.wait(kLongEnough));
        watch.watch(paths);
        changed.clear();
        write(m_root / "app/file", "4");
        QVERIFY(changed.wait(kLongEnough));
    }

    // Every program writes to /dev/null, and that is no change of the file.
    void aLinkToADevice()
    {
        fs::create_directory(m_root / "app");
        fs::create_symlink("/dev/null", m_root / "app/file");
        const std::vector<fs::path> paths{m_root / "app/file"};
        FileWatch watch;
        QSignalSpy changed(&watch, &FileWatch::changed);
        watch.watch(paths);
        QFile device(QStringLiteral("/dev/null"));
        QVERIFY(device.open(QIODevice::WriteOnly | QIODevice::Unbuffered));
        QCOMPARE(device.write("x"), 1);
        QVERIFY(!changed.wait(kNothingComes));

        // The link itself is still watched.
        fs::remove(m_root / "app/file");
        QVERIFY(changed.wait(kLongEnough));
    }

    // Removed and made again where the link leads, which the folder of the link knows nothing of.
    void aFileThatComesBackBehindALink()
    {
        write(m_root / "dots/real", "1");
        fs::create_directory(m_root / "app");
        fs::create_symlink("../dots/real", m_root / "app/file");
        const std::vector<fs::path> paths{m_root / "app/file"};
        FileWatch watch;
        QSignalSpy changed(&watch, &FileWatch::changed);
        watch.watch(paths);
        fs::remove(m_root / "dots/real");
        QVERIFY(changed.wait(kLongEnough));
        watch.watch(paths);
        changed.clear();
        QVERIFY(!changed.wait(kNothingComes));
        write(m_root / "dots/real", "2");
        QVERIFY(changed.wait(kLongEnough));
    }

    void aLinkToItself()
    {
        fs::create_symlink("file", m_root / "file");
        FileWatch watch;
        QSignalSpy changed(&watch, &FileWatch::changed);
        watch.watch(std::vector<fs::path>{m_root / "file"});
        fs::remove(m_root / "file");
        QVERIFY(changed.wait(kLongEnough));
    }

    // It can't be watched, but its folder can. Without a warning in the log each time.
    void aFileThatCannotBeRead()
    {
        if (::geteuid() == 0) {
            QSKIP("root can read every file");
        }
        const std::vector<fs::path> paths{m_root / "app/file"};
        write(paths.front(), "1");
        fs::permissions(paths.front(), fs::perms::none);
        FileWatch watch;
        QSignalSpy changed(&watch, &FileWatch::changed);
        watch.watch(paths);
        fs::permissions(paths.front(), fs::perms::owner_all);
        QVERIFY(changed.wait(kLongEnough));
    }

    // Nor can this folder be watched, but one above it can.
    void aFolderThatCannotBeRead()
    {
        if (::geteuid() == 0) {
            QSKIP("root can read every folder");
        }
        const std::vector<fs::path> paths{m_root / "app/monitor/file"};
        write(paths.front(), "1");
        FileWatch watch;
        QSignalSpy changed(&watch, &FileWatch::changed);
        for (const char *name : {"app/monitor", "app"}) {
            fs::permissions(m_root / name, fs::perms::none);
            watch.watch(paths);
            changed.clear();
            fs::permissions(m_root / name, fs::perms::owner_all);
            QVERIFY(changed.wait(kLongEnough));
        }
    }

    void foldersThatAreNotThere()
    {
        const std::vector<fs::path> paths{m_root / "app/monitor/file"};
        FileWatch watch;
        QSignalSpy changed(&watch, &FileWatch::changed);
        watch.watch(paths);
        write(paths.front(), "1");
        QVERIFY(changed.wait(kLongEnough));
    }

    // Any folder on the way can be a link, and what it leads to can be one too.
    void aLinkHigherUp_data()
    {
        QTest::addColumn<Step>("change");
        QTest::newRow("another folder") << Step([](const fs::path &root) {
            fs::rename(root / "dots/one", root / "dots/old");
            fs::rename(root / "dots/two", root / "dots/one");
        });
        QTest::newRow("the first link") << Step([](const fs::path &root) {
            fs::create_symlink("../dots/two", root / "home/new");
            fs::rename(root / "home/new", root / "home/config");
        });
        QTest::newRow("the link behind it") << Step([](const fs::path &root) {
            fs::create_symlink("../dots/two", root / "links/new");
            fs::rename(root / "links/new", root / "links/current");
        });
    }

    void aLinkHigherUp()
    {
        QFETCH(const Step, change);
        write(m_root / "dots/one/app/monitor/file", "1");
        write(m_root / "dots/two/app/monitor/file", "2");
        fs::create_directory(m_root / "links");
        fs::create_directory(m_root / "home");
        fs::create_symlink("../dots/one", m_root / "links/current");
        fs::create_symlink("../links/current", m_root / "home/config");
        const std::vector<fs::path> paths{m_root / "home/config/app/monitor/file"};
        FileWatch watch;
        QSignalSpy changed(&watch, &FileWatch::changed);
        watch.watch(paths);
        QVERIFY(!changed.wait(kNothingComes));
        change(m_root);
        QVERIFY(changed.wait(kLongEnough));
    }

    void onlyTheLastPathsAreWatched()
    {
        write(m_root / "a/file", "1");
        write(m_root / "b/file", "1");
        FileWatch watch;
        QSignalSpy changed(&watch, &FileWatch::changed);
        watch.watch(std::vector<fs::path>{m_root / "a/file"});
        watch.watch(std::vector<fs::path>{m_root / "b/file"});
        write(m_root / "a/file", "2");
        QVERIFY(!changed.wait(kNothingComes));
        write(m_root / "b/file", "2");
        QVERIFY(changed.wait(kLongEnough));
        watch.watch({});
        changed.clear();
        write(m_root / "b/file", "3");
        QVERIFY(!changed.wait(kNothingComes));
    }

    // Changes that come together are told once. Ones that never stop are told all the same.
    void manyChanges()
    {
        const std::vector<fs::path> paths{m_root / "app/file"};
        write(paths.front(), "1");
        FileWatch watch;
        QSignalSpy changed(&watch, &FileWatch::changed);
        watch.checkSoon();
        watch.checkSoon();
        QCOMPARE(changed.count(), 0);
        QVERIFY(changed.wait(kLongEnough));
        QVERIFY(!changed.wait(kNothingComes));
        QCOMPARE(changed.count(), 1);

        watch.watch(paths);
        changed.clear();
        const int pause = static_cast<int>(FileWatch::kSettleTime.count()) / 5;
        for (int i = 0; i < 200 && changed.isEmpty(); ++i) {
            write(paths.front(), "2");
            QTest::qWait(pause);
        }
        QVERIFY(!changed.isEmpty());
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestFileWatch)
#include "tst_filewatch.moc"

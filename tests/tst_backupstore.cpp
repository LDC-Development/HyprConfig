// Tests for timestamped backups and undo (core/backupstore.h).
//
// Every test works in a new temporary HOME: the target's files and the backup folder are both
// inside it. A fake clock gives each backup a known time.

#include "core/atomicfile.h"
#include "core/backupstore.h"
#include "core/json.h"

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <string>
#include <system_error>
#include <unistd.h>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
namespace fs = std::filesystem;
using std::chrono::system_clock;

namespace {

std::string contentOf(const fs::path &path)
{
    auto read = json::readFile(path, std::size_t{64} * 1024 * 1024);
    const auto *bytes = std::get_if<std::string>(&read);
    return bytes != nullptr ? *bytes : std::string("<unreadable>");
}

void put(const fs::path &path, std::string_view bytes)
{
    fs::create_directories(path.parent_path());
    QVERIFY(writeFileAtomically(path, bytes));
}

fs::perms modeOf(const fs::path &path)
{
    return fs::status(path).permissions() & fs::perms::mask;
}

// 2026-12-19 18:30:05.123 UTC, plus `ms` milliseconds.
system_clock::time_point at(std::int64_t ms)
{
    using namespace std::chrono;
    return sys_days{year{2026} / December / 19} + hours{18} + minutes{30} + seconds{5} +
           milliseconds{123 + ms};
}

QStringList ids(const std::vector<BackupInfo> &backups)
{
    QStringList result;
    for (const auto &backup : backups) {
        result << QString::fromStdString(backup.id);
    }
    return result;
}

class TestBackupStore : public QObject
{
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> m_home;
    std::unique_ptr<QTemporaryDir> m_runtime;
    std::int64_t m_now = 0; // milliseconds after at(0)
    fs::path m_shell;
    fs::path m_monitor;
    std::vector<fs::path> m_files;

    [[nodiscard]] fs::path home() const { return {m_home->path().toStdString()}; }
    [[nodiscard]] fs::path backupDir() const
    {
        return home() / ".local/state/hyprconfig/backups/caelestia";
    }

    BackupStore store(std::size_t keep = kDefaultBackupsKept)
    {
        return BackupStore(backupDir(), keep, [this] { return at(m_now); });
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

        m_now = 0;
        m_shell = home() / ".config/caelestia/shell.json";
        m_monitor = home() / ".config/caelestia/monitors/DP-1/shell.json";
        m_files = {m_shell, m_monitor};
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

    // ---- where backups live ----

    void defaultDirIsInXdgStateHome()
    {
        QCOMPARE(defaultBackupDir("caelestia"), std::optional<fs::path>(backupDir()));
    }

    void defaultDirFallsBackToHome()
    {
        qunsetenv("XDG_STATE_HOME");
        QCOMPARE(defaultBackupDir("hyprland"),
                 std::optional<fs::path>(home() / ".local/state/hyprconfig/backups/hyprland"));
        // The XDG spec says to ignore a relative path.
        qputenv("XDG_STATE_HOME", "relative/state");
        QCOMPARE(defaultBackupDir("hyprland"),
                 std::optional<fs::path>(home() / ".local/state/hyprconfig/backups/hyprland"));
    }

    void defaultDirNeedsAnAbsoluteHome()
    {
        qunsetenv("XDG_STATE_HOME");
        qputenv("HOME", "relative");
        QCOMPARE(defaultBackupDir("hyprland"), std::nullopt);
    }

    void defaultDirRefusesBadTargetNames_data()
    {
        QTest::addColumn<QString>("name");
        for (const char *name : {
                 "",
                 "..",
                 "../x",
                 "a/b",
                 "Caelestia",
                 "-x",
                 "_x",
                 "a b",
                 "a.b",
                 "123456789012345678901234567890123",
             }) {
            QTest::newRow(name) << QString::fromLatin1(name);
        }
    }

    void defaultDirRefusesBadTargetNames()
    {
        QFETCH(const QString, name);
        QCOMPARE(defaultBackupDir(name.toStdString()), std::nullopt);
    }

    // ---- making backups ----

    void createKeepsACopyOfEveryFile()
    {
        put(m_shell, "{\"a\": 1}\n");
        put(m_monitor, "{\"b\": 2}\n");
        auto backups = store();
        const auto made = backups.create(m_files, BackupReason::Save);
        QVERIFY(made.ok());
        QCOMPARE(made.id, std::string("20261219T183005.123Z"));

        const auto list = backups.list();
        QCOMPARE(list.size(), std::size_t{1});
        QCOMPARE(list[0].id, made.id);
        QVERIFY(list[0].time == at(0));
        QVERIFY(list[0].reason == BackupReason::Save);
        QCOMPARE(list[0].files.size(), std::size_t{2});
        QCOMPARE(list[0].files[0].path, m_shell);
        QVERIFY(list[0].files[0].existed);
        QCOMPARE(list[0].files[1].path, m_monitor);

        QCOMPARE(contentOf(backupDir() / made.id / "0-shell.json"), std::string("{\"a\": 1}\n"));
        QCOMPARE(contentOf(backupDir() / made.id / "1-shell.json"), std::string("{\"b\": 2}\n"));
    }

    void createRecordsAMissingFile()
    {
        put(m_shell, "{}");
        auto backups = store();
        QVERIFY(backups.create(m_files, BackupReason::Save).ok());
        const auto list = backups.list();
        QCOMPARE(list.size(), std::size_t{1});
        QVERIFY(list[0].files[0].existed);
        QVERIFY(!list[0].files[1].existed);
    }

    void createListsAFileOnce()
    {
        put(m_shell, "{}");
        const std::vector<fs::path> twice{
            m_shell,
            home() / ".config/caelestia/../caelestia/shell.json",
        };
        auto backups = store();
        QVERIFY(backups.create(twice, BackupReason::Save).ok());
        QCOMPARE(backups.list()[0].files.size(), std::size_t{1});
    }

    void backupFoldersArePrivate()
    {
        put(m_shell, "{}");
        auto backups = store();
        const auto made = backups.create(m_files, BackupReason::Save);
        QVERIFY(made.ok());
        QCOMPARE(modeOf(backupDir()), fs::perms::owner_all);
        QCOMPARE(modeOf(backupDir() / made.id), fs::perms::owner_all);
        QCOMPARE(modeOf(backupDir() / made.id / "manifest.json"),
                 fs::perms::owner_read | fs::perms::owner_write);
    }

    void copiesKeepTheFilePermissions()
    {
        // x-sensitive values: backups keep the permissions of the original (schema contract).
        put(m_shell, R"({"apiKey": "placeholder"})");
        fs::permissions(m_shell, fs::perms::owner_read | fs::perms::owner_write);
        auto backups = store();
        const auto made = backups.create(m_files, BackupReason::Save);
        QVERIFY(made.ok());
        QCOMPARE(modeOf(backupDir() / made.id / "0-shell.json"),
                 fs::perms::owner_read | fs::perms::owner_write);
    }

    void createFollowsASymbolicLink()
    {
        const auto real = home() / "dotfiles/shell.json";
        put(real, "from the link");
        fs::create_directories(m_shell.parent_path());
        fs::create_symlink(real, m_shell);
        auto backups = store();
        const auto made = backups.create(m_files, BackupReason::Save);
        QVERIFY(made.ok());
        QCOMPARE(contentOf(backupDir() / made.id / "0-shell.json"), std::string("from the link"));
    }

    void createRefusesWhatItCannotCopy_data()
    {
        QTest::addColumn<QString>("kind");
        QTest::newRow("relative path") << "relative";
        QTest::newRow("folder") << "folder";
        QTest::newRow("broken link") << "broken";
        QTest::newRow("too large") << "large";
        QTest::newRow("no files") << "none";
    }

    void createRefusesWhatItCannotCopy()
    {
        QFETCH(const QString, kind);
        put(m_monitor, "{}");
        std::vector<fs::path> files{m_shell, m_monitor};
        if (kind == "relative") {
            files[0] = "shell.json";
        } else if (kind == "folder") {
            fs::create_directories(m_shell);
        } else if (kind == "broken") {
            fs::create_directories(m_shell.parent_path());
            fs::create_symlink(home() / "nowhere", m_shell);
        } else if (kind == "large") {
            QFile file(QString::fromStdString(m_shell.string()));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QVERIFY(file.resize(static_cast<qint64>(kMaxBackupFileBytes) + 1));
        } else {
            files.clear();
        }
        auto backups = store();
        const auto made = backups.create(files, BackupReason::Save);
        QVERIFY(!made.ok());
        QVERIFY(made.error == IssueCode::BackupFailed);
        QVERIFY(made.id.empty());
        QVERIFY(backups.list().empty());
        // Nothing left behind, not even a hidden folder.
        std::error_code error;
        if (fs::exists(backupDir(), error)) {
            QVERIFY(fs::is_empty(backupDir()));
        }
    }

    // ---- ids and order ----

    void listIsNewestFirst()
    {
        put(m_shell, "{}");
        auto backups = store();
        QVERIFY(backups.create(m_files, BackupReason::Save).ok());
        m_now = 1000;
        QVERIFY(backups.create(m_files, BackupReason::Save).ok());
        m_now = 61000;
        QVERIFY(backups.create(m_files, BackupReason::Save).ok());
        QCOMPARE(ids(backups.list()), (QStringList{"20261219T183106.123Z", "20261219T183006.123Z",
                                                   "20261219T183005.123Z"}));
    }

    void sameTimeGetsASuffix()
    {
        put(m_shell, "{}");
        auto backups = store();
        QStringList expected;
        for (int i = 1; i <= 11; ++i) {
            const auto made = backups.create(m_files, BackupReason::Save);
            QVERIFY(made.ok());
            expected.prepend(i == 1 ? QString("20261219T183005.123Z")
                                    : QString("20261219T183005.123Z-%1").arg(i));
        }
        // -11 and -10 sort after -9 and -2, by number and not as text.
        QCOMPARE(ids(backups.list()), expected);
    }

    void clockGoingBackStillPutsTheNewestFirst()
    {
        put(m_shell, "{}");
        auto backups = store();
        m_now = 5000;
        const auto first = backups.create(m_files, BackupReason::Save);
        m_now = 0;
        const auto second = backups.create(m_files, BackupReason::Save);
        QVERIFY(first.ok() && second.ok());
        QCOMPARE(second.id, first.id + "-2");
        QCOMPARE(backups.list().front().id, second.id);
        // The time shown is still the one the clock gave.
        QVERIFY(backups.list().front().time == at(0));
    }

    void lastSuffixFailsCleanly()
    {
        // Only a folder made by hand can reach the last suffix. The backup fails and leaves
        // nothing behind, instead of making an id that list() could not read.
        put(m_shell, "{}");
        const auto stray = backupDir() / "20261219T183005.123Z-999999999";
        fs::create_directories(stray);
        auto backups = store();
        QVERIFY(backups.create(m_files, BackupReason::Save).error == IssueCode::BackupFailed);
        fs::remove(stray);
        QVERIFY(fs::is_empty(backupDir()));
        QVERIFY(backups.create(m_files, BackupReason::Save).ok());
    }

    void listIgnoresEverythingElse()
    {
        put(m_shell, "{}");
        auto backups = store();
        const auto made = backups.create(m_files, BackupReason::Save);
        QVERIFY(made.ok());
        fs::create_directories(backupDir() / "notes");
        fs::create_directories(backupDir() / ".tmp-20261219T183005.124Z");
        fs::create_directories(backupDir() / "20261219T183005.124Z"); // no manifest
        put(backupDir() / "20261219T183005.125Z", "a file");
        fs::create_directories(backupDir() / "20261219T183005.126Z");
        put(backupDir() / "20261219T183005.126Z/manifest.json", "{\"format\": 2}");
        fs::create_directory_symlink(backupDir() / made.id, backupDir() / "20261219T183005.127Z");
        QCOMPARE(ids(backups.list()), QStringList{QString::fromStdString(made.id)});
    }

    // ---- how many are kept ----

    void keepsTheNewestAndTheFirst()
    {
        put(m_shell, "{}");
        auto backups = store(3);
        QStringList made;
        for (int i = 0; i < 7; ++i) {
            m_now = std::int64_t{i} * 1000;
            const auto result = backups.create(m_files, BackupReason::Save);
            QVERIFY(result.ok());
            backups.prune();
            made << QString::fromStdString(result.id);
        }
        QCOMPARE(ids(backups.list()), (QStringList{made[6], made[5], made[4], made[0]}));
        QVERIFY(!fs::exists(backupDir() / made[1].toStdString()));
    }

    // A file first written by a later save: its original is in that later backup, not in the
    // oldest one.
    void keepsTheFirstCopyOfEveryFile()
    {
        put(m_shell, "my shell");
        put(m_monitor, "my monitor");
        auto backups = store(2);
        const std::vector<fs::path> shellOnly = {m_shell};
        QStringList made;
        for (int i = 0; i < 8; ++i) {
            m_now = std::int64_t{i} * 1000;
            const auto result = backups.create(i == 2 ? m_files : shellOnly, BackupReason::Save);
            QVERIFY(result.ok());
            backups.prune();
            made << QString::fromStdString(result.id);
            put(m_shell, "shell " + std::to_string(i));
            if (i == 2) {
                put(m_monitor, "written by HyprConfig");
            }
        }
        QCOMPARE(ids(backups.list()), (QStringList{made[7], made[6], made[2], made[0]}));

        QVERIFY(backups.restore(made[2].toStdString(), m_files).ok());
        QCOMPARE(contentOf(m_monitor), std::string("my monitor"));
        QVERIFY(backups.restore(made[0].toStdString(), m_files).ok());
        QCOMPARE(contentOf(m_shell), std::string("my shell"));
    }

    // "There was no file" is an original state too: undo has to be able to remove it again.
    void keepsTheFirstRecordOfAMissingFile()
    {
        put(m_shell, "{}");
        auto backups = store(1);
        const std::vector<fs::path> shellOnly = {m_shell};
        QStringList made;
        for (int i = 0; i < 5; ++i) {
            m_now = std::int64_t{i} * 1000;
            const auto result = backups.create(i == 1 ? m_files : shellOnly, BackupReason::Save);
            QVERIFY(result.ok());
            backups.prune();
            made << QString::fromStdString(result.id);
        }
        put(m_monitor, "written by HyprConfig");
        QCOMPARE(ids(backups.list()), (QStringList{made[4], made[1], made[0]}));
        QVERIFY(backups.restore(made[1].toStdString(), m_files).ok());
        QVERIFY(!fs::exists(m_monitor));
    }

    void pruneLeavesOtherFilesAlone()
    {
        put(m_shell, "{}");
        put(backupDir() / "notes.txt", "mine");
        auto backups = store(1);
        for (int i = 0; i < 4; ++i) {
            m_now = std::int64_t{i} * 1000;
            QVERIFY(backups.create(m_files, BackupReason::Save).ok());
            QCOMPARE(backups.list().size(),
                     std::min(std::size_t{3}, static_cast<std::size_t>(i) + 1));
            backups.prune();
        }
        QCOMPARE(backups.list().size(), std::size_t{2});
        QCOMPARE(contentOf(backupDir() / "notes.txt"), std::string("mine"));
    }

    // ---- undo ----

    void restoreBringsTheFilesBack()
    {
        put(m_shell, "before");
        put(m_monitor, "monitor before");
        fs::permissions(m_shell, fs::perms::owner_read | fs::perms::owner_write);
        auto backups = store();
        const auto save = backups.create(m_files, BackupReason::Save);
        QVERIFY(save.ok());
        put(m_shell, "after");
        put(m_monitor, "monitor after");

        m_now = 1000;
        const auto restored = backups.restore(save.id, m_files);
        QVERIFY(restored.ok());
        QCOMPARE(contentOf(m_shell), std::string("before"));
        QCOMPARE(contentOf(m_monitor), std::string("monitor before"));
        QCOMPARE(modeOf(m_shell), fs::perms::owner_read | fs::perms::owner_write);

        // The restore backed up what it replaced.
        const auto list = backups.list();
        QCOMPARE(list.size(), std::size_t{2});
        QCOMPARE(list[0].id, restored.id);
        QVERIFY(list[0].reason == BackupReason::Restore);
        QCOMPARE(contentOf(backupDir() / restored.id / "0-shell.json"), std::string("after"));
    }

    void undoingAnUndoIsARedo()
    {
        put(m_shell, "one");
        auto backups = store();
        const auto save = backups.create(m_files, BackupReason::Save);
        put(m_shell, "two");
        m_now = 1000;
        const auto undo = backups.restore(save.id, m_files);
        QCOMPARE(contentOf(m_shell), std::string("one"));
        m_now = 2000;
        const auto redo = backups.restore(undo.id, m_files);
        QVERIFY(redo.ok());
        QCOMPARE(contentOf(m_shell), std::string("two"));
    }

    void restoreRemovesAFileThatDidNotExist()
    {
        // The first save creates hyprconfig.lua; undoing it removes the file again.
        put(m_shell, "{}");
        auto backups = store();
        const auto save = backups.create(m_files, BackupReason::Save);
        put(m_monitor, "created by the save");
        const auto restored = backups.restore(save.id, m_files);
        QVERIFY(restored.ok());
        QVERIFY(!fs::exists(m_monitor));
        // And redo puts it back.
        m_now = 1000;
        QVERIFY(backups.restore(restored.id, m_files).ok());
        QCOMPARE(contentOf(m_monitor), std::string("created by the save"));
    }

    // For a file that must not go away: it is replaced, never removed first.
    void restoreCanWriteSomethingElse()
    {
        const fs::path extra = fs::path(m_shell).replace_filename("extra.json");
        const std::vector<fs::path> files = {m_shell, extra};
        auto backups = store();
        const auto none = backups.create(files, BackupReason::Save);
        QVERIFY(none.ok());
        put(m_shell, "saved");

        const std::vector<FileInstead> instead = {
            {.path = m_shell, .bytes = "empty", .permissions = {}},
            {.path = m_shell.parent_path() / "other.json", .bytes = "x", .permissions = {}},
        };
        m_now = 1000;
        const auto undone = backups.restore(none.id, files, instead);
        QVERIFY(undone.ok());
        QCOMPARE(contentOf(m_shell), std::string("empty"));
        QVERIFY(!fs::exists(extra));
        QVERIFY(!fs::exists(m_shell.parent_path() / "other.json"));

        // What was there is in the backup, as for any other undo.
        m_now = 2000;
        QVERIFY(backups.restore(undone.id, files).ok());
        QCOMPARE(contentOf(m_shell), std::string("saved"));
    }

    void restoreRecreatesADeletedFileWithItsPermissions()
    {
        put(m_shell, "secret");
        fs::permissions(m_shell, fs::perms::owner_read | fs::perms::owner_write);
        auto backups = store();
        const auto save = backups.create(m_files, BackupReason::Save);
        fs::remove(m_shell);
        QVERIFY(backups.restore(save.id, m_files).ok());
        QCOMPARE(contentOf(m_shell), std::string("secret"));
        QCOMPARE(modeOf(m_shell), fs::perms::owner_read | fs::perms::owner_write);
    }

    void restoreCreatesAMissingFolder()
    {
        put(m_shell, "before");
        put(m_monitor, "monitor before");
        auto backups = store();
        const auto save = backups.create(m_files, BackupReason::Save);
        const fs::path monitors = home() / ".config/caelestia/monitors";
        fs::remove_all(monitors);

        m_now = 1000;
        const auto undo = backups.restore(save.id, m_files);
        QVERIFY(undo.ok());
        QCOMPARE(contentOf(m_monitor), std::string("monitor before"));
        QCOMPARE(undo.newFolders, (std::vector<fs::path>{monitors, monitors / "DP-1"}));

        // Undoing that removes the file again, but never a folder.
        const auto redo = backups.restore(undo.id, m_files);
        QVERIFY(redo.ok());
        QVERIFY(!fs::exists(m_monitor));
        QVERIFY(fs::is_directory(monitors / "DP-1"));
        QVERIFY(redo.newFolders.empty());
    }

    void restoreCreatesNoFolderForAFileThatDidNotExist()
    {
        put(m_shell, "before");
        auto backups = store();
        const auto save = backups.create(m_files, BackupReason::Save); // no monitor file yet
        const auto undo = backups.restore(save.id, m_files);
        QVERIFY(undo.ok());
        QVERIFY(undo.newFolders.empty());
        QVERIFY(!fs::exists(m_monitor.parent_path()));
    }

    void restoreStopsAtAFileInPlaceOfAFolder()
    {
        put(m_shell, "before");
        put(m_monitor, "monitor before");
        auto backups = store();
        const auto save = backups.create(m_files, BackupReason::Save);
        put(m_shell, "after");
        fs::remove_all(home() / ".config/caelestia/monitors");
        put(home() / ".config/caelestia/monitors", "not a folder");

        m_now = 1000;
        const auto undo = backups.restore(save.id, m_files);
        QVERIFY(undo.error == IssueCode::WriteFailed);
        QVERIFY(!undo.rollbackFailed);
        QCOMPARE(contentOf(m_shell), std::string("after"));
        QCOMPARE(contentOf(home() / ".config/caelestia/monitors"), std::string("not a folder"));
    }

    void restoreKeepsTheCurrentPermissions()
    {
        // The user tightened the file after the backup: undo must not loosen it again.
        put(m_shell, "before");
        fs::permissions(m_shell, fs::perms::owner_read | fs::perms::owner_write |
                                     fs::perms::group_read | fs::perms::others_read);
        auto backups = store();
        const auto save = backups.create(m_files, BackupReason::Save);
        put(m_shell, "after");
        fs::permissions(m_shell, fs::perms::owner_read | fs::perms::owner_write);
        QVERIFY(backups.restore(save.id, m_files).ok());
        QCOMPARE(contentOf(m_shell), std::string("before"));
        QCOMPARE(modeOf(m_shell), fs::perms::owner_read | fs::perms::owner_write);
    }

    void restoreKeepsASymbolicLink()
    {
        const auto real = home() / "dotfiles/shell.json";
        put(real, "before");
        fs::create_directories(m_shell.parent_path());
        fs::create_symlink(real, m_shell);
        auto backups = store();
        const auto save = backups.create(m_files, BackupReason::Save);
        put(real, "after");
        QVERIFY(backups.restore(save.id, m_files).ok());
        QVERIFY(fs::is_symlink(fs::symlink_status(m_shell)));
        QCOMPARE(contentOf(real), std::string("before"));
    }

    void restoreRefusesUnknownIds_data()
    {
        QTest::addColumn<QString>("id");
        for (const char *id : {
                 "",
                 "..",
                 "../caelestia",
                 "/etc",
                 "20261219T183005.999Z",
                 "20261219T183005.123Z/../x",
                 "20261219T183005.123Z-1",
                 "20261219T183005.123Z-02",
                 "20261219T183005.123z",
             }) {
            QTest::newRow(id) << QString::fromLatin1(id);
        }
    }

    void restoreRefusesUnknownIds()
    {
        QFETCH(const QString, id);
        put(m_shell, "before");
        auto backups = store();
        QVERIFY(backups.create(m_files, BackupReason::Save).ok());
        put(m_shell, "after");
        const auto result = backups.restore(id.toStdString(), m_files);
        QVERIFY(result.error == IssueCode::NoSuchBackup);
        QVERIFY(result.id.empty());
        QCOMPARE(contentOf(m_shell), std::string("after"));
        QCOMPARE(backups.list().size(), std::size_t{1});
    }

    void restoreOnlyWritesTheTargetsFiles()
    {
        // A changed manifest must not make the core write anywhere else.
        put(m_shell, "{}");
        const auto victim = home() / ".bashrc";
        put(victim, "the user's shell setup");
        auto backups = store();
        const auto save = backups.create(std::vector<fs::path>{victim}, BackupReason::Save);
        QVERIFY(save.ok());
        put(victim, "changed later");

        QVERIFY(backups.restore(save.id, m_files).error == IssueCode::NoSuchBackup);
        QVERIFY(backups.putBack(save.id, m_files, m_files).error == IssueCode::NoSuchBackup);
        QCOMPARE(contentOf(victim), std::string("changed later"));
    }

    void restoreRefusesACopyThatIsALink()
    {
        put(m_shell, "before");
        auto backups = store();
        const auto save = backups.create(m_files, BackupReason::Save);
        const auto copy = backupDir() / save.id / "0-shell.json";
        fs::remove(copy);
        put(home() / "elsewhere", "not from the backup");
        fs::create_symlink(home() / "elsewhere", copy);
        put(m_shell, "after");
        QVERIFY(backups.restore(save.id, m_files).error == IssueCode::ReadFailed);
        QCOMPARE(contentOf(m_shell), std::string("after"));
    }

    void restoreWithAMissingCopyChangesNothing()
    {
        put(m_shell, "before");
        put(m_monitor, "monitor before");
        auto backups = store();
        const auto save = backups.create(m_files, BackupReason::Save);
        fs::remove(backupDir() / save.id / "1-shell.json");
        put(m_shell, "after");
        QVERIFY(backups.restore(save.id, m_files).error == IssueCode::ReadFailed);
        QCOMPARE(contentOf(m_shell), std::string("after"));
        QCOMPARE(backups.list().size(), std::size_t{1});
    }

    void failedWriteIsPutBack()
    {
        if (::geteuid() == 0) {
            QSKIP("root can write into a read-only folder");
        }
        put(m_shell, "before");
        put(m_monitor, "monitor before");
        auto backups = store();
        const auto save = backups.create(m_files, BackupReason::Save);
        put(m_shell, "after");
        put(m_monitor, "monitor after");
        // The second file's folder becomes read-only: its write fails after the first worked.
        const auto folder = m_monitor.parent_path();
        fs::permissions(folder, fs::perms::owner_read | fs::perms::owner_exec);

        m_now = 1000;
        const auto result = backups.restore(save.id, m_files);
        fs::permissions(folder, fs::perms::owner_all);
        QVERIFY(result.error == IssueCode::WriteFailed);
        // Its backup has nothing that the files don't, so the save's one is still the newest.
        QVERIFY(result.id.empty());
        QCOMPARE(backups.list().size(), std::size_t{1});
        QCOMPARE(backups.list().front().id, save.id);
        // The shell file was written and then put back; the monitor file was never written, so
        // the rollback leaves it alone and succeeds.
        QVERIFY(!result.rollbackFailed);
        QCOMPARE(contentOf(m_shell), std::string("after"));
        QCOMPARE(contentOf(m_monitor), std::string("monitor after"));
    }

    // It made one backup too many, and the one it was asked for is the oldest.
    void failedWriteKeepsTheBackup()
    {
        if (::geteuid() == 0) {
            QSKIP("root can write into a read-only folder");
        }
        put(m_shell, "before");
        put(m_monitor, "monitor before");
        auto backups = store(1);
        const auto first = backups.create(m_files, BackupReason::Save);
        m_now = 1000;
        const auto second = backups.create(m_files, BackupReason::Save);
        const auto folder = m_monitor.parent_path();
        fs::permissions(folder, fs::perms::owner_read | fs::perms::owner_exec);
        m_now = 2000;
        const auto result = backups.restore(second.id, m_files);
        fs::permissions(folder, fs::perms::owner_all);
        QVERIFY(result.error == IssueCode::WriteFailed);
        QCOMPARE(ids(backups.list()), (QStringList{QString::fromStdString(second.id),
                                                   QString::fromStdString(first.id)}));
        QVERIFY(backups.restore(second.id, m_files).ok());
    }

    void putBackMakesNoBackup()
    {
        put(m_shell, "before");
        auto backups = store();
        const auto save = backups.create(m_files, BackupReason::Save);
        put(m_shell, "half of a failed save");
        m_now = 1000;
        const auto done = backups.putBack(save.id, m_files, m_files);
        QVERIFY(done.ok());
        QVERIFY(done.id.empty());
        QCOMPARE(contentOf(m_shell), std::string("before"));
        QCOMPARE(backups.list().size(), std::size_t{1});
    }

    void putBackLeavesTheOtherFilesAlone()
    {
        put(m_shell, "before");
        put(m_monitor, "monitor before");
        auto backups = store();
        const auto save = backups.create(m_files, BackupReason::Save);
        put(m_shell, "half of a failed save");
        put(m_monitor, "from another program");
        QVERIFY(backups.putBack(save.id, m_files, std::vector{m_shell}).ok());
        QCOMPARE(contentOf(m_shell), std::string("before"));
        QCOMPARE(contentOf(m_monitor), std::string("from another program"));
        QVERIFY(backups.putBack(save.id, m_files, {}).ok());
        QCOMPARE(contentOf(m_monitor), std::string("from another program"));
    }

    void onlyABackupIsRemoved()
    {
        put(m_shell, "before");
        auto backups = store();
        const auto first = backups.create(m_files, BackupReason::Save);
        m_now = 1000;
        const auto second = backups.create(m_files, BackupReason::Save);
        put(backupDir() / "mine" / "note", "mine");
        for (const char *id : {"", ".", "..", "mine", "../backups", "20261219T183005.123Z/.."}) {
            backups.remove(id);
        }
        QCOMPARE(backups.list().size(), std::size_t{2});
        QCOMPARE(contentOf(backupDir() / "mine" / "note"), std::string("mine"));
        backups.remove(second.id);
        QCOMPARE(backups.list().size(), std::size_t{1});
        QCOMPARE(backups.list().front().id, first.id);
        QVERIFY(!fs::exists(backupDir() / second.id));
    }

    void restoreOfAPrunedBackupStillWorks()
    {
        // Restoring makes a backup, and then the one that was restored can be one too many.
        put(m_shell, "0");
        auto backups = store(1);
        const auto first = backups.create(m_files, BackupReason::Save);
        put(m_shell, "1");
        m_now = 1000;
        const auto second = backups.create(m_files, BackupReason::Save);
        put(m_shell, "2");
        m_now = 2000;
        QVERIFY(backups.restore(second.id, m_files).ok());
        QCOMPARE(contentOf(m_shell), std::string("1"));
        QVERIFY(!fs::exists(backupDir() / second.id));
        QVERIFY(fs::exists(backupDir() / first.id));
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestBackupStore)

#include "tst_backupstore.moc"

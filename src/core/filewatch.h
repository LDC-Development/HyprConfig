#pragma once

#include <chrono>
#include <filesystem>
#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>
#include <span>

namespace hyprconfig::core {

// Tells when one of some files may have changed, also one that is not there yet, that is replaced
// by another, or that is a link. The same goes for the folder it is in, and for a link anywhere on
// the way. It never opens a file: whoever asked looks at what is in them.
//
// It can miss a change, for example on a network drive or once the user's limit of watches is
// reached. So it is only there to show a change early: a save compares the files by itself
// (core/targetstore.h).
class FileWatch : public QObject
{
    Q_OBJECT

  public:
    // From the first sign of a change until changed(). What a program does to its files in one go,
    // such as emptying one and writing it again, is over by then.
    static constexpr std::chrono::milliseconds kSettleTime{100};

    explicit FileWatch(QObject *parent = nullptr);

    // Watches these files and folders from now on, and no others. A watch can end with the file it
    // is on, so this is called again after each changed(), and before looking at the files: then
    // nothing that comes later goes unseen.
    void watch(std::span<const std::filesystem::path> paths);

    // Emits changed() soon, as after a change.
    void checkSoon();

  signals:
    // Something happened to one of them, or near it. Often the files are still the same.
    void changed();

  private:
    QFileSystemWatcher m_watcher;
    QTimer m_timer;
};

} // namespace hyprconfig::core

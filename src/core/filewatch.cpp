#include "core/filewatch.h"

#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QStringList>
#include <system_error>

namespace hyprconfig::core {

namespace fs = std::filesystem;

namespace {

// As many links in a row as Linux follows.
constexpr int kMaxLinks = 40;

// The folder of `path`, or the nearest one above it that is there.
fs::path nearestFolder(const fs::path &path)
{
    std::error_code error;
    fs::path folder = path.parent_path();
    while (!fs::is_directory(folder, error) && folder.has_relative_path()) {
        folder = folder.parent_path();
    }
    return folder;
}

// Adds what is there of the places where a change of `path` shows.
void addPlaces(QStringList &places, fs::path path)
{
    // One that can't be read can't be watched either. Its folder tells when that changes.
    const auto add = [&places](const fs::path &place) {
        const QString name = QFile::decodeName(place.c_str());
        if (QFileInfo(name).isReadable()) {
            places.append(name);
        }
    };
    add(path); // or what it links to

    // The folder tells when the file appears, goes away or is replaced. Behind a link, that happens
    // in the folder of the file that it leads to, which may not be there now.
    for (int links = 0; links <= kMaxLinks; ++links) {
        add(nearestFolder(path));
        std::error_code noLink;
        const fs::path target = fs::read_symlink(path, noLink);
        if (noLink) {
            return;
        }
        path = path.parent_path() / target;
    }
}

} // namespace

FileWatch::FileWatch(QObject *parent) : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(kSettleTime);
    connect(&m_timer, &QTimer::timeout, this, &FileWatch::changed);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &FileWatch::checkSoon);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &FileWatch::checkSoon);
}

void FileWatch::watch(std::span<const fs::path> paths)
{
    QStringList places;
    for (const fs::path &path : paths) {
        addPlaces(places, path);
    }
    places.removeDuplicates();

    // All of them again: a file that was replaced has the same path, and the watch can still be on
    // the old one.
    const QStringList old = m_watcher.files() + m_watcher.directories();
    if (!old.isEmpty()) {
        m_watcher.removePaths(old);
    }
    if (!places.isEmpty()) {
        m_watcher.addPaths(places);
    }
}

void FileWatch::checkSoon()
{
    // Not put off by the next sign of a change, or a file that changes all the time is never read.
    if (!m_timer.isActive()) {
        m_timer.start();
    }
}

} // namespace hyprconfig::core

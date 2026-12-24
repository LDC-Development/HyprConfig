#include "core/filewatch.h"

#include <cstddef>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QStringList>
#include <system_error>
#include <vector>

namespace hyprconfig::core {

namespace fs = std::filesystem;

namespace {

// As many links on the way to one file as Linux follows.
constexpr std::size_t kMaxLinks = 40;

// One that can't be read can't be watched either. A device such as /dev/null, which a link can lead
// to, is left alone: it tells of every program that uses it.
bool canWatch(const fs::path &place)
{
    const QFileInfo info(QFile::decodeName(place.c_str()));
    return (info.isFile() || info.isDir()) && info.isReadable();
}

// The folder that `path` is in, or the nearest one above it that is there and can be watched. It
// tells when `path` appears, goes away, is replaced, or can be read again.
fs::path folderToWatch(const fs::path &path)
{
    std::error_code error;
    fs::path folder = path.parent_path();
    while ((!fs::is_directory(folder, error) || !canWatch(folder)) && folder.has_relative_path()) {
        folder = folder.parent_path();
    }
    return folder;
}

// Adds what is there of the places where a change of `file` shows.
void addPlaces(QStringList &places, const fs::path &file)
{
    const auto add = [&places](const fs::path &place) {
        if (canWatch(place)) {
            places.append(QFile::decodeName(place.c_str()));
        }
    };
    add(file); // or what it links to

    // `file`, and where each link on the way leads. That may not be there now.
    std::vector<fs::path> paths{file};
    for (std::size_t i = 0; i < paths.size(); ++i) {
        const fs::path path = paths[i];
        const fs::path folder = path.parent_path();
        for (fs::path part = path; part.has_relative_path(); part = part.parent_path()) {
            std::error_code noLink;
            const fs::path target = fs::read_symlink(part, noLink);
            if (!noLink && paths.size() <= kMaxLinks) {
                paths.push_back(part.parent_path() / target);
            }
            // The folder too: one that is moved away, and another put in its place, tells nothing.
            if (!noLink || part == path || part == folder) {
                add(folderToWatch(part));
            }
        }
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

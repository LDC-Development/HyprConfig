#include "core/atomicfile.h"

#include <cstddef>
#include <fcntl.h>
#include <QByteArray>
#include <QFile>
#include <QFileDevice>
#include <QSaveFile>
#include <QString>
#include <ranges>
#include <system_error>
#include <unistd.h>

namespace hyprconfig::core {

namespace {

QFileDevice::Permissions toQt(std::filesystem::perms mode)
{
    using std::filesystem::perms;
    const auto has = [mode](perms bit) { return (mode & bit) != perms::none; };

    QFileDevice::Permissions result;
    result.setFlag(QFileDevice::ReadOwner, has(perms::owner_read));
    result.setFlag(QFileDevice::WriteOwner, has(perms::owner_write));
    result.setFlag(QFileDevice::ExeOwner, has(perms::owner_exec));
    result.setFlag(QFileDevice::ReadGroup, has(perms::group_read));
    result.setFlag(QFileDevice::WriteGroup, has(perms::group_write));
    result.setFlag(QFileDevice::ExeGroup, has(perms::group_exec));
    result.setFlag(QFileDevice::ReadOther, has(perms::others_read));
    result.setFlag(QFileDevice::WriteOther, has(perms::others_write));
    result.setFlag(QFileDevice::ExeOther, has(perms::others_exec));
    return result;
}

// What the rights of the user who runs the app allow. False for a read-only file system.
bool isAllowed(const std::filesystem::path &path, int rights)
{
    return ::faccessat(AT_FDCWD, path.c_str(), rights, AT_EACCESS) == 0;
}

} // namespace

bool writeFileAtomically(const std::filesystem::path &path, std::string_view bytes,
                         std::optional<std::filesystem::perms> permissions,
                         std::optional<std::filesystem::perms> limit)
{
    QSaveFile file(QFile::decodeName(path.c_str()));
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    // Set on the temporary file, before any byte is written and before it gets its final name,
    // so the content is never readable with wider permissions than asked for.
    if (permissions && !file.setPermissions(toQt(*permissions))) {
        file.cancelWriting();
        return false;
    }
    // QSaveFile has already given it the permissions of the old file, or the usual ones.
    if (limit && !file.setPermissions(file.permissions() & toQt(*limit))) {
        file.cancelWriting();
        return false;
    }
    // fromRawData() does not copy: the bytes stay in `bytes`.
    const QByteArray data =
        QByteArray::fromRawData(bytes.data(), static_cast<qsizetype>(bytes.size()));
    if (!data.isEmpty() && file.write(data) != data.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

bool canReplaceFile(const std::filesystem::path &path)
{
    namespace fs = std::filesystem;
    constexpr std::size_t kMaxLinks = 40; // as Linux
    std::error_code error;
    fs::path file = path;
    std::size_t links = 0;
    for (fs::path next = fs::read_symlink(file, error); !error;
         next = fs::read_symlink(file, error)) {
        if (++links > kMaxLinks) {
            return true; // a circle
        }
        file = file.parent_path() / next;
    }
    if (isAllowed(file, F_OK) && !isAllowed(file, W_OK)) {
        return false;
    }
    fs::path folder = file.parent_path();
    while (fs::status(folder, error).type() == fs::file_type::not_found &&
           folder.has_relative_path()) {
        folder = folder.parent_path();
    }
    switch (fs::status(folder, error).type()) {
    case fs::file_type::directory:
        return isAllowed(folder, W_OK | X_OK);
    case fs::file_type::none: // it is in a folder that the user may not look into
        return false;
    default:
        return true;
    }
}

bool createParentFolders(const std::filesystem::path &path,
                         std::vector<std::filesystem::path> &created)
{
    namespace fs = std::filesystem;
    std::error_code error;
    std::vector<fs::path> missing; // the innermost first
    for (fs::path folder = path.parent_path(); !folder.empty(); folder = folder.parent_path()) {
        const fs::file_status status = fs::status(folder, error);
        if (fs::is_directory(status)) {
            break;
        }
        if (status.type() != fs::file_type::not_found) {
            return false;
        }
        missing.push_back(folder);
    }
    for (const fs::path &folder : std::views::reverse(missing)) {
        if (fs::create_directory(folder, error)) {
            created.push_back(folder);
        } else if (!fs::is_directory(folder, error)) { // unless another program was faster
            return false;
        }
    }
    return true;
}

} // namespace hyprconfig::core

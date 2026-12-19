#include "core/atomicfile.h"

#include <QByteArray>
#include <QFile>
#include <QFileDevice>
#include <QSaveFile>
#include <QString>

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

} // namespace

bool writeFileAtomically(const std::filesystem::path &path, std::string_view bytes,
                         std::optional<std::filesystem::perms> permissions)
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
    // fromRawData() does not copy: the bytes stay in `bytes`.
    const QByteArray data =
        QByteArray::fromRawData(bytes.data(), static_cast<qsizetype>(bytes.size()));
    if (!data.isEmpty() && file.write(data) != data.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

} // namespace hyprconfig::core

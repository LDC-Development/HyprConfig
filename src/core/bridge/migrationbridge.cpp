#include "core/bridge/migrationbridge.h"

#include "core/bridge/optionbridge.h"
#include "core/bridge/qmlvalue.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <utility>

namespace hyprconfig::bridge {

namespace schema = core::schema;

namespace {

QString keyOf(const schema::Place &place)
{
    return toQStringList(place.path).join(u'.');
}

// Without the folders, each name once: those of the monitors all have the same. MigrationBridge
// also has the whole paths.
QString fileNamesOf(const std::vector<std::filesystem::path> &files)
{
    QStringList names;
    for (const std::filesystem::path &file : files) {
        names.append(displayName(file.filename()));
    }
    names.removeDuplicates();
    return names.join(QStringLiteral(", "));
}

QString summaryOf(const schema::Migration &migration, const QString &files)
{
    const QString key = keyOf(migration.from);
    switch (migration.op) {
    case schema::Migration::Op::Rename:
        return MigrationBridge::tr("Rename %1 to %2 in %3")
            .arg(key, keyOf(migration.to.value_or(migration.from)), files);
    case schema::Migration::Op::Remove:
        return MigrationBridge::tr("Remove %1 from %2").arg(key, files);
    case schema::Migration::Op::Retype:
        return MigrationBridge::tr("Convert %1 to its new form in %2").arg(key, files);
    case schema::Migration::Op::RenameValue:
        break;
    }
    return MigrationBridge::tr("Update the value of %1 in %2").arg(key, files);
}

} // namespace

MigrationBridge::MigrationBridge(core::PendingMigration pending, const schema::Migration &migration,
                                 const schema::Translation &translation, OptionBridge *option,
                                 QObject *parent)
    : QObject(parent), m_pending(std::move(pending)), m_id(toQString(migration.id)),
      m_op(static_cast<Op>(migration.op)), m_inVersion(toQString(migration.in)),
      m_summary(summaryOf(migration, fileNamesOf(m_pending.files))),
      m_note(toQString(translation.text(schema::placeOf(migration), "note", migration.note))),
      m_option(option)
{
    m_files.reserve(static_cast<qsizetype>(m_pending.files.size()));
    for (const std::filesystem::path &file : m_pending.files) {
        m_files.append(displayName(file));
    }
}

std::optional<core::MigrationChoice> MigrationBridge::toChoice(const QVariant &choice) const
{
    const std::optional<std::size_t> number = toIndex(choice);
    if (!number.has_value() || *number > UseOld || (*number == Apply) == conflict()) {
        return std::nullopt;
    }
    return static_cast<core::MigrationChoice>(*number);
}

} // namespace hyprconfig::bridge

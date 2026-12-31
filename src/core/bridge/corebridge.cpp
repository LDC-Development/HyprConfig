#include "core/bridge/corebridge.h"

#include "core/bridge/qmlvalue.h"
#include "core/issue.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <QJSEngine>
#include <QTimer>
#include <QVariantMap>
#include <string>
#include <utility>
#include <variant>

namespace hyprconfig::bridge {

CoreBridge *CoreBridge::s_instance = nullptr;

CoreBridge::CoreBridge(std::vector<std::unique_ptr<TargetBridge>> targets, QString language,
                       core::ProgramPlaces programs)
    : m_targets(std::move(targets)), m_comeBack(new QTimer(this)), m_language(std::move(language)),
      m_programs(std::move(programs))
{
    m_comeBack->setSingleShot(true);
    m_comeBack->setInterval(kComeBackTime);
    connect(m_comeBack, &QTimer::timeout, this, [this] {
        for (const auto &target : m_targets) {
            target->askOutsideAgain();
        }
    });
    // With a parent, an object that a method returns still belongs to C++ (§1, principle 7).
    for (const auto &target : m_targets) {
        target->setParent(this);
        target->setProgramFolders(m_programs.programs);
        connect(target.get(), &TargetBridge::hasUnsavedChangesChanged, this,
                &CoreBridge::tellUnsavedChanges);
        connect(target.get(), &TargetBridge::busyChanged, this, &CoreBridge::tellBusy);
    }
    s_instance = this;
}

CoreBridge::~CoreBridge()
{
    if (s_instance == this) {
        s_instance = nullptr;
    }
}

void CoreBridge::setWindowActive(bool active)
{
    if (active && m_wasLeft) { // the first time, the targets have just asked
        m_comeBack->start();
    } else {
        m_comeBack->stop();
    }
    m_wasLeft = m_wasLeft || !active;
}

CoreBridge *CoreBridge::create(QQmlEngine * /*engine*/, QJSEngine * /*scriptEngine*/)
{
    if (s_instance != nullptr) {
        QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    }
    return s_instance;
}

QList<TargetBridge *> CoreBridge::targets() const
{
    QList<TargetBridge *> targets;
    targets.reserve(static_cast<qsizetype>(m_targets.size()));
    for (const auto &target : m_targets) {
        targets.append(target.get());
    }
    return targets;
}

const core::KeyboardNames &CoreBridge::keyboardNames()
{
    if (!m_keyboard) {
        m_keyboard = core::readKeyboardNames(core::keyboardFolders(), toText(m_language));
    }
    return *m_keyboard;
}

QList<KeyboardLayoutValue> CoreBridge::keyboardLayouts()
{
    QList<KeyboardLayoutValue> all;
    for (const core::KeyboardLayout &layout : keyboardNames().layouts) {
        all.append(KeyboardLayoutValue::from(layout));
    }
    return all;
}

QList<KeyboardOptionGroupValue> CoreBridge::keyboardOptions()
{
    QList<KeyboardOptionGroupValue> all;
    for (const core::KeyboardOptionGroup &group : keyboardNames().options) {
        all.append(KeyboardOptionGroupValue::from(group));
    }
    return all;
}

QList<CommandChoiceValue> CoreBridge::installedPrograms() const
{
    QList<CommandChoiceValue> all;
    for (const core::CommandChoice &one : core::installedPrograms(m_programs, toText(m_language))) {
        all.append({.name = toQString(one.name), .command = toQString(one.command)});
    }
    return all;
}

TargetBridge *CoreBridge::target(const QString &id) const
{
    const auto found = std::ranges::find(m_targets, id, &TargetBridge::id);
    return found != m_targets.end() ? found->get() : nullptr;
}

bool CoreBridge::hasUnsavedChanges() const
{
    return std::ranges::any_of(m_targets,
                               [](const auto &target) { return target->hasUnsavedChanges(); });
}

bool CoreBridge::busy() const
{
    return std::ranges::any_of(m_targets, [](const auto &target) { return target->busy(); });
}

void CoreBridge::setConnectedMonitors(const core::ConnectedMonitors &monitors)
{
    QStringList names;
    if (monitors.has_value()) {
        for (const core::ConnectedMonitor &monitor : *monitors) {
            names.append(toQString(monitor.name));
        }
    }
    const bool knownChanged =
        monitors.has_value() != std::exchange(m_monitorsKnown, monitors.has_value());
    const bool namesChanged = names != std::exchange(m_connectedMonitors, names);
    // The targets first, so that a handler of either finds the same monitors in both.
    for (const auto &target : m_targets) {
        target->setConnectedMonitors(monitors);
    }
    if (knownChanged) {
        emit monitorsKnownChanged();
    }
    if (namesChanged) {
        emit connectedMonitorsChanged();
    }
}

void CoreBridge::tellBusy()
{
    const bool now = busy();
    if (now != std::exchange(m_wasBusy, now)) {
        emit busyChanged();
    }
}

void CoreBridge::tellUnsavedChanges()
{
    const bool now = hasUnsavedChanges();
    if (now != std::exchange(m_hadUnsavedChanges, now)) {
        emit hasUnsavedChangesChanged();
    }
}

QVariant CoreBridge::valueAt(const QVariant &value, const QVariantList &path)
{
    QVariant part = fromQml(value);
    for (const QVariant &at : path) {
        const std::optional<core::ValuePathStep> step = toStep(at);
        if (!step) {
            return {};
        }
        // An index past the end, a missing key, or a part of another kind gives an invalid value.
        if (const auto *key = std::get_if<std::string>(&*step)) {
            part = part.toMap().value(QString::fromStdString(*key));
        } else {
            part = part.toList().value(static_cast<qsizetype>(std::get<std::size_t>(*step)));
        }
    }
    return part;
}

QColor CoreBridge::toColor(const QString &value)
{
    constexpr qsizetype kLength = 9; // #RRGGBBAA
    if (value.size() != kLength || !value.startsWith(u'#')) {
        return {};
    }
    // Qt puts the alpha channel first.
    return QColor::fromString(QString(u'#' + value.sliced(7) + value.sliced(1, 6)));
}

QString CoreBridge::fromColor(const QColor &c, bool alpha)
{
    const QString argb = c.name(QColor::HexArgb).toUpper(); // #AARRGGBB
    return u'#' + argb.sliced(3) + (alpha ? argb.sliced(1, 2) : QStringLiteral("FF"));
}

} // namespace hyprconfig::bridge

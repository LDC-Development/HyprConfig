#pragma once

#include "core/bridge/corebridge.h"
#include "core/bridge/optionbridge.h"
#include "core/bridge/pagebridge.h"
#include "core/bridge/targetbridge.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <memory>
#include <QByteArray>
#include <QMetaProperty>
#include <QObject>
#include <QSet>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <utility>
#include <vector>

// Everything that can change on the bridge, and how often each signal was emitted.
class Watch
{
  public:
    explicit Watch(const hyprconfig::bridge::CoreBridge &core)
    {
        using namespace hyprconfig::bridge;
        add(core);
        for (const TargetBridge *target : core.targets()) {
            add(*target);
            for (const OptionPageBridge *page : target->pages()) {
                for (const OptionSectionBridge *section : page->sections()) {
                    for (const OptionBridge *option : section->options()) {
                        add(*option);
                    }
                }
            }
        }
    }

    // What is wrong with the signals since the last call: one that was not emitted once for a
    // property that changed, or that was for none. Empty when nothing is.
    QString check()
    {
        for (Signal &signal : m_signals) {
            bool changed = false;
            for (auto &[property, value] : signal.properties) {
                const QVariant now = property.read(signal.object);
                changed = changed || now != value;
                value = now;
            }
            const qsizetype emitted = signal.spy->count();
            signal.spy->clear();
            if (emitted != (changed ? 1 : 0)) {
                return QStringLiteral("%1 of %2: %3 times")
                    .arg(QString::fromLatin1(signal.name), signal.object->property("id").toString())
                    .arg(emitted);
            }
            if (changed) {
                m_seen.insert(signal.name);
            }
        }
        return {};
    }

    // How often each signal was emitted since the last check(). Those of none are left out.
    [[nodiscard]] QStringList counts() const
    {
        QStringList counts;
        for (const Signal &signal : m_signals) {
            if (!signal.spy->isEmpty()) {
                counts.append(QStringLiteral("%1 of %2: %3")
                                  .arg(QString::fromLatin1(signal.name),
                                       signal.object->property("id").toString())
                                  .arg(signal.spy->count()));
            }
        }
        return counts;
    }

    // The signals that were emitted for a change.
    [[nodiscard]] QSet<QByteArray> seen() const { return m_seen; }

  private:
    struct Signal
    {
        const QObject *object;
        QByteArray name;
        std::unique_ptr<QSignalSpy> spy;
        std::vector<std::pair<QMetaProperty, QVariant>> properties; // that it announces
    };

    void add(const QObject &object)
    {
        const std::size_t first = m_signals.size();
        const QMetaObject *meta = object.metaObject();
        for (int i = 0; i < meta->propertyCount(); ++i) {
            const QMetaProperty property = meta->property(i);
            if (!property.hasNotifySignal()) {
                continue;
            }
            const QByteArray name = property.notifySignal().name();
            auto signal = std::find_if(m_signals.begin() + static_cast<std::ptrdiff_t>(first),
                                       m_signals.end(),
                                       [&name](const Signal &other) { return other.name == name; });
            if (signal == m_signals.end()) {
                m_signals.push_back({
                    .object = &object,
                    .name = name,
                    .spy = std::make_unique<QSignalSpy>(&object, property.notifySignal()),
                    .properties = {},
                });
                signal = std::prev(m_signals.end());
            }
            signal->properties.emplace_back(property, property.read(&object));
        }
    }

    std::vector<Signal> m_signals;
    QSet<QByteArray> m_seen;
};

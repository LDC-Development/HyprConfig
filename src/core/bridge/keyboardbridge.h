#pragma once

#include "core/bridge/qmlvalue.h"
#include "core/keyboardnames.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>
#include <vector>

// The names of the keyboard layouts (docs/contracts/ui-bridge.md §4.1), for the pickers of the
// formats `xkb-layouts`, `xkb-variants` and `xkb-options`.
namespace hyprconfig::bridge {

// `keyboardChoice` of the bridge.
class KeyboardChoiceValue
{
    Q_GADGET
    QML_VALUE_TYPE(keyboardChoice)
    Q_PROPERTY(QString code MEMBER code)
    Q_PROPERTY(QString name MEMBER name)

  public:
    QString code;
    QString name;

    [[nodiscard]] static QList<KeyboardChoiceValue>
    from(const std::vector<core::KeyboardChoice> &choices)
    {
        QList<KeyboardChoiceValue> all;
        all.reserve(static_cast<qsizetype>(choices.size()));
        for (const core::KeyboardChoice &one : choices) {
            all.append({.code = toQString(one.code), .name = toQString(one.name)});
        }
        return all;
    }

    friend bool operator==(const KeyboardChoiceValue &, const KeyboardChoiceValue &) = default;
};

// `keyboardLayout` of the bridge.
class KeyboardLayoutValue
{
    Q_GADGET
    QML_VALUE_TYPE(keyboardLayout)
    Q_PROPERTY(QString code MEMBER code)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(QList<hyprconfig::bridge::KeyboardChoiceValue> variants MEMBER variants)

  public:
    QString code;
    QString name;
    QList<KeyboardChoiceValue> variants;

    [[nodiscard]] static KeyboardLayoutValue from(const core::KeyboardLayout &layout)
    {
        return {
            .code = toQString(layout.code),
            .name = toQString(layout.name),
            .variants = KeyboardChoiceValue::from(layout.variants),
        };
    }

    friend bool operator==(const KeyboardLayoutValue &, const KeyboardLayoutValue &) = default;
};

// `keyboardOptionGroup` of the bridge.
class KeyboardOptionGroupValue
{
    Q_GADGET
    QML_VALUE_TYPE(keyboardOptionGroup)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(bool several MEMBER several)
    Q_PROPERTY(QList<hyprconfig::bridge::KeyboardChoiceValue> options MEMBER options)

  public:
    QString name;
    bool several = false;
    QList<KeyboardChoiceValue> options;

    [[nodiscard]] static KeyboardOptionGroupValue from(const core::KeyboardOptionGroup &group)
    {
        return {
            .name = toQString(group.name),
            .several = group.several,
            .options = KeyboardChoiceValue::from(group.options),
        };
    }

    friend bool operator==(const KeyboardOptionGroupValue &,
                           const KeyboardOptionGroupValue &) = default;
};

} // namespace hyprconfig::bridge

#pragma once

#include "core/bridge/qmlvalue.h"
#include "core/targetstore.h"

#include <cstdint>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

// `GeneratedFile` and `generatedFile` of the bridge (docs/contracts/ui-bridge.md §5.7): a file that
// only HyprConfig writes, for the user to look at. The text comes from the disk and can hold
// anything, so the UI shows it as plain text.
namespace hyprconfig::bridge {

namespace GeneratedFiles {
Q_NAMESPACE
QML_NAMED_ELEMENT(GeneratedFile)

// core::GeneratedFile::State for QML: the same names, in the same order.
enum State : std::uint8_t
{
    Written,
    Changed,
    Missing,
    Unreadable,
};
Q_ENUM_NS(State)
} // namespace GeneratedFiles

class GeneratedFileValue
{
    Q_GADGET
    QML_VALUE_TYPE(generatedFile)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(hyprconfig::bridge::GeneratedFiles::State state MEMBER state)
    Q_PROPERTY(QString text MEMBER text)
    Q_PROPERTY(bool sensitive MEMBER sensitive)

  public:
    QString name; // for display
    GeneratedFiles::State state = GeneratedFiles::Missing;
    QString text;
    bool sensitive = false; // the UI covers the text until the user asks to see it

    [[nodiscard]] static GeneratedFileValue from(const core::GeneratedFile &file)
    {
        return {
            .name = displayName(file.path),
            .state = static_cast<GeneratedFiles::State>(file.state),
            .text = toQString(file.text),
            .sensitive = file.sensitive,
        };
    }

    friend bool operator==(const GeneratedFileValue &, const GeneratedFileValue &) = default;
};

} // namespace hyprconfig::bridge

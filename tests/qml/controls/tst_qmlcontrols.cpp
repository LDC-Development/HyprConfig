// Runs the QML tests of the controls in qml/controls/ (tests/qml/tst_*.qml) against the fake
// bridge in tests/fakes/bridge/. See docs/testing.md.

#include <QCoreApplication>
#include <QObject>
#include <QString>
#include <QtQml/qqmlextensionplugin.h>
#include <QtQuickTest/quicktest.h>
#include <QTranslator>

Q_IMPORT_QML_PLUGIN(HyprConfig_CorePlugin)
Q_IMPORT_QML_PLUGIN(HyprConfig_ControlsPlugin)

namespace {

// Loads the English singular and plural of the counted texts, as main() does in the app.
class ControlsTestSetup : public QObject
{
    Q_OBJECT

  public slots:
    void applicationAvailable()
    {
        if (!m_english.load(QStringLiteral(":/i18n/hyprconfig_en.qm"))) {
            qFatal("the English plurals do not load");
        }
        QCoreApplication::installTranslator(&m_english);
    }

  private:
    QTranslator m_english;
};

} // namespace

QUICK_TEST_MAIN_WITH_SETUP(qmlcontrols, ControlsTestSetup)

#include "tst_qmlcontrols.moc"

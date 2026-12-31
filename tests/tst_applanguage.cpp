// Tests for the language of the app (core/applanguage.h).

#include "core/applanguage.h"

#include <QFile>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>

using hyprconfig::core::chooseLanguage;
using hyprconfig::core::windowLocales;

namespace {

class TestAppLanguage : public QObject
{
    Q_OBJECT

  private slots:
    void theLocalesOfTheWindow();
    void chosen_data();
    void chosen();
};

void TestAppLanguage::theLocalesOfTheWindow()
{
    const QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QCOMPARE(windowLocales(folder.path()), QStringList{});
    for (const char *name : {
             "hyprconfig_pt_BR.qm",
             "hyprconfig_en.qm",
             "hyprconfig_de.qm",
             "qtbase_fr.qm",
             "hyprconfig_it.ts",
         }) {
        QVERIFY(QFile(folder.filePath(QString::fromLatin1(name))).open(QIODevice::WriteOnly));
    }
    QCOMPARE(windowLocales(folder.path()),
             (QStringList{QStringLiteral("de"), QStringLiteral("en"), QStringLiteral("pt_BR")}));
    QCOMPARE(windowLocales(folder.filePath(QStringLiteral("missing"))), QStringList{});
}

void TestAppLanguage::chosen_data()
{
    QTest::addColumn<QStringList>("preferred");
    QTest::addColumn<QStringList>("window");
    QTest::addColumn<QString>("language");
    const auto list = [](const char *words) {
        return QString::fromLatin1(words).split(u' ', Qt::SkipEmptyParts);
    };
    const auto row = [&list](const char *name, const char *preferred, const char *window,
                             const char *language) {
        QTest::newRow(name) << list(preferred) << list(window) << QString::fromLatin1(language);
    };
    row("the window is only in English", "pt-Latn-BR pt-BR pt", "en", "");
    row("the user's own", "pt-Latn-BR pt-BR pt", "de en pt_BR", "pt_BR");
    row("without the country", "de-Latn-AT de-AT de", "de en pt_BR", "de");
    row("another country", "pt-Latn-PT pt-PT pt", "en pt_BR", "");
    row("the second choice", "fr-FR fr de-DE de", "de en pt_BR", "de");
    row("English first", "en-US en pt-BR pt", "en pt_BR", "");
    row("English after one that is missing", "fr en-GB en pt-BR", "en pt_BR", "");
    row("no language", "C", "en pt_BR", "");
    row("nothing", "", "en pt_BR", "");
}

void TestAppLanguage::chosen()
{
    QFETCH(const QStringList, preferred);
    QFETCH(const QStringList, window);
    QFETCH(const QString, language);
    QCOMPARE(chooseLanguage(preferred, window), language);
}

} // namespace

QTEST_GUILESS_MAIN(TestAppLanguage)
#include "tst_applanguage.moc"

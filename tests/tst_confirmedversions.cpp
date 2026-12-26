// Tests for the untested versions that the user accepted (core/confirmedversions.h).

#include "core/confirmedversions.h"

#include <filesystem>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QObject>
#include <QString>
#include <QTemporaryDir>
#include <QTest>
#include <string>

using hyprconfig::core::schema::Version;
using hyprconfig::core::version::ConfirmedVersions;

namespace {

constexpr Version kOne{.major = 0, .minor = 58, .patch = 0};
constexpr Version kTwo{.major = 1, .minor = 2, .patch = 30};

class TestConfirmedVersions : public QObject
{
    Q_OBJECT

  private slots:
    void init();
    void staysAfterTheAppIsClosed();
    void unreadable_data();
    void unreadable();
    void folderThatCannotBeMade();
    void relativePath();

  private:
    [[nodiscard]] std::filesystem::path path(const char *name) const;
    [[nodiscard]] QByteArray contentOf(const char *name) const;

    QTemporaryDir m_folder;
};

void TestConfirmedVersions::init()
{
    m_folder = QTemporaryDir();
    QVERIFY(m_folder.isValid());
}

std::filesystem::path TestConfirmedVersions::path(const char *name) const
{
    return m_folder.filePath(QString::fromLatin1(name)).toStdString();
}

QByteArray TestConfirmedVersions::contentOf(const char *name) const
{
    QFile file(m_folder.filePath(QString::fromLatin1(name)));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("no file");
}

void TestConfirmedVersions::staysAfterTheAppIsClosed()
{
    const std::filesystem::path file = path("state/app/confirmed.json");
    {
        ConfirmedVersions versions(file);
        QVERIFY(!versions.contains("hyprland", kOne));
        QVERIFY(!std::filesystem::exists(file)); // looking writes nothing
        QVERIFY(versions.add("hyprland", kOne));
        QVERIFY(versions.contains("hyprland", kOne));
        QVERIFY(!versions.contains("hyprland", kTwo));
        QVERIFY(!versions.contains("caelestia", kOne));
    }
    {
        ConfirmedVersions versions(file);
        QVERIFY(versions.contains("hyprland", kOne));
        QVERIFY(versions.add("hyprland", kOne)); // again
        QVERIFY(versions.add("hyprland", kTwo));
        QVERIFY(versions.add("caelestia", kTwo));
    }
    const ConfirmedVersions versions(file);
    QVERIFY(versions.contains("hyprland", kOne));
    QVERIFY(versions.contains("hyprland", kTwo));
    QVERIFY(versions.contains("caelestia", kTwo));
    QVERIFY(!versions.contains("caelestia", kOne));
    QCOMPARE(contentOf("state/app/confirmed.json").simplified(),
             R"({ "caelestia": [ "1.2.30" ], "hyprland": [ "0.58.0", "1.2.30" ] })");
}

void TestConfirmedVersions::unreadable_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<bool>("known"); // 0.58.0
    QTest::newRow("empty") << QByteArray() << false;
    QTest::newRow("not JSON") << QByteArray("{") << false;
    QTest::newRow("a list") << QByteArray(R"(["0.58.0"])") << false;
    QTest::newRow("not a list") << QByteArray(R"({"hyprland": "0.58.0"})") << false;
    QTest::newRow("too deep") << QByteArray(R"({"hyprland": [["0.58.0"]]})") << false;
    QTest::newRow("too large") << R"({"hyprland": ["0.58.0"]})" + QByteArray(70000, ' ') << false;
    QTest::newRow("other values") << QByteArray(R"({"hyprland": [1, "0.58", "0.58.0"], "x": null})")
                                  << true;
}

// What can't be read is left out, and does not stop the next version from being kept.
void TestConfirmedVersions::unreadable()
{
    QFETCH(const QByteArray, content);
    QFETCH(const bool, known);
    QFile file(m_folder.filePath(QStringLiteral("confirmed.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(content), content.size());
    file.close();

    ConfirmedVersions versions(path("confirmed.json"));
    QCOMPARE(versions.contains("hyprland", kOne), known);
    QVERIFY(versions.add("hyprland", kTwo));
    const ConfirmedVersions again(path("confirmed.json"));
    QVERIFY(again.contains("hyprland", kTwo));
    QCOMPARE(again.contains("hyprland", kOne), known);
}

void TestConfirmedVersions::folderThatCannotBeMade()
{
    QFile file(m_folder.filePath(QStringLiteral("file")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    ConfirmedVersions versions(path("file/confirmed.json"));
    QVERIFY(!versions.add("hyprland", kOne));
    QVERIFY(versions.contains("hyprland", kOne)); // until the app quits
}

// The folder that the app was started in has nothing to do with it.
void TestConfirmedVersions::relativePath()
{
    QFile file(m_folder.filePath(QStringLiteral("confirmed.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray text = R"({"hyprland": ["0.58.0"]})";
    QCOMPARE(file.write(text), text.size());
    file.close();
    QVERIFY(ConfirmedVersions(path("confirmed.json")).contains("hyprland", kOne));

    const QString before = QDir::currentPath();
    QVERIFY(QDir::setCurrent(m_folder.path()));
    ConfirmedVersions versions("confirmed.json");
    const bool wasRead = versions.contains("hyprland", kOne);
    const bool wasWritten = versions.add("hyprland", kTwo);
    QVERIFY(QDir::setCurrent(before));
    QVERIFY(!wasRead);
    QVERIFY(!wasWritten);
    QVERIFY(versions.contains("hyprland", kTwo));
    QCOMPARE(contentOf("confirmed.json"), text);
}

} // namespace

QTEST_GUILESS_MAIN(TestConfirmedVersions)
#include "tst_confirmedversions.moc"

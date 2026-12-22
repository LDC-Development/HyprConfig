// Tests for loading the schema files and translations of a target (core/schemaloader.h).
//
// What each rule of the format accepts and refuses is in the cases shared with
// tools/check_schemas.py (run by tst_schemaconformance, through parseSchemaFile()). Here: how an
// error is described, which files of a folder are read, and what refuses the whole target.

#include "core/issue.h"
#include "core/json.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"
#include "core/schematranslation.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>
#include <QTest>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
using namespace hyprconfig::core::schema;

namespace {

using Read = std::variant<SchemaFile, FileError>;
using Loaded = std::variant<std::vector<SchemaFile>, LoadError>;

constexpr const char *kTarget = "test_shell";

const Locations &locations()
{
    static const std::optional<Locations> all = makeLocations({
        {.id = "main", .format = FileFormat::Json, .scope = Scope::Global, .pathRoot = "main"},
    });
    if (!all) {
        qFatal("the test locations are not valid");
    }
    return *all;
}

// A schema with one option for the versions from `min` up to `max` (JSON: a string or null).
QByteArray schemaText(const QByteArray &min = "1.0.0", const QByteArray &max = "null",
                      const QByteArray &target = kTarget)
{
    return R"({"hyprconfigSchema":1,"target":")" + target +
           R"(","title":"Test","versions":{"min":")" + min + R"(","max":)" + max +
           R"(},"groups":[{"id":"page","title":"Page","sections":[{"id":"main","options":["on"]}]}],)"
           R"("options":{"on":{"type":"boolean","default":true,"title":"On"}},)"
           R"("storage":{"bindings":{"on":{"global":{"location":"main","path":["on"]}}},)"
           R"("migrations":[{"id":"gone","in":"1.0.0","op":"remove",)"
           R"("at":{"location":"main","path":["old"]}}]}})";
}

Read parse(const QByteArray &text)
{
    return parseSchemaFile(
        std::string_view(text.constData(), static_cast<std::size_t>(text.size())), kTarget,
        locations());
}

const DocumentError *documentError(const Read &read)
{
    const auto *failure = std::get_if<FileError>(&read);
    return failure != nullptr ? std::get_if<DocumentError>(failure) : nullptr;
}

std::optional<json::ReadErrorCode> readError(const LoadError &failure)
{
    const auto *error = std::get_if<json::ReadError>(&failure.error);
    return error != nullptr ? std::optional(error->code) : std::nullopt;
}

// A folder of schemas in a temporary directory.
class SchemaRoot
{
  public:
    SchemaRoot()
    {
        if (!m_dir.isValid() || !QDir(m_dir.path()).mkdir(QString::fromLatin1(kTarget))) {
            qFatal("cannot make a temporary directory");
        }
    }

    [[nodiscard]] QString path(const QString &name) const
    {
        return m_dir.filePath(QString::fromLatin1(kTarget) + u'/' + name);
    }

    void write(const QString &name, const QByteArray &text) const
    {
        QFile file(path(name));
        if (!file.open(QIODevice::WriteOnly) || file.write(text) != text.size()) {
            qFatal("cannot write a test file");
        }
    }

    void writeTranslation(const QByteArray &locale, const QByteArray &text) const
    {
        QDir(path(QString())).mkpath(QStringLiteral("i18n"));
        write(u"i18n/" + QString::fromLatin1(locale) + u".json", text);
    }

    [[nodiscard]] std::filesystem::path root() const
    {
        return QFile::encodeName(m_dir.path()).toStdString();
    }

    [[nodiscard]] Loaded load(std::string_view target = kTarget) const
    {
        return loadSchemas(root(), target, locations());
    }

  private:
    QTemporaryDir m_dir;
};

// The first version of each loaded file, "1.0.0 2.0.0", or what went wrong.
QByteArray summary(const Loaded &loaded)
{
    if (const auto *failure = std::get_if<LoadError>(&loaded)) {
        return "error in " + QByteArray::fromStdString(failure->file);
    }
    QByteArrayList versions;
    for (const SchemaFile &file : std::get<std::vector<SchemaFile>>(loaded)) {
        const Version min = file.catalog.versions.min();
        versions.append(QByteArray::number(min.major) + '.' + QByteArray::number(min.minor) + '.' +
                        QByteArray::number(min.patch));
    }
    return versions.join(' ');
}

QByteArray translationText(const QByteArray &locale)
{
    return R"({"hyprconfigTranslation":1,"locale":")" + locale +
           R"(","strings":{"on:title":"Ligado","on:keywords":["luz"]}})";
}

// A translation with `count` keys, each with one search word.
QByteArray manyWordsText(int count)
{
    QByteArrayList keys;
    for (int i = 0; i < count; ++i) {
        keys.append(QByteArray(R"("ID:keywords":["x"])").replace("ID", QByteArray::number(i)));
    }
    return R"({"hyprconfigTranslation":1,"locale":"de","strings":{)" + keys.join(',') + "}}";
}

// The locale of what was loaded, or what went wrong.
std::string localeOf(const std::variant<Translation, LoadError> &loaded)
{
    const auto *failure = std::get_if<LoadError>(&loaded);
    return failure != nullptr ? "error in " + failure->file : std::get<Translation>(loaded).locale;
}

class TestSchemaLoader : public QObject
{
    Q_OBJECT

  private slots:
    void aWholeFile()
    {
        const Read read = parse(schemaText());
        const auto *file = std::get_if<SchemaFile>(&read);
        QVERIFY(file != nullptr);
        QCOMPARE(file->catalog.target, kTarget);
        QCOMPARE(file->catalog.options.size(), std::size_t{1});
        QCOMPARE(file->bindings.size(), std::size_t{1});
        QVERIFY(file->bindings.front().global.has_value());
        QCOMPARE(file->migrations.size(), std::size_t{1});
        QCOMPARE(file->migrations.front().id, "gone");
    }

    void notJson()
    {
        const Read read = parse("{\n  \"a\": x\n}");
        const auto *failure = std::get_if<FileError>(&read);
        QVERIFY(failure != nullptr);
        const auto *error = std::get_if<json::ParseError>(failure);
        QVERIFY(error != nullptr);
        QCOMPARE(error->code, json::ParseErrorCode::UnexpectedCharacter);
        QCOMPARE(error->line, std::size_t{2});
    }

    void tooManyBytes()
    {
        QByteArray text = schemaText();
        text.append(QByteArray(static_cast<qsizetype>(json::schemaFileLimits.maxBytes), ' '));
        const Read read = parse(text);
        const auto *failure = std::get_if<FileError>(&read);
        QVERIFY(failure != nullptr);
        const auto *error = std::get_if<json::ParseError>(failure);
        QVERIFY(error != nullptr);
        QCOMPARE(error->code, json::ParseErrorCode::TooLarge);
    }

    // One error of each step, with its place. `from` and `to` change the text of a good file.
    void brokenRule_data()
    {
        QTest::addColumn<QByteArray>("from");
        QTest::addColumn<QByteArray>("to");
        QTest::addColumn<SchemaErrorCode>("code");
        QTest::addColumn<QByteArray>("where");

        using enum SchemaErrorCode;
        QTest::newRow("the document")
            << QByteArray(R"("title":"Test",)") << QByteArray() << MissingKeyword << QByteArray();
        QTest::newRow("the catalog")
            << QByteArray(R"("type":"boolean")") << QByteArray(R"("type":"bool")")
            << BadKeywordValue << QByteArray("/options/on/type");
        QTest::newRow("an item of a list")
            << QByteArray(R"("options":["on"])") << QByteArray(R"("options":["on","off"])")
            << UnknownOption << QByteArray("/groups/0/sections/0/options/1");
        QTest::newRow("the target") << QByteArray(kTarget) << QByteArray("other_shell")
                                    << WrongTarget << QByteArray("/target");
        QTest::newRow("a binding")
            << QByteArray(R"("location":"main","path":["on"])")
            << QByteArray(R"("location":"other","path":["on"])") << UnknownLocation
            << QByteArray("/storage/bindings/on/global/location");
        QTest::newRow("a migration")
            << QByteArray(R"("op":"remove")") << QByteArray(R"("op":"delete")") << BadKeywordValue
            << QByteArray("/storage/migrations/0/op");
        // Keys that could forge a line, or hide text, in a log.
        QTest::newRow("a key with a line break")
            << QByteArray(R"("title":"On"})") << QByteArray(R"("title":"On","a\nb":1})")
            << UnknownKeyword << QByteArray("/options/on/#3");
        QTest::newRow("a key that is not ASCII")
            << QByteArray(R"("title":"On"})") << QByteArray("\"title\":\"On\",\"\u00e9\":1}")
            << UnknownKeyword << QByteArray("/options/on/#3");
        QTest::newRow("a key with a slash")
            << QByteArray(R"("title":"On"})") << QByteArray(R"("title":"On","a/b":1})")
            << UnknownKeyword << QByteArray("/options/on/#3");
        QTest::newRow("an empty key")
            << QByteArray(R"("title":"On"})") << QByteArray(R"("title":"On","":1})")
            << UnknownKeyword << QByteArray("/options/on/#3");
        QTest::newRow("the longest key shown")
            << QByteArray(R"("title":"On"})")
            << QByteArray(R"("title":"On",")" + QByteArray(128, 'k') + R"(":1})") << UnknownKeyword
            << QByteArray("/options/on/" + QByteArray(128, 'k'));
        QTest::newRow("a longer key")
            << QByteArray(R"("title":"On"})")
            << QByteArray(R"("title":"On",")" + QByteArray(129, 'k') + R"(":1})") << UnknownKeyword
            << QByteArray("/options/on/#3");
    }
    void brokenRule()
    {
        QFETCH(const QByteArray, from);
        QFETCH(const QByteArray, to);
        QFETCH(const SchemaErrorCode, code);
        QFETCH(const QByteArray, where);
        QByteArray text = schemaText();
        QCOMPARE(text.count(from), 1);
        text.replace(from, to);
        const Read read = parse(text);
        const DocumentError *error = documentError(read);
        QVERIFY(error != nullptr);
        QCOMPARE(error->where, where.toStdString());
        QCOMPARE(error->code, code);
    }

    void whatTheValueCheckSaid()
    {
        QByteArray text = schemaText();
        text.replace(R"("default":true)", R"("default":1)");
        const Read read = parse(text);
        const DocumentError *error = documentError(read);
        QVERIFY(error != nullptr);
        QCOMPARE(error->code, SchemaErrorCode::BadDefault);
        QVERIFY(error->valueIssue == IssueCode::WrongType);
        QCOMPARE(error->where, "/options/on/default");
    }

    // By version, not by name: "10.0.json" sorts before "9.0.json".
    void filesInVersionOrder()
    {
        const SchemaRoot root;
        root.write(QStringLiteral("10.0.json"), schemaText("10.0.0"));
        root.write(QStringLiteral("9.0.json"), schemaText("9.0.0", R"("10.0.0")"));
        root.write(QStringLiteral("2.6.json"), schemaText("2.6.0", R"("2.7.0")"));
        QCOMPARE(summary(root.load()), "2.6.0 9.0.0 10.0.0");
    }

    void otherFilesAreLeftAlone()
    {
        const SchemaRoot root;
        root.write(QStringLiteral("1.0.json"), schemaText());
        for (const char *name : {
                 "README.md",
                 "1.0.json~",
                 "1.0.json.bak",
                 ".1.0.json",
                 "v2.json",
                 "2.0.JSON",
                 "2.0 .json",
                 "2.0\n.json",
                 "json",
                 ".json",
             }) {
            root.write(QString::fromLatin1(name), "not a schema");
        }
        QVERIFY(QDir(root.path(QString())).mkdir(QStringLiteral("i18n")));
        root.write(QStringLiteral("i18n/pt_BR.json"), "not a schema");
        QCOMPARE(summary(root.load()), "1.0.0");
    }

    void noFiles()
    {
        const SchemaRoot root;
        QCOMPARE(summary(root.load()), "");
        QCOMPARE(summary(root.load("other_shell")), "");
    }

    // The name never leads out of the root, and a target is always an id.
    void aTargetThatIsNotAnId()
    {
        const SchemaRoot root;
        root.write(QStringLiteral("1.0.json"), "not a schema");
        QCOMPARE(summary(root.load()), "error in 1.0.json");
        for (const std::string_view name :
             {"", ".", "..", "../x", "test_shell/", "./test_shell", "/etc", "Test"}) {
            QCOMPARE(summary(root.load(name)), "");
        }
        const std::string absolute = (root.root() / kTarget).string();
        QCOMPARE(summary(root.load(absolute)), "");
    }

    void oneBadFileRefusesTheTarget()
    {
        const SchemaRoot root;
        root.write(QStringLiteral("1.0.json"), schemaText("1.0.0", R"("2.0.0")"));
        root.write(QStringLiteral("2.0.json"), schemaText("2.0.0", R"("3.0.0")", "other_shell"));
        root.write(QStringLiteral("3.0.json"), "{");
        const Loaded loaded = root.load();
        const auto *failure = std::get_if<LoadError>(&loaded);
        QVERIFY(failure != nullptr);
        QCOMPARE(failure->file, "2.0.json");
        const auto *error = std::get_if<DocumentError>(&failure->error);
        QVERIFY(error != nullptr);
        QCOMPARE(error->code, SchemaErrorCode::WrongTarget);
    }

    // A command that only one version has counts for the migrations of every file (§11.3). Which
    // migrations are refused is in the shared cases; here, how the error is described.
    void aCommandOfAnotherFile()
    {
        QByteArray command = schemaText("1.0.0", R"("2.0.0")");
        command.replace(R"("type":"boolean","default":true)",
                        R"("type":"string","default":"","x-executes":true)");
        QByteArray rename = schemaText("2.0.0");
        rename.replace(R"("path":["on"])", R"("path":["new"])");
        rename.replace(R"("op":"remove","at":{"location":"main","path":["old"]})",
                       R"("op":"rename","from":{"location":"main","path":["on"]},)"
                       R"("to":{"location":"main","path":["new"]})");
        QVERIFY(std::holds_alternative<SchemaFile>(parse(command)));
        QVERIFY(std::holds_alternative<SchemaFile>(parse(rename)));

        const SchemaRoot root;
        root.write(QStringLiteral("2.0.json"), rename);
        QCOMPARE(summary(root.load()), "2.0.0");
        root.write(QStringLiteral("1.0.json"), command);
        const Loaded loaded = root.load();
        const auto *failure = std::get_if<LoadError>(&loaded);
        QVERIFY(failure != nullptr);
        QCOMPARE(failure->file, "2.0.json");
        const auto *error = std::get_if<DocumentError>(&failure->error);
        QVERIFY(error != nullptr);
        QCOMPARE(error->code, SchemaErrorCode::ChangesCommand);
        QCOMPARE(error->where, "/storage/migrations/0");
    }

    void ranges_data()
    {
        QTest::addColumn<QByteArray>("firstMax");
        QTest::addColumn<QByteArray>("secondMin");
        QTest::addColumn<bool>("valid");

        QTest::newRow("next to each other")
            << QByteArray(R"("2.0.0")") << QByteArray("2.0.0") << true;
        QTest::newRow("with a gap") << QByteArray(R"("2.0.0")") << QByteArray("2.0.1") << true;
        QTest::newRow("one version in both")
            << QByteArray(R"("2.0.1")") << QByteArray("2.0.0") << false;
        QTest::newRow("after one without an end")
            << QByteArray("null") << QByteArray("2.0.0") << false;
        QTest::newRow("from the same version")
            << QByteArray(R"("2.0.0")") << QByteArray("1.0.0") << false;
    }
    void ranges()
    {
        QFETCH(const QByteArray, firstMax);
        QFETCH(const QByteArray, secondMin);
        QFETCH(const bool, valid);
        const SchemaRoot root;
        // The names are in the other order, so only the versions decide which one is later. Two
        // files from the same version stay in the order of their names.
        const bool same = secondMin == "1.0.0";
        const QString first = same ? QStringLiteral("1.json") : QStringLiteral("9.json");
        const QString second = same ? QStringLiteral("9.json") : QStringLiteral("1.json");
        root.write(first, schemaText("1.0.0", firstMax));
        root.write(second, schemaText(secondMin, R"("3.0.0")"));
        const Loaded loaded = root.load();
        const auto *failure = std::get_if<LoadError>(&loaded);
        QCOMPARE(failure == nullptr, valid);
        if (failure != nullptr) {
            QCOMPARE(failure->file, second.toStdString());
            const auto *error = std::get_if<DocumentError>(&failure->error);
            QVERIFY(error != nullptr);
            QCOMPARE(error->code, SchemaErrorCode::OverlappingVersions);
            QCOMPARE(error->where, "/versions");
        }
    }

    // A range inside the first one, before a third file: every pair must be apart.
    void aRangeInsideAnother()
    {
        const SchemaRoot root;
        root.write(QStringLiteral("1.json"), schemaText("1.0.0", R"("4.0.0")"));
        root.write(QStringLiteral("2.json"), schemaText("2.0.0", R"("2.1.0")"));
        root.write(QStringLiteral("3.json"), schemaText("3.0.0", R"("3.1.0")"));
        QCOMPARE(summary(root.load()), "error in 2.json");
    }

    void aFileThatCannotBeRead()
    {
        const SchemaRoot root;
        root.write(QStringLiteral("1.0.json"),
                   QByteArray(static_cast<qsizetype>(json::schemaFileLimits.maxBytes) + 1, ' '));
        const Loaded tooLarge = root.load();
        const auto *failure = std::get_if<LoadError>(&tooLarge);
        QVERIFY(failure != nullptr);
        QCOMPARE(failure->file, "1.0.json");
        QVERIFY(readError(*failure) == json::ReadErrorCode::TooLarge);
    }

    void aFolderNamedLikeAFile()
    {
        const SchemaRoot root;
        QVERIFY(QDir(root.path(QString())).mkdir(QStringLiteral("1.0.json")));
        const Loaded loaded = root.load();
        const auto *failure = std::get_if<LoadError>(&loaded);
        QVERIFY(failure != nullptr);
        QVERIFY(readError(*failure) == json::ReadErrorCode::NotRegularFile);
    }

    // Opening a FIFO with no writer would block.
    void aFifo()
    {
        const SchemaRoot root;
        const QByteArray path = QFile::encodeName(root.path(QStringLiteral("1.0.json")));
        if (::mkfifo(path.constData(), 0600) != 0) {
            QSKIP("mkfifo is not available here");
        }
        const Loaded loaded = root.load();
        const auto *failure = std::get_if<LoadError>(&loaded);
        QVERIFY(failure != nullptr);
        QVERIFY(readError(*failure) == json::ReadErrorCode::NotRegularFile);
    }

    void aFileInPlaceOfTheFolder()
    {
        const SchemaRoot root;
        root.write(QStringLiteral("1.0.json"), schemaText());
        const Loaded loaded = loadSchemas(root.root() / kTarget / "1.0.json", kTarget, locations());
        const auto *failure = std::get_if<LoadError>(&loaded);
        QVERIFY(failure != nullptr);
        QCOMPARE(failure->file, "");
        QVERIFY(readError(*failure) == json::ReadErrorCode::ReadFailed);
    }

    void aFolderThatCannotBeListed()
    {
        if (::geteuid() == 0) {
            QSKIP("root can list every folder");
        }
        const SchemaRoot root;
        root.write(QStringLiteral("1.0.json"), schemaText());
        const std::string folder = (root.root() / kTarget).string();
        QCOMPARE(::chmod(folder.c_str(), 0100), 0);
        const Loaded loaded = root.load();
        QCOMPARE(::chmod(folder.c_str(), 0700), 0);
        const auto *failure = std::get_if<LoadError>(&loaded);
        QVERIFY(failure != nullptr);
        QCOMPARE(failure->file, "");
        QVERIFY(readError(*failure) == json::ReadErrorCode::ReadFailed);
    }

    // Some systems install files as links.
    void aLinkedFile()
    {
        const SchemaRoot root;
        root.write(QStringLiteral("installed"), schemaText());
        QVERIFY(QFile::link(root.path(QStringLiteral("installed")),
                            root.path(QStringLiteral("1.0.json"))));
        QCOMPARE(summary(root.load()), "1.0.0");
    }

    void aTranslation()
    {
        const SchemaRoot root;
        root.writeTranslation("pt_BR", translationText("pt_BR"));
        const auto loaded = loadTranslation(root.root(), kTarget, "pt_BR");
        const auto *translation = std::get_if<Translation>(&loaded);
        QVERIFY(translation != nullptr);
        QCOMPARE(translation->locale, "pt_BR");
        QCOMPARE(translation->text("on", "title", "On"), "Ligado");
    }

    // English, without an error: no file, and names that must never become part of a path.
    void noTranslation()
    {
        const SchemaRoot root;
        QCOMPARE(localeOf(loadTranslation(root.root(), kTarget, "de")), "");
        root.writeTranslation("de", "not a translation");
        QCOMPARE(localeOf(loadTranslation(root.root(), kTarget, "de")), "error in i18n/de.json");
        for (const std::string_view locale :
             {"", ".", "../i18n/de", "de.json", "de/", "DE", "fr"}) {
            QCOMPARE(localeOf(loadTranslation(root.root(), kTarget, locale)), "");
        }
        for (const std::string_view target : {"", "..", "./test_shell", "other_shell"}) {
            QCOMPARE(localeOf(loadTranslation(root.root(), target, "de")), "");
        }
    }

    // One broken text refuses the whole file, and the error says where.
    void aBrokenTranslation()
    {
        const SchemaRoot root;
        root.writeTranslation("de", translationText("de").replace("Ligado", "<b>"));
        const auto loaded = loadTranslation(root.root(), kTarget, "de");
        const auto *failure = std::get_if<LoadError>(&loaded);
        QVERIFY(failure != nullptr);
        QCOMPARE(failure->file, "i18n/de.json");
        const auto *error = std::get_if<DocumentError>(&failure->error);
        QVERIFY(error != nullptr);
        QCOMPARE(error->code, SchemaErrorCode::BadText);
        QCOMPARE(error->where, "/strings/on:title");

        // The language is that of the name.
        root.writeTranslation("de", translationText("pt_BR"));
        const auto other = loadTranslation(root.root(), kTarget, "de");
        const auto *wrong = std::get_if<LoadError>(&other);
        QVERIFY(wrong != nullptr);
        const auto *locale = std::get_if<DocumentError>(&wrong->error);
        QVERIFY(locale != nullptr);
        QCOMPARE(locale->code, SchemaErrorCode::WrongLocale);
    }

    void aTranslationThatCannotBeRead()
    {
        const SchemaRoot root;
        // One byte more than a translation may have, which a schema may still have.
        QByteArray text = translationText("de");
        text.append(QByteArray(
            static_cast<qsizetype>(json::translationFileLimits.maxBytes) + 1 - text.size(), ' '));
        root.writeTranslation("de", text);
        const auto tooLarge = loadTranslation(root.root(), kTarget, "de");
        const auto *failure = std::get_if<LoadError>(&tooLarge);
        QVERIFY(failure != nullptr);
        QVERIFY(readError(*failure) == json::ReadErrorCode::TooLarge);
        text.chop(1);
        root.writeTranslation("de", text);
        QCOMPARE(localeOf(loadTranslation(root.root(), kTarget, "de")), "de");

        QVERIFY(QDir(root.path(QString())).mkpath(QStringLiteral("i18n/fr.json")));
        const auto folder = loadTranslation(root.root(), kTarget, "fr");
        const auto *notAFile = std::get_if<LoadError>(&folder);
        QVERIFY(notAFile != nullptr);
        QVERIFY(readError(*notAFile) == json::ReadErrorCode::NotRegularFile);
    }

    // Many keys of the longest kind still take no time worth noting.
    void manyWords()
    {
        const QByteArray text = manyWordsText(40000);
        const auto read = parseTranslationFile(
            std::string_view(text.constData(), static_cast<std::size_t>(text.size())), "de");
        const auto *translation = std::get_if<Translation>(&read);
        QVERIFY(translation != nullptr);
        QCOMPARE(translation->searchWords.size(), std::size_t{40000});
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestSchemaLoader)
#include "tst_schemaloader.moc"

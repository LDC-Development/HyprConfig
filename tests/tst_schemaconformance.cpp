#include "core/issue.h"
#include "core/json.h"
#include "core/migrate.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "core/targetedit.h"
#include "core/targetfile.h"
#include "core/valuecheck.h"
#include "core/valueschema.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QString>
#include <QTemporaryDir>
#include <QTest>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// The conformance cases the core shares with tools/check_schemas.py
// (tests/data/schemas/conformance/README.md): both must give the same answers.

namespace core = hyprconfig::core;
namespace json = hyprconfig::core::json;
namespace schema = hyprconfig::core::schema;
using hyprconfig::core::Issue;
using hyprconfig::core::issueCodeName;
using hyprconfig::core::ValuePathStep;

namespace {

// The case files hold nodes that nest up to the contract's own limit, a few levels down.
constexpr json::Limits kCaseFileLimits{.maxBytes = std::size_t{1024} * 1024, .maxDepth = 64};

std::filesystem::path testSchemas()
{
    return std::filesystem::path(HYPRCONFIG_TEST_DATA_DIR) / "schemas";
}

// A JSON file, or null when it cannot be read.
json::Value readData(const std::filesystem::path &path)
{
    const auto file = json::readFile(path, kCaseFileLimits.maxBytes);
    const auto *bytes = std::get_if<std::string>(&file);
    if (bytes == nullptr) {
        return {};
    }
    auto result = json::parse(*bytes, kCaseFileLimits);
    auto *value = std::get_if<json::Value>(&result);
    return value != nullptr ? std::move(*value) : json::Value{};
}

json::Value readCases(const char *name)
{
    return readData(testSchemas() / "conformance" / name);
}

std::string_view textOf(const json::Value &object, std::string_view key)
{
    const json::Value *value = object.find(key);
    return value != nullptr ? value->string() : std::string_view{};
}

bool flagOf(const json::Value &object, std::string_view key)
{
    const json::Value *value = object.find(key);
    return value != nullptr && value->boolean();
}

// The case's `node`, read with its `defs`; nothing when the core refuses either.
std::optional<schema::ValueSchema> readNode(const json::Value &testCase)
{
    schema::Definitions definitions;
    if (const json::Value *defs = testCase.find("defs")) {
        auto parsed = schema::parseDefinitions(*defs);
        auto *read = std::get_if<schema::Definitions>(&parsed);
        if (read == nullptr) {
            return std::nullopt;
        }
        definitions = std::move(*read);
    }
    const schema::NodeContext context{.optionRoot = flagOf(testCase, "root")};
    auto parsed = schema::parseValueSchema(*testCase.find("node"), context, definitions);
    auto *node = std::get_if<schema::ValueSchema>(&parsed);
    return node != nullptr ? std::optional(std::move(*node)) : std::nullopt;
}

// Whether the node's default, if it has one, passes validateValue(). The parser has checked it on
// its own, so both checks must agree.
bool defaultIsValid(const schema::ValueSchema &node)
{
    // A scalar keeps its annotations in `scalar`.
    const std::optional<json::Value> &value = node.kind == schema::ValueSchema::Kind::Scalar
                                                  ? node.scalar.defaultValue
                                                  : node.defaultValue;
    return !value || schema::validateValue(node, *value).empty();
}

// Files that hold the default of every option of `schema`, for the global scope.
std::vector<core::FileTree> filesOf(const schema::SchemaFile &schema,
                                    const schema::Locations &locations)
{
    std::vector<core::ValueChange> saved;
    for (std::size_t i = 0; i < schema.catalog.options.size(); ++i) {
        const schema::ValueSchema &node = schema.catalog.options[i].value;
        const std::optional<json::Value> &value = node.kind == schema::ValueSchema::Kind::Scalar
                                                      ? node.scalar.defaultValue
                                                      : node.defaultValue;
        if (value.has_value() && schema.bindings[i].global.has_value()) {
            saved.push_back({
                .option = i,
                .monitor = {},
                .value = std::make_shared<const json::Value>(value->clone()),
            });
        }
    }

    std::vector<core::FileTree> files;
    for (const schema::Location &location : locations.all()) {
        // Locations with the same path root are in one file.
        const bool isNew =
            std::ranges::find(files, location.pathRoot, &core::FileTree::pathRoot) == files.end();
        if (location.scope == schema::Scope::Global && isNew) {
            auto file =
                core::changeValues(schema, locations, location.pathRoot,
                                   json::Value::fromMembers({}).value_or(json::Value()), {}, saved);
            files.push_back({
                .pathRoot = location.pathRoot,
                .monitor = {},
                .tree = std::move(std::get<json::Value>(file)),
            });
        }
    }
    return files;
}

// The options that would lose the value the user saved for `older` when the target is updated to
// `newer`, the next of `schemas`: it is not valid there, and no migration makes it so (contract
// §11.3). Their defaults stand for the saved values. By id, one per line.
std::string lostInUpdate(std::span<const schema::SchemaFile> schemas,
                         const schema::Locations &locations, const schema::SchemaFile &older,
                         const schema::SchemaFile &newer)
{
    std::vector<core::FileTree> files = filesOf(older, locations);
    const schema::Version version = newer.catalog.versions.min();
    // A migration can make another one possible, so this goes on until none is left. The app would
    // offer the user two that lead into each other forever.
    constexpr int kMostRounds = 20;
    for (int round = 0;; ++round) {
        std::vector<core::ChosenMigration> all(
            core::findMigrations(schemas, locations, version, files).size());
        if (all.empty()) {
            break;
        }
        if (round == kMostRounds) {
            return "the migrations never end";
        }
        for (std::size_t i = 0; i < all.size(); ++i) {
            all[i].found = i;
        }
        auto changed = core::applyMigrations(schemas, locations, version, files, all);
        for (core::FileTree &file : std::get<std::vector<core::FileTree>>(changed)) {
            *std::ranges::find(files, file.pathRoot, &core::FileTree::pathRoot) = std::move(file);
        }
    }

    std::string lost;
    for (const core::FileTree &file : files) {
        for (const schema::SavedValue &value :
             core::readValues(newer, locations, file.pathRoot, file.tree, {}).values) {
            const schema::Option &option = newer.catalog.options[value.option];
            if (!schema::validateValue(option.value, value.value).empty()) {
                lost += option.id + '\n';
            }
        }
    }
    return lost;
}

// "/a/2: WrongType", one per line: the issues as text, so a failure shows what differs.
std::string line(std::span<const ValuePathStep> path, std::string_view code)
{
    std::string text;
    for (const ValuePathStep &step : path) {
        const auto *key = std::get_if<std::string>(&step);
        text += '/' + (key != nullptr ? *key : std::to_string(std::get<std::size_t>(step)));
    }
    return text + ": " + std::string(code) + '\n';
}

// A string as JSON text.
std::string jsonString(std::string_view text)
{
    const QJsonArray array{QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()))};
    const QByteArray json = QJsonDocument(array).toJson(QJsonDocument::Compact);
    return json.sliced(1, json.size() - 2).toStdString(); // without the [ ]
}

// The JSON pointer of the member or item `step` of what `pointer` leads to.
std::string childPointer(std::string pointer, std::string_view step)
{
    pointer += '/';
    pointer += step;
    return pointer;
}

// Writes a document back as JSON text with the changes of a case (documents.json): what it sets and
// what it removes, both by JSON pointer.
class Changed
{
  public:
    explicit Changed(const json::Value &testCase)
        : m_set(testCase.find("set")), m_remove(testCase.find("remove"))
    {
    }

    // NOLINTNEXTLINE(misc-no-recursion)
    [[nodiscard]] std::string write(const json::Value &value, const std::string &pointer) const
    {
        switch (value.kind()) {
        case json::Kind::Null:
            return "null";
        case json::Kind::Boolean:
            return value.boolean() ? "true" : "false";
        case json::Kind::Integer:
            return std::to_string(value.integer().value_or(0));
        case json::Kind::Number:
            return QByteArray::number(value.number(), 'g', QLocale::FloatingPointShortest)
                .toStdString();
        case json::Kind::String:
            return jsonString(value.string());
        case json::Kind::Array:
            return '[' + writeItems(value, pointer) + ']';
        case json::Kind::Object:
            return '{' + writeMembers(value, pointer) + '}';
        }
        return {};
    }

  private:
    // NOLINTNEXTLINE(misc-no-recursion)
    [[nodiscard]] std::string writeItems(const json::Value &array, const std::string &pointer) const
    {
        std::string text;
        for (std::size_t i = 0; i < array.items().size(); ++i) {
            const std::string at = childPointer(pointer, std::to_string(i));
            const json::Value *other = setAt(at);
            text += i > 0 ? "," : "";
            text += write(other != nullptr ? *other : array.items()[i], at);
        }
        return text;
    }

    // NOLINTNEXTLINE(misc-no-recursion)
    [[nodiscard]] std::string writeMembers(const json::Value &object,
                                           const std::string &pointer) const
    {
        std::string text;
        for (const auto &[key, value] : membersAt(object, pointer)) {
            text += text.empty() ? "" : ",";
            text += jsonString(key);
            text += ':';
            text += write(*value, childPointer(pointer, key));
        }
        return text;
    }

    // The object's members with the case's changes: the ones it sets, then the ones it adds.
    [[nodiscard]] std::vector<std::pair<std::string, const json::Value *>>
    membersAt(const json::Value &object, const std::string &pointer) const
    {
        std::vector<std::pair<std::string, const json::Value *>> members;
        for (const auto &[key, value] : object.members()) {
            const std::string at = childPointer(pointer, key);
            if (!isRemoved(at)) {
                const json::Value *other = setAt(at);
                members.emplace_back(key, other != nullptr ? other : &value);
            }
        }
        if (m_set != nullptr) {
            for (const auto &[at, value] : m_set->members()) {
                const std::size_t slash = at.rfind('/');
                const std::string key = at.substr(slash + 1);
                if (at.substr(0, slash) == pointer && object.find(key) == nullptr) {
                    members.emplace_back(key, &value);
                }
            }
        }
        return members;
    }

    [[nodiscard]] const json::Value *setAt(std::string_view pointer) const
    {
        return m_set != nullptr ? m_set->find(pointer) : nullptr;
    }

    [[nodiscard]] bool isRemoved(std::string_view pointer) const
    {
        if (m_remove != nullptr) {
            for (const json::Value &removed : m_remove->items()) {
                if (removed.string() == pointer) {
                    return true;
                }
            }
        }
        return false;
    }

    const json::Value *m_set;
    const json::Value *m_remove;
};

schema::FileFormat formatOf(std::string_view name)
{
    if (name == "lua") {
        return schema::FileFormat::Lua;
    }
    return name == "toml" ? schema::FileFormat::Toml : schema::FileFormat::Json;
}

// Text that is neither of the two is a mistake in the list, and makeLocations() cannot see it.
std::optional<schema::MonitorsIn> monitorsInOf(const json::Value &location)
{
    const std::string_view name = textOf(location, "monitorsIn");
    if (name == "files") {
        return schema::MonitorsIn::Files;
    }
    if (name == "keys") {
        return schema::MonitorsIn::Keys;
    }
    return std::nullopt;
}

// The locations of a target in one of the lists the checker uses.
std::optional<schema::Locations> readLocations(const std::filesystem::path &path,
                                               std::string_view name)
{
    const json::Value file = readData(path);
    const json::Value *targets = file.find("targets");
    const json::Value *target = targets != nullptr ? targets->find(name) : nullptr;
    if (target == nullptr) {
        return std::nullopt;
    }
    std::vector<schema::Location> locations;
    for (const auto &[id, fields] : target->members()) {
        const bool monitor = textOf(fields, "scope") == "monitor";
        locations.push_back({
            .id = id,
            .format = formatOf(textOf(fields, "format")),
            .scope = monitor ? schema::Scope::Monitor : schema::Scope::Global,
            .pathRoot = std::string(textOf(fields, "pathRoot")),
            .monitorsIn = monitorsInOf(fields),
            .joins = fields.find("joins") != nullptr,
        });
    }
    return schema::makeLocations(std::move(locations));
}

// The names of the folders in `root`.
std::vector<std::string> foldersIn(const std::filesystem::path &root)
{
    std::vector<std::string> names;
    for (const auto &entry : std::filesystem::directory_iterator(root)) {
        if (entry.is_directory()) {
            names.push_back(entry.path().filename().string());
        }
    }
    return names;
}

class TestSchemaConformance : public QObject
{
    Q_OBJECT

    json::Value m_json = readCases("json.json");
    json::Value m_nodes = readCases("nodes.json");
    json::Value m_values = readCases("values.json");
    json::Value m_documents = readCases("documents.json");
    json::Value m_targets = readCases("targets.json");
    json::Value m_translations = readCases("translations.json");

    // One row per case, with its index: a json::Value cannot be copied into a test column.
    static void addRows(const json::Value &file)
    {
        QTest::addColumn<qsizetype>("index");
        const json::Value *cases = file.find("cases");
        QVERIFY2(cases != nullptr, "the case file is missing or not valid");
        const auto all = cases->items();
        QVERIFY(!all.empty());
        for (std::size_t i = 0; i < all.size(); ++i) {
            QTest::newRow(std::string(textOf(all[i], "name")).c_str()) << static_cast<qsizetype>(i);
        }
    }

    static const json::Value &currentCase(const json::Value &file)
    {
        QFETCH(const qsizetype, index);
        return file.find("cases")->items()[static_cast<std::size_t>(index)];
    }

    // The app can load every translation of `target` it ships.
    static void checkTranslations(const std::filesystem::path &root, const std::string &target)
    {
        const std::filesystem::path folder = root / target / "i18n";
        if (!std::filesystem::is_directory(folder)) {
            return;
        }
        for (const auto &entry : std::filesystem::directory_iterator(folder)) {
            const std::string locale = entry.path().stem().string();
            const auto loaded = schema::loadTranslation(root, target, locale);
            const auto *translation = std::get_if<schema::Translation>(&loaded);
            QVERIFY2(translation != nullptr && translation->locale == locale, entry.path().c_str());
        }
    }

  private slots:
    void jsonText_data() { addRows(m_json); }
    void jsonText()
    {
        const json::Value &testCase = currentCase(m_json);
        const auto parsed = json::parse(textOf(testCase, "text"), json::schemaFileLimits);
        QCOMPARE(std::holds_alternative<json::Value>(parsed), flagOf(testCase, "valid"));
    }

    void valueNode_data() { addRows(m_nodes); }
    void valueNode()
    {
        const json::Value &testCase = currentCase(m_nodes);
        QVERIFY(testCase.find("node") != nullptr);
        const std::optional<schema::ValueSchema> node = readNode(testCase);
        QCOMPARE(node.has_value(), flagOf(testCase, "valid"));
        QVERIFY(!node || defaultIsValid(*node));
    }

    void value_data() { addRows(m_values); }
    void value()
    {
        const json::Value &testCase = currentCase(m_values);
        const std::optional<schema::ValueSchema> node = readNode(testCase);
        if (!node) {
            QFAIL("the case's node is not valid");
        }
        std::string found;
        for (const Issue &issue : schema::validateValue(*node, *testCase.find("value"))) {
            QVERIFY(issue.optionId.empty());
            found += line(issue.path, issueCodeName(issue.code));
        }
        std::string expected;
        for (const json::Value &issue : testCase.find("issues")->items()) {
            std::vector<ValuePathStep> path;
            for (const json::Value &step : issue.find("path")->items()) {
                if (const auto index = step.integer()) {
                    path.emplace_back(static_cast<std::size_t>(*index));
                } else {
                    path.emplace_back(std::string(step.string()));
                }
            }
            expected += line(path, textOf(issue, "code"));
        }
        QCOMPARE(found, expected);
    }

    void document_data() { addRows(m_documents); }
    void document()
    {
        const json::Value &testCase = currentCase(m_documents);
        const std::string text = Changed(testCase).write(*m_documents.find("base"), "");
        const std::optional<schema::Locations> locations =
            readLocations(testSchemas() / "locations.json", "example_shell");
        if (!locations) {
            QFAIL("locations.json is missing or not valid");
        }
        const auto read = schema::parseSchemaFile(text, "example_shell", *locations);
        std::string found = "none";
        std::string expected = "none";
        if (!flagOf(testCase, "valid")) {
            expected = textOf(testCase, "where");
        }
        if (const auto *failure = std::get_if<schema::FileError>(&read)) {
            const auto *error = std::get_if<schema::DocumentError>(failure);
            QVERIFY2(error != nullptr, "the document is not JSON");
            found = error->where;
            if (error->code == schema::SchemaErrorCode::BadDefault) {
                // The core reports the default as a whole, not the part of it at fault.
                expected.resize(expected.find("/default") + std::string_view("/default").size());
            }
        }
        QCOMPARE(found, expected);
    }

    // The files of one target together. What the checker warns about, the core accepts.
    void target_data() { addRows(m_targets); }
    void target()
    {
        const json::Value &testCase = currentCase(m_targets);
        const std::optional<schema::Locations> locations =
            readLocations(testSchemas() / "locations.json", "example_shell");
        if (!locations) {
            QFAIL("locations.json is missing or not valid");
        }
        const QTemporaryDir root;
        QVERIFY(root.isValid() && QDir(root.path()).mkdir(QStringLiteral("example_shell")));
        const auto files = testCase.find("files")->members();
        for (const auto &[name, changes] : files) {
            const std::string text = Changed(changes).write(*m_documents.find("base"), "");
            QFile file(root.filePath(u"example_shell/" + QString::fromStdString(name)));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(QByteArray::fromStdString(text)), static_cast<qint64>(text.size()));
        }
        const auto loaded = schema::loadSchemas(QFile::encodeName(root.path()).toStdString(),
                                                "example_shell", *locations);
        std::string found = "none";
        if (const auto *failure = std::get_if<schema::LoadError>(&loaded)) {
            const auto *error = std::get_if<schema::DocumentError>(&failure->error);
            QVERIFY2(error != nullptr, "a file is not JSON");
            found = failure->file + ": " + error->where;
        } else {
            QCOMPARE(std::get<std::vector<schema::SchemaFile>>(loaded).size(), files.size());
        }
        std::string expected = "none";
        if (!flagOf(testCase, "valid")) {
            expected = std::string(textOf(testCase, "file")) + ": ";
            expected += textOf(testCase, "where");
        }
        QCOMPARE(found, expected);
    }

    void translation_data() { addRows(m_translations); }
    void translation()
    {
        const json::Value &testCase = currentCase(m_translations);
        const std::string text = Changed(testCase).write(*m_translations.find("base"), "");
        const auto read = schema::parseTranslationFile(text, "pt_BR");
        std::string found = "none";
        if (const auto *failure = std::get_if<schema::FileError>(&read)) {
            const auto *error = std::get_if<schema::DocumentError>(failure);
            QVERIFY2(error != nullptr, "the document is not JSON");
            found = error->where;
        }
        const bool valid = flagOf(testCase, "valid");
        QCOMPARE(found, valid ? "none" : std::string(textOf(testCase, "where")));
    }

    void example()
    {
        const std::optional<schema::Locations> locations =
            readLocations(testSchemas() / "locations.json", "example_shell");
        if (!locations) {
            QFAIL("locations.json is missing or not valid");
        }
        const auto loaded = schema::loadSchemas(testSchemas(), "example_shell", *locations);
        const auto *files = std::get_if<std::vector<schema::SchemaFile>>(&loaded);
        QVERIFY(files != nullptr);
        QCOMPARE(files->size(), std::size_t{1});
        const schema::SchemaFile &file = files->front();
        QCOMPARE(file.catalog.target, "example_shell");
        QVERIFY(!file.catalog.options.empty());
        QCOMPARE(file.bindings.size(), file.catalog.options.size());
        QVERIFY(!file.migrations.empty());
        checkTranslations(testSchemas(), "example_shell");
    }

    // The option that an update moves to Advanced would seem to be gone from the app.
    void anOptionIsEssentialInEveryVersionOrInNone()
    {
        const std::filesystem::path source = HYPRCONFIG_SOURCE_DIR;
        const std::optional<schema::Locations> locations =
            readLocations(source / "tools" / "schema-locations.json", "hyprland");
        if (!locations) {
            QFAIL("the locations of Hyprland are missing");
        }
        const auto loaded = schema::loadSchemas(source / "schemas", "hyprland", *locations);
        const auto *files = std::get_if<std::vector<schema::SchemaFile>>(&loaded);
        QVERIFY(files != nullptr);
        QVERIFY(files->size() >= 2);
        const schema::Catalog &first = files->front().catalog;
        int essentials = 0;
        for (const schema::SchemaFile &file : *files) {
            for (const schema::Option &option : file.catalog.options) {
                const schema::Option *before = first.find(option.id);
                QVERIFY2(before == nullptr || before->advanced == option.advanced,
                         option.id.c_str());
                essentials += option.advanced ? 0 : 1;
            }
        }
        QVERIFY(essentials > 0);
    }

    // The app can load every schema it ships. The locations are the list the checker uses, until
    // each module defines its own.
    void shippedSchemas()
    {
        const std::filesystem::path source = HYPRCONFIG_SOURCE_DIR;
        const std::filesystem::path root = source / "schemas";
        for (const std::string &target : foldersIn(root)) {
            const std::optional<schema::Locations> locations =
                readLocations(source / "tools" / "schema-locations.json", target);
            if (!locations) {
                QFAIL(target.c_str());
            }
            const auto loaded = schema::loadSchemas(root, target, *locations);
            if (const auto *failure = std::get_if<schema::LoadError>(&loaded)) {
                const auto *error = std::get_if<schema::DocumentError>(&failure->error);
                const std::string at = target + '/' + failure->file + ": " +
                                       (error != nullptr ? error->where : "cannot be read");
                QFAIL(at.c_str());
            }
            QVERIFY(!std::get<std::vector<schema::SchemaFile>>(loaded).empty());
            checkTranslations(root, target);
        }
    }

    // A new version of a target can store an option in another form. Without a migration, the app
    // would leave the value out of the next file it writes.
    void anUpdateLosesNoValue()
    {
        const std::filesystem::path source = HYPRCONFIG_SOURCE_DIR;
        const std::filesystem::path root = source / "schemas";
        std::size_t updates = 0;
        for (const std::string &target : foldersIn(root)) {
            const std::optional<schema::Locations> locations =
                readLocations(source / "tools" / "schema-locations.json", target);
            if (!locations) {
                QFAIL(target.c_str());
            }
            const auto loaded = schema::loadSchemas(root, target, *locations);
            const auto *files = std::get_if<std::vector<schema::SchemaFile>>(&loaded);
            QVERIFY(files != nullptr);
            for (std::size_t i = 1; i < files->size(); ++i, ++updates) {
                const std::string lost =
                    lostInUpdate(*files, *locations, (*files)[i - 1], (*files)[i]);
                QVERIFY2(lost.empty(), lost.c_str());
            }
        }
        QVERIFY(updates > 0);
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestSchemaConformance)
#include "tst_schemaconformance.moc"

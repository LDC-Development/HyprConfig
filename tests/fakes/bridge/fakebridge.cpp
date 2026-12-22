#include "fakebridge.h"

#include "core/json.h"
#include "core/valueschema.h"

#include <algorithm>
#include <QFile>
#include <QJSEngine>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantMap>
#include <ranges>
#include <string>
#include <utility>
#include <variant>

namespace hyprconfig::testing {

namespace {

namespace json = core::json;
namespace schema = core::schema;

QString toQString(std::string_view text)
{
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

bool isNumber(const QVariant &value)
{
    const auto type = value.typeId();
    return type == QMetaType::Double || type == QMetaType::Int || type == QMetaType::LongLong ||
           type == QMetaType::UInt || type == QMetaType::ULongLong || type == QMetaType::Float;
}

// Equality as in schema contract §5.2, for the scalar values x-when compares.
bool sameValue(const QVariant &a, const QVariant &b)
{
    if (isNumber(a) && isNumber(b)) {
        return a.toDouble() == b.toDouble();
    }
    if (a.typeId() != b.typeId()) {
        return false;
    }
    return a == b;
}

std::optional<json::Value> parseJson(const QByteArray &text)
{
    auto parsed = json::parse(std::string_view(text.constData(), static_cast<size_t>(text.size())),
                              json::schemaFileLimits);
    if (auto *value = std::get_if<json::Value>(&parsed)) {
        return std::move(*value);
    }
    return std::nullopt;
}

QStringList stringList(const json::Value *value)
{
    QStringList list;
    if (value != nullptr) {
        for (const auto &item : value->items()) {
            list.append(toQString(item.string()));
        }
    }
    return list;
}

bool flag(const json::Value &node, std::string_view key)
{
    const json::Value *value = node.find(key);
    return value != nullptr && value->boolean();
}

} // namespace

// ---- FakeTarget -----------------------------------------------------------------------------

FakeTarget::FakeTarget(FakeBridge *bridge) : m_bridge(bridge)
{
    QJSEngine::setObjectOwnership(this, QJSEngine::CppOwnership);
}

bool FakeTarget::hasUnsavedChanges() const
{
    return m_bridge->anyModified();
}

FakeOption *FakeTarget::option(const QString &id) const
{
    return m_bridge->find(id);
}

void FakeTarget::setBusy(bool busy)
{
    if (busy != m_busy) {
        m_busy = busy;
        emit busyChanged();
        notifyValuesChanged();
    }
}

void FakeTarget::setStatus(Status status)
{
    if (status != m_status) {
        m_status = status;
        emit statusChanged();
        notifyValuesChanged();
    }
}

void FakeTarget::notifyValuesChanged()
{
    emit valuesChanged();
}

// ---- FakeOption -----------------------------------------------------------------------------

FakeOption::FakeOption(Spec spec, FakeTarget *target)
    : m_id(std::move(spec.id)), m_schema(std::move(spec.schema)), m_scopes(std::move(spec.scopes)),
      m_keywords(std::move(spec.keywords)), m_applyMode(spec.applyMode), m_advanced(spec.advanced),
      m_sensitive(spec.sensitive), m_defaultFromTarget(spec.defaultFromTarget),
      m_deprecationMessage(std::move(spec.deprecationMessage)), m_when(std::move(spec.when)),
      m_saved(std::move(spec.saved)), m_current(m_saved), m_target(target)
{
    QJSEngine::setObjectOwnership(this, QJSEngine::CppOwnership);
    connect(m_target, &FakeTarget::valuesChanged, this, &FakeOption::stateChanged);
}

FakeOption::~FakeOption() = default;

bool FakeOption::inScope() const
{
    // The fake has only the global scope.
    return m_scopes.contains(QStringLiteral("global"));
}

QVariant FakeOption::effectiveValue() const
{
    if (isSet()) {
        return m_current;
    }
    if (m_defaultFromTarget) {
        return {};
    }
    return m_schema->defaultValue();
}

FakeOption::Source FakeOption::effectiveSource() const
{
    if (isSet()) {
        return FromScope;
    }
    return m_defaultFromTarget ? FromTarget : FromDefault;
}

bool FakeOption::isModified() const
{
    if (m_current.isValid() != m_saved.isValid()) {
        return true;
    }
    return m_current.isValid() && m_current != m_saved;
}

QStringList FakeOption::modifiedScopes() const
{
    return isModified() ? QStringList{QString()} : QStringList{};
}

FakeOption::LockReason FakeOption::lockReason() const
{
    if (m_target->status() != FakeTarget::Ready) {
        return TargetNotReady;
    }
    if (!inScope()) {
        return NotInScope;
    }
    if (executes()) {
        return Command;
    }
    if (readOnly()) {
        return ReadOnly;
    }
    return NotLocked;
}

bool FakeOption::resettable() const
{
    return isSet() && editable() && !m_schema->containsExecutes();
}

bool FakeOption::disabled() const
{
    return m_when && !conditionHolds(*m_when);
}

QList<FakeOption *> FakeOption::disabledBy() const
{
    QList<FakeOption *> options;
    if (!m_when) {
        return options;
    }
    QStringList ids;
    collectRefs(*m_when, ids);
    for (const auto &id : ids) {
        if (auto *other = m_target->option(id); other != nullptr && !options.contains(other)) {
            options.append(other);
        }
    }
    return options;
}

QVariantList FakeOption::problems() const
{
    QVariantList list;
    if (isSet()) {
        if (const auto code = m_schema->check(m_current)) {
            BridgeIssue issue;
            issue.code = *code;
            issue.message = issueMessage(*code);
            issue.optionId = m_id;
            list.append(QVariant::fromValue(issue));
        }
    }
    return list;
}

std::optional<IssueCodes::Code> FakeOption::lockIssue(const FakeValueSchema &node) const
{
    if (m_target->busy()) {
        return IssueCodes::Busy;
    }
    if (m_target->status() != FakeTarget::Ready) {
        return IssueCodes::TargetNotReady;
    }
    if (!inScope()) {
        return IssueCodes::NotInScope;
    }
    if (node.executes()) {
        return IssueCodes::Command;
    }
    if (node.containsExecutes()) {
        return IssueCodes::CommandInside;
    }
    if (node.readOnly()) {
        return IssueCodes::ReadOnly;
    }
    return std::nullopt;
}

EditResult FakeOption::set(const QVariant &value)
{
    if (const auto code = lockIssue(*m_schema)) {
        return EditResult::refused(*code, {}, m_id);
    }
    if (const auto code = m_schema->check(value)) {
        return EditResult::refused(*code, {}, m_id);
    }
    store(value);
    return EditResult::accepted();
}

EditResult FakeOption::setAt(const QVariantList &path, const QVariant &value)
{
    if (path.isEmpty()) {
        return set(value);
    }
    const FakeValueSchema *node = schemaAt(path);
    if (node == nullptr) {
        return EditResult::refused(IssueCodes::BadPath, path, m_id);
    }
    if (const auto code = lockIssue(*node)) {
        return EditResult::refused(*code, path, m_id);
    }
    if (const auto code = node->check(value)) {
        return EditResult::refused(*code, path, m_id);
    }
    // The fake edits the value that is shown: the scope's own one, or the inherited one.
    // Writes the new part into a copy, one level at a time, from the innermost level out.
    QVariantList levels{effectiveValue()};
    for (qsizetype i = 0; i + 1 < path.size(); ++i) {
        levels.append(FakeCore::valueAt(levels.last(), {path.at(i)}));
    }
    QVariant part = value;
    for (qsizetype i = path.size() - 1; i >= 0; --i) {
        const QVariant &parent = levels.at(i);
        const QVariant &step = path.at(i);
        if (step.typeId() == QMetaType::QString) {
            if (parent.typeId() != QMetaType::QVariantMap) {
                return EditResult::refused(IssueCodes::BadPath, path, m_id);
            }
            QVariantMap map = parent.toMap();
            map.insert(step.toString(), part);
            part = map;
        } else {
            QVariantList list = parent.toList();
            const auto index = static_cast<qsizetype>(step.toDouble());
            if (parent.typeId() != QMetaType::QVariantList || index < 0 || index >= list.size()) {
                return EditResult::refused(IssueCodes::BadPath, path, m_id);
            }
            list[index] = part;
            part = list;
        }
    }
    store(part);
    return EditResult::accepted();
}

EditResult FakeOption::reset()
{
    if (const auto code = lockIssue(*m_schema)) {
        return EditResult::refused(*code, {}, m_id);
    }
    store({});
    return EditResult::accepted();
}

EditResult FakeOption::revert()
{
    if (m_target->busy()) {
        return EditResult::refused(IssueCodes::Busy, {}, m_id);
    }
    store(m_saved);
    return EditResult::accepted();
}

FakeValueSchema *FakeOption::schemaAt(const QVariantList &path) const
{
    FakeValueSchema *node = m_schema.get();
    for (const auto &step : path) {
        if (node == nullptr) {
            return nullptr;
        }
        const bool byName = step.typeId() == QMetaType::QString;
        switch (node->kind()) {
        case FakeValueSchema::List:
            node = byName ? nullptr : node->items();
            break;
        case FakeValueSchema::Group:
            node = byName ? node->field(step.toString()) : nullptr;
            break;
        case FakeValueSchema::Map:
            node = byName ? node->entries() : nullptr;
            break;
        case FakeValueSchema::AnyType:
            node = byName ? nullptr : node->items();
            break;
        default:
            return nullptr; // a step past a scalar
        }
    }
    return node;
}

void FakeOption::store(QVariant value)
{
    m_current = std::move(value);
    m_target->notifyValuesChanged();
}

// NOLINTNEXTLINE(misc-no-recursion): x-when is at most 3 levels deep (schema contract §8)
bool FakeOption::conditionHolds(const json::Value &condition) const
{
    // Plain loops: with std::ranges::all_of the lambda would join the recursion as well.
    if (const json::Value *all = condition.find("all")) {
        // NOLINTNEXTLINE(readability-use-anyofallof)
        for (const auto &item : all->items()) {
            if (!conditionHolds(item)) {
                return false;
            }
        }
        return true;
    }
    if (const json::Value *any = condition.find("any")) {
        // NOLINTNEXTLINE(readability-use-anyofallof)
        for (const auto &item : any->items()) {
            if (conditionHolds(item)) {
                return true;
            }
        }
        return false;
    }
    const json::Value *optionId = condition.find("option");
    const FakeOption *other =
        optionId != nullptr ? m_target->option(toQString(optionId->string())) : nullptr;
    if (other == nullptr) {
        return true;
    }
    const QVariant actual = other->effectiveValue();
    if (const json::Value *equals = condition.find("equals")) {
        return sameValue(actual, fromJson(*equals));
    }
    if (const json::Value *notEquals = condition.find("notEquals")) {
        return !sameValue(actual, fromJson(*notEquals));
    }
    if (const json::Value *in = condition.find("in")) {
        return std::ranges::any_of(in->items(), [&actual](const json::Value &v) {
            return sameValue(actual, fromJson(v));
        });
    }
    return true;
}

// NOLINTNEXTLINE(misc-no-recursion): x-when is at most 3 levels deep (schema contract §8)
void FakeOption::collectRefs(const json::Value &condition, QStringList &ids) const
{
    for (const char *key : {"all", "any"}) {
        if (const json::Value *list = condition.find(key)) {
            for (const auto &item : list->items()) {
                collectRefs(item, ids);
            }
        }
    }
    if (const json::Value *optionId = condition.find("option")) {
        ids.append(toQString(optionId->string()));
    }
}

// ---- FakeCore -------------------------------------------------------------------------------

QVariant FakeCore::valueAt(const QVariant &value, const QVariantList &path)
{
    QVariant current = value;
    for (const auto &step : path) {
        if (step.typeId() == QMetaType::QString) {
            if (current.typeId() != QMetaType::QVariantMap) {
                return {};
            }
            const QVariantMap map = current.toMap();
            if (!map.contains(step.toString())) {
                return {};
            }
            current = map.value(step.toString());
        } else {
            if (current.typeId() != QMetaType::QVariantList) {
                return {};
            }
            const QVariantList list = current.toList();
            const auto index = static_cast<qsizetype>(step.toDouble());
            if (index < 0 || index >= list.size()) {
                return {};
            }
            current = list.at(index);
        }
    }
    return current;
}

QColor FakeCore::toColor(const QString &value)
{
    // HyprConfig colors are #RRGGBBAA (schema contract §9.3); QColor reads #AARRGGBB.
    if (value.size() != 9 || !value.startsWith(QLatin1Char('#'))) {
        return {};
    }
    return QColor::fromString(QLatin1Char('#') + value.mid(7, 2) + value.mid(1, 6));
}

QString FakeCore::fromColor(const QColor &color, bool alpha)
{
    const QString rgb = color.name(QColor::HexRgb).mid(1).toUpper();
    const int a = alpha ? color.alpha() : 255;
    return QStringLiteral("#%1%2").arg(rgb).arg(a, 2, 16, QLatin1Char('0')).toUpper();
}

// ---- FakeBridge -----------------------------------------------------------------------------

FakeBridge::FakeBridge() : m_target(std::make_unique<FakeTarget>(this)) {}

FakeBridge::~FakeBridge() = default;

FakeOption *FakeBridge::makeOption(const QString &id, const QVariantMap &node,
                                   const QVariant &saved)
{
    const auto parsed = parseJson(QJsonDocument(QJsonObject::fromVariantMap(node)).toJson());
    if (!parsed) {
        return nullptr;
    }
    return build(id, *parsed, schema::Definitions{}, saved);
}

FakeOption *FakeBridge::exampleOption(const QString &id, const QVariant &saved)
{
    QFile file(QStringLiteral(HYPRCONFIG_TEST_DATA_DIR "/schemas/example_shell/1.0.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return nullptr;
    }
    const auto document = parseJson(file.readAll());
    if (!document) {
        return nullptr;
    }
    schema::Definitions definitions;
    if (const json::Value *defs = document->find("$defs")) {
        auto read = schema::parseDefinitions(*defs);
        if (auto *ok = std::get_if<schema::Definitions>(&read)) {
            definitions = std::move(*ok);
        } else {
            return nullptr;
        }
    }
    const json::Value *options = document->find("options");
    const json::Value *node = options != nullptr ? options->find(id.toStdString()) : nullptr;
    if (node == nullptr) {
        return nullptr;
    }
    return build(id, *node, definitions, saved);
}

FakeOption *FakeBridge::build(const QString &id, const json::Value &node,
                              const schema::Definitions &definitions, const QVariant &saved)
{
    auto read =
        schema::parseValueSchema(node, schema::NodeContext{.optionRoot = true}, definitions);
    const auto *coreNode = std::get_if<schema::ValueSchema>(&read);
    if (coreNode == nullptr) {
        return nullptr;
    }
    FakeOption::Spec spec;
    spec.id = id;
    spec.schema = std::make_unique<FakeValueSchema>(*coreNode, QString(), false, false, false);
    if (const json::Value *scopes = node.find("x-scopes")) {
        spec.scopes = stringList(scopes);
    }
    spec.keywords = stringList(node.find("x-keywords"));
    if (const json::Value *apply = node.find("x-apply")) {
        const auto mode = apply->string();
        if (mode == "restart") {
            spec.applyMode = FakeOption::Restart;
        } else if (mode == "reload") {
            spec.applyMode = FakeOption::Reload;
        }
    }
    spec.advanced = flag(node, "x-advanced");
    spec.sensitive = flag(node, "x-sensitive");
    spec.defaultFromTarget = flag(node, "x-defaultFromTarget");
    if (const json::Value *deprecation = node.find("x-deprecation")) {
        if (const json::Value *message = deprecation->find("message")) {
            spec.deprecationMessage = toQString(message->string());
        }
    }
    if (const json::Value *when = node.find("x-when")) {
        spec.when = when->clone();
    }
    spec.saved = saved;
    m_options.push_back(std::make_unique<FakeOption>(std::move(spec), m_target.get()));
    return m_options.back().get();
}

void FakeBridge::setBusy(bool busy)
{
    m_target->setBusy(busy);
}

FakeOption *FakeBridge::find(const QString &id) const
{
    // The newest option with that id, so a test can build the same id again.
    for (const auto &option : std::views::reverse(m_options)) {
        if (option->id() == id) {
            return option.get();
        }
    }
    return nullptr;
}

bool FakeBridge::anyModified() const
{
    return std::ranges::any_of(m_options, [](const auto &option) { return option->isModified(); });
}

} // namespace hyprconfig::testing

#include "core/targetfile.h"

#include "core/scalarcheck.h"
#include "core/storedcolor.h"

#include <algorithm>
#include <set>
#include <span>
#include <system_error>
#include <utility>

namespace hyprconfig::core {

namespace {

namespace fs = std::filesystem;
using schema::Binding;
using schema::Place;
using Path = std::span<const std::string>;

json::Value emptyObject()
{
    return json::Value::fromMembers({}).value_or(json::Value());
}

// The value at `path`, or null. Something other than an object on the way holds nothing.
const json::Value *valueAt(const json::Value &tree, Path path)
{
    const json::Value *value = &tree;
    for (const std::string &key : path) {
        value = value->find(key);
        if (value == nullptr) {
            return nullptr;
        }
    }
    return value;
}

class Reader
{
  public:
    Reader(const schema::SchemaFile &schema, const schema::Locations &locations,
           std::string_view pathRoot, const json::Value &tree, std::string_view monitor)
        : m_schema(schema), m_locations(locations), m_pathRoot(pathRoot), m_tree(tree),
          m_monitor(monitor)
    {
    }

    FileValues read()
    {
        for (std::size_t option = 0; option < m_schema.bindings.size(); ++option) {
            const Binding &binding = m_schema.bindings[option];
            if (binding.global.has_value() && isHere(*binding.global)) {
                add(option, {}, valueAt(m_tree, binding.global->path));
            }
            if (binding.monitor.has_value() && isHere(*binding.monitor)) {
                readMonitors(option, *binding.monitor);
            }
        }
        m_result.unsupportedMonitors.assign(m_unsupported.begin(), m_unsupported.end());
        return std::move(m_result);
    }

  private:
    [[nodiscard]] bool isHere(const Place &place) const
    {
        return m_locations.all()[place.location].pathRoot == m_pathRoot;
    }

    void readMonitors(std::size_t option, const Place &place)
    {
        if (!place.monitorAt.has_value()) {
            add(option, m_monitor, valueAt(m_tree, place.path));
            return;
        }
        const Path path = place.path;
        const json::Value *monitors = valueAt(m_tree, path.first(*place.monitorAt));
        if (monitors == nullptr) {
            return;
        }
        for (const json::Member &member : monitors->members()) {
            if (schema::isMonitorName(member.key)) {
                add(option, member.key, valueAt(member.value, path.subspan(*place.monitorAt + 1)));
            } else {
                m_unsupported.insert(member.key);
            }
        }
    }

    void add(std::size_t option, std::string_view monitor, const json::Value *stored)
    {
        if (stored != nullptr) {
            m_result.values.push_back({
                .option = option,
                .monitor = std::string(monitor),
                .value = schema::readColors(m_schema.catalog.options[option].value, *stored,
                                            m_schema.bindings[option].colors),
            });
        }
    }

    const schema::SchemaFile &m_schema;
    const schema::Locations &m_locations;
    std::string_view m_pathRoot;
    const json::Value &m_tree;
    std::string_view m_monitor;
    std::set<std::string> m_unsupported;
    FileValues m_result;
};

} // namespace

std::variant<TargetFile, IssueCode> readTargetFile(const fs::path &path)
{
    auto read = json::readFile(path, configFileLimits.maxBytes);
    if (const auto *error = std::get_if<json::ReadError>(&read)) {
        switch (error->code) {
        case json::ReadErrorCode::NotFound:
            return TargetFile{.bytes = std::nullopt, .tree = emptyObject()};
        case json::ReadErrorCode::TooLarge:
            return IssueCode::FileTooLarge;
        case json::ReadErrorCode::NotRegularFile:
        case json::ReadErrorCode::ReadFailed:
            break;
        }
        return IssueCode::ReadFailed;
    }
    auto &bytes = std::get<std::string>(read);
    auto parsed = json::parse(bytes, configFileLimits);
    auto *tree = std::get_if<json::Value>(&parsed);
    if (tree == nullptr || tree->kind() != json::Kind::Object) {
        return IssueCode::ParseFailed;
    }
    return TargetFile{.bytes = std::move(bytes), .tree = std::move(*tree)};
}

std::variant<MonitorFiles, IssueCode> findMonitorFiles(const fs::path &folder,
                                                       std::string_view fileName)
{
    MonitorFiles result;
    std::error_code error;
    fs::directory_iterator entry(folder, error);
    if (error == std::errc::no_such_file_or_directory) {
        return result;
    }
    for (; !error && entry != fs::directory_iterator(); entry.increment(error)) {
        // One that cannot be looked at counts, so that reading it says what is wrong.
        std::error_code unknown;
        if (!fs::exists(entry->path() / fileName, unknown) && !unknown) {
            continue;
        }
        std::error_code notFolder;
        if (!fs::is_directory(entry->path(), notFolder)) {
            continue;
        }
        std::string name = entry->path().filename().string();
        auto &names = schema::isMonitorName(name) ? result.monitors : result.unsupported;
        names.push_back(std::move(name));
    }
    if (error) {
        return IssueCode::ReadFailed;
    }
    std::ranges::sort(result.monitors);
    std::ranges::sort(result.unsupported);
    return result;
}

FileValues readValues(const schema::SchemaFile &schema, const schema::Locations &locations,
                      std::string_view pathRoot, const json::Value &tree, std::string_view monitor)
{
    return Reader(schema, locations, pathRoot, tree, monitor).read();
}

} // namespace hyprconfig::core

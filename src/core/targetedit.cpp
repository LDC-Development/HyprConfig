#include "core/targetedit.h"

#include "core/scalarcheck.h"
#include "core/storedcolor.h"
#include "core/valuecheck.h"
#include "core/valueedit.h"

#include <functional>
#include <map>
#include <optional>
#include <utility>

namespace hyprconfig::core {

namespace {

using schema::Binding;
using schema::Place;

// The keys that change, as a tree: no path of a schema goes through another (§9.2), so a node is
// either one change or on the way to some.
struct Node
{
    std::map<std::string, Node, std::less<>> children;
    // The value to write. Without one, on a node without children, the key is removed.
    std::optional<json::Value> value;
};

json::Value objectOf(std::vector<json::Member> members)
{
    // The keys come from an object and from Node::children that are not in it, so none repeats.
    return json::Value::fromMembers(std::move(members)).value_or(json::Value());
}

// What is at `node` after the changes, or nothing when the key goes away. `old` is what is there
// now, or null.
// NOLINTNEXTLINE(misc-no-recursion): bounded by kMaxPathSegments.
std::optional<json::Value> rebuilt(Node &node, const json::Value *old)
{
    if (node.children.empty()) {
        return std::move(node.value);
    }
    std::vector<json::Member> members;
    bool removed = false;
    if (old != nullptr) {
        if (old->kind() != json::Kind::Object) {
            return old->clone(); // only resets go through it: there is nothing to remove
        }
        for (const json::Member &member : old->members()) {
            const auto child = node.children.find(member.key);
            auto value = child != node.children.end() ? rebuilt(child->second, &member.value)
                                                      : std::optional(member.value.clone());
            if (child != node.children.end()) {
                node.children.erase(child);
            }
            if (value.has_value()) {
                members.push_back({.key = member.key, .value = std::move(*value)});
            } else {
                removed = true;
            }
        }
    }
    const bool wasThere = old != nullptr && !removed;
    // What the file does not have yet.
    for (auto &[key, child] : node.children) {
        if (auto value = rebuilt(child, nullptr)) {
            members.push_back({.key = key, .value = std::move(*value)});
        }
    }
    if (members.empty() && !wasThere) {
        return std::nullopt;
    }
    return objectOf(std::move(members));
}

class Changer
{
  public:
    Changer(const schema::SchemaFile &schema, const schema::Locations &locations,
            std::string_view pathRoot, const json::Value &tree, std::string_view monitor)
        : m_schema(schema), m_locations(locations), m_pathRoot(pathRoot), m_tree(tree),
          m_monitor(monitor)
    {
    }

    void add(const ValueChange &change)
    {
        const Binding &binding = m_schema.bindings[change.option];
        const std::optional<Place> &place =
            change.monitor.empty() ? binding.global : binding.monitor;
        if (!place.has_value()) {
            refuse(change, IssueCode::NotInScope);
            return;
        }
        if (!change.monitor.empty() && !schema::isMonitorName(change.monitor)) {
            refuse(change, IssueCode::UnsupportedMonitor);
            return;
        }
        // A location with one file for each monitor: this is the file of `m_monitor` only.
        const bool ownFile = !change.monitor.empty() && !place->monitorAt.has_value();
        if (m_locations.all()[place->location].pathRoot != m_pathRoot ||
            (ownFile && change.monitor != m_monitor)) {
            return;
        }
        std::vector<std::string> path = place->path;
        if (place->monitorAt.has_value()) {
            path[*place->monitorAt] = change.monitor;
        }
        put(change, path);
    }

    std::variant<json::Value, std::vector<Issue>> finish()
    {
        if (!m_issues.empty()) {
            return std::move(m_issues);
        }
        if (m_root.children.empty()) {
            return m_tree.clone();
        }
        return rebuilt(m_root, &m_tree).value_or(objectOf({}));
    }

  private:
    void refuse(const ValueChange &change, IssueCode code)
    {
        refuse(change, Issue{.code = code, .path = {}, .optionId = {}});
    }

    void refuse(const ValueChange &change, Issue issue)
    {
        issue.optionId = m_schema.catalog.options[change.option].id;
        m_issues.push_back(std::move(issue));
    }

    void put(const ValueChange &change, std::span<const std::string> path)
    {
        const schema::ValueSchema &shape = m_schema.catalog.options[change.option].value;
        const schema::ColorEncoding colors = m_schema.bindings[change.option].colors;
        const json::Value *stored = &m_tree;
        for (const std::string &key : path) {
            if (stored != nullptr && stored->kind() != json::Kind::Object &&
                change.value != nullptr) {
                refuse(change, IssueCode::BadPath);
                return;
            }
            stored = stored != nullptr ? stored->find(key) : nullptr;
        }
        std::optional<json::Value> before;
        if (stored != nullptr) {
            before = schema::readColors(shape, *stored, colors);
        }
        const json::Value *was = before.has_value() ? &*before : nullptr;
        if (!schema::sameCommands(shape, was, change.value.get())) {
            refuse(change, IssueCode::Command);
            return;
        }
        if (change.value != nullptr) {
            const std::vector<Issue> issues = schema::validateChange(shape, was, *change.value);
            for (const Issue &issue : issues) {
                refuse(change, issue);
            }
            if (!issues.empty()) {
                return;
            }
        }
        Node *node = &m_root;
        for (const std::string &key : path) {
            node = &node->children[key];
        }
        if (change.value != nullptr) {
            node->value = schema::writeColors(shape, *change.value, colors, stored);
        }
    }

    const schema::SchemaFile &m_schema;
    const schema::Locations &m_locations;
    std::string_view m_pathRoot;
    const json::Value &m_tree;
    std::string_view m_monitor;
    Node m_root;
    std::vector<Issue> m_issues;
};

} // namespace

std::variant<json::Value, std::vector<Issue>>
changeValues(const schema::SchemaFile &schema, const schema::Locations &locations,
             std::string_view pathRoot, const json::Value &tree, std::string_view monitor,
             std::span<const ValueChange> changes)
{
    Changer changer(schema, locations, pathRoot, tree, monitor);
    for (const ValueChange &change : changes) {
        changer.add(change);
    }
    return changer.finish();
}

} // namespace hyprconfig::core

#include "core/confirmedversions.h"

#include "core/atomicfile.h"
#include "core/json.h"
#include "core/jsonwriter.h"

#include <cstddef>
#include <format>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace hyprconfig::core::version {

namespace {

// Room for thousands of versions. The file holds {"hyprland": ["0.58.0"]}.
constexpr json::Limits kLimits{.maxBytes = std::size_t{64} * 1024, .maxDepth = 2};

} // namespace

ConfirmedVersions::ConfirmedVersions(std::filesystem::path file) : m_file(std::move(file))
{
    if (!m_file.is_absolute()) {
        return;
    }
    const auto bytes = json::readFile(m_file, kLimits.maxBytes);
    if (!std::holds_alternative<std::string>(bytes)) {
        return;
    }
    const auto read = json::parse(std::get<std::string>(bytes), kLimits);
    if (!std::holds_alternative<json::Value>(read)) {
        return;
    }
    for (const auto &[target, versions] : std::get<json::Value>(read).members()) {
        for (const json::Value &text : versions.items()) {
            if (const auto version = schema::parseVersion(text.string())) {
                m_versions[target].insert(*version);
            }
        }
    }
}

bool ConfirmedVersions::contains(std::string_view target, schema::Version version) const
{
    const auto found = m_versions.find(target);
    return found != m_versions.end() && found->second.contains(version);
}

bool ConfirmedVersions::add(std::string_view target, schema::Version version)
{
    m_versions[std::string(target)].insert(version);

    std::vector<json::Member> members;
    members.reserve(m_versions.size());
    for (const auto &[name, versions] : m_versions) {
        std::vector<json::Value> texts;
        texts.reserve(versions.size());
        for (const auto &[major, minor, patch] : versions) {
            texts.push_back(json::Value::fromString(std::format("{}.{}.{}", major, minor, patch)));
        }
        members.push_back({.key = name, .value = json::Value::fromItems(std::move(texts))});
    }
    const std::optional<json::Value> root = json::Value::fromMembers(std::move(members));
    const std::optional<std::string> bytes = root ? json::write(*root, kLimits) : std::nullopt;
    std::vector<std::filesystem::path> created;
    return bytes && m_file.is_absolute() && createParentFolders(m_file, created) &&
           writeFileAtomically(m_file, *bytes);
}

} // namespace hyprconfig::core::version

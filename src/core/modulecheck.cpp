#include "core/modulecheck.h"

#include "core/scalarcheck.h"
#include "core/schemabindings.h"

#include <algorithm>
#include <string_view>

namespace hyprconfig::core {

namespace fs = std::filesystem;

namespace {

bool isModuleId(std::string_view id)
{
    const auto isLetter = [](char c) { return c >= 'a' && c <= 'z'; };
    return !id.empty() && id.size() <= kMaxModuleIdLength && isLetter(id.front()) &&
           std::ranges::all_of(
               id, [&](char c) { return isLetter(c) || (c >= '0' && c <= '9') || c == '_'; });
}

// A name for one file: with no `/`, and not a step to another folder.
bool isFileName(std::string_view name)
{
    using std::string_view_literals::operator""sv;
    return !name.empty() && name != "." && name != ".." &&
           name.find_first_of("/\0"sv) == std::string_view::npos;
}

bool isPlainPath(const fs::path &path)
{
    // The first part of an absolute path is the `/`.
    return path.is_absolute() && std::all_of(++path.begin(), path.end(), [](const fs::path &part) {
               return isFileName(part.native());
           });
}

// Whether `path` is below `folder`, part by part: `/a/bc` is not below `/a/b`.
bool isInside(const fs::path &path, const fs::path &folder)
{
    const fs::path top =
        folder.has_filename() ? folder : folder.parent_path(); // without a last `/`
    const auto [inTop, inPath] = std::ranges::mismatch(top, path);
    return isPlainPath(top) && inTop == top.end() && inPath != path.end();
}

// Whether the two can be the same file, for some monitor.
bool canMeet(const LocationFile &a, const LocationFile &b)
{
    if (a.fileName.empty() == b.fileName.empty()) {
        return a.path == b.path && a.fileName == b.fileName;
    }
    const LocationFile &each = a.fileName.empty() ? b : a; // one for each monitor
    const fs::path &file = a.fileName.empty() ? a.path : b.path;
    const fs::path folder = file.parent_path();
    return file.filename() == each.fileName && folder.parent_path() == each.path &&
           schema::isMonitorName(folder.filename().native());
}

std::optional<ModuleMistake> mistakeIn(const schema::Location &location, const LocationFile &file,
                                       const fs::path &configFolder)
{
    using enum ModuleMistake;
    if (!isPlainPath(file.path)) {
        return BadPath;
    }
    if (!isInside(file.path, configFolder)) {
        return OutsideConfig;
    }
    const bool isForEach = location.monitorsIn == schema::MonitorsIn::Files;
    if (isForEach ? !isFileName(file.fileName) : !file.fileName.empty()) {
        return BadFileName;
    }
    const bool isOurs = file.owner == FileOwner::HyprConfig;
    const bool isLua = location.format == schema::FileFormat::Lua;
    if (location.format != schema::FileFormat::Json && (!isOurs || !isLua)) {
        return WrongFormat;
    }
    if (location.joins && !isOurs) {
        return WrongFormat;
    }
    const std::string name = isForEach ? file.fileName : file.path.filename().string();
    if (isOurs && name != "hyprconfig.lua" && name != "hyprconfig.json") {
        return NotOurName;
    }
    return std::nullopt;
}

std::optional<ModuleMistake> mistakeIn(const ModuleInfo &module, const fs::path &configFolder)
{
    using enum ModuleMistake;
    if (!isModuleId(module.id)) {
        return BadId;
    }
    const auto locations = module.locations.all();
    const std::vector<LocationFile> &files = module.files;
    if (files.size() != locations.size()) {
        return FileCount;
    }
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (const auto mistake = mistakeIn(locations[i], files[i], configFolder)) {
            return mistake;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (locations[i].pathRoot != locations[j].pathRoot) {
                if (canMeet(files[i], files[j])) {
                    return SharedFile;
                }
            } else if (files[i].path != files[j].path || files[i].fileName != files[j].fileName ||
                       files[i].owner != files[j].owner) {
                return DifferentFiles;
            }
        }
    }
    return std::nullopt;
}

std::optional<ModuleMistake> mistakeOfBoth(const ModuleInfo &a, const ModuleInfo &b)
{
    if (a.id == b.id) {
        return ModuleMistake::BadId;
    }
    const bool share = std::ranges::any_of(a.files, [&b](const LocationFile &file) {
        return std::ranges::any_of(
            b.files, [&file](const LocationFile &other) { return canMeet(file, other); });
    });
    return share ? std::optional(ModuleMistake::SharedFile) : std::nullopt;
}

} // namespace

const char *nameOf(ModuleMistake mistake)
{
    switch (mistake) {
    case ModuleMistake::BadId:
        return "BadId";
    case ModuleMistake::FileCount:
        return "FileCount";
    case ModuleMistake::BadPath:
        return "BadPath";
    case ModuleMistake::OutsideConfig:
        return "OutsideConfig";
    case ModuleMistake::BadFileName:
        return "BadFileName";
    case ModuleMistake::WrongFormat:
        return "WrongFormat";
    case ModuleMistake::NotOurName:
        return "NotOurName";
    case ModuleMistake::DifferentFiles:
        return "DifferentFiles";
    case ModuleMistake::SharedFile:
        return "SharedFile";
    }
    return "";
}

std::vector<std::optional<ModuleMistake>> checkModules(std::span<const ModuleInfo *const> modules,
                                                       const fs::path &configFolder)
{
    std::vector<std::optional<ModuleMistake>> mistakes;
    mistakes.reserve(modules.size());
    for (const ModuleInfo *module : modules) {
        mistakes.push_back(mistakeIn(*module, configFolder));
    }
    for (std::size_t i = 0; i < modules.size(); ++i) {
        for (std::size_t j = 0; j < i; ++j) {
            if (const auto mistake = mistakeOfBoth(*modules[i], *modules[j])) {
                mistakes[i] = mistakes[i].value_or(*mistake);
                mistakes[j] = mistakes[j].value_or(*mistake);
            }
        }
    }
    return mistakes;
}

} // namespace hyprconfig::core

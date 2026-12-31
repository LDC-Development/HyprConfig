#include "core/installedprograms.h"

#include "core/characters.h"
#include "core/commandtext.h"
#include "core/json.h"
#include "core/scalarcheck.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <QCollator>
#include <QFileInfo>
#include <QLocale>
#include <QString>
#include <system_error>
#include <utility>
#include <variant>

namespace hyprconfig::core {

namespace {

namespace fs = std::filesystem;

// Far above real ones: the largest have the name in every language.
constexpr std::size_t kMaxEntryBytes = std::size_t{1024} * 1024;
constexpr std::size_t kMaxEntries = 10000;
constexpr int kMaxDepth = 4; // folders inside each other
constexpr std::size_t kMaxNameLength = 200;

constexpr std::string_view kSpaces = " \t\r\n";

std::string_view trimmed(std::string_view text)
{
    const std::size_t first = text.find_first_not_of(kSpaces);
    return first == std::string_view::npos
               ? std::string_view()
               : text.substr(first, text.find_last_not_of(kSpaces) - first + 1);
}

// Whether the name is one line and stays in its place: none of the marks that change the direction
// of a text, which would also turn around the command that is shown next to it.
bool isPlainName(std::string_view name)
{
    bool turns = false;
    schema::detail::forEachCodePoint(name, [&turns](char32_t c) {
        turns = turns || c == U'\u061C' || c == U'\u200E' || c == U'\u200F' ||
                (c >= U'\u202A' && c <= U'\u202E') || (c >= U'\u2066' && c <= U'\u2069');
    });
    return !turns && schema::isLine(name, kMaxNameLength);
}

// What the group `[Desktop Entry]` of a file sets.
class Entry
{
  public:
    explicit Entry(std::string_view text)
    {
        bool isInside = false;
        while (!text.empty()) {
            const std::string_view line = trimmed(text.substr(0, text.find('\n')));
            text.remove_prefix(std::min(text.find('\n'), text.size() - 1) + 1);
            const std::size_t equals = line.find('=');
            if (line.starts_with('[')) {
                isInside = line == "[Desktop Entry]"; // others have more commands of the program
            } else if (isInside && equals != std::string_view::npos) {
                // Also from a comment, but nobody asks for a key with a `#`.
                // Of a key that is there twice, the last one counts, as in the menus of GLib.
                m_values.insert_or_assign(std::string(trimmed(line.substr(0, equals))),
                                          trimmed(line.substr(equals + 1)));
            }
        }
    }

    // Empty when the file does not set it.
    [[nodiscard]] std::string text(std::string_view key) const
    {
        const auto found = m_values.find(key);
        return found != m_values.end() ? unescaped(found->second) : std::string();
    }
    [[nodiscard]] bool isTrue(std::string_view key) const { return text(key) == "true"; }

    // Whether a list such as `KDE;GNOME;` has one of the names.
    [[nodiscard]] bool hasOneOf(std::string_view key, std::span<const std::string> names) const
    {
        const std::string list = ';' + text(key) + ';';
        return std::ranges::any_of(names, [&list](const std::string &name) {
            return !name.empty() && list.find(';' + name + ';') != std::string::npos;
        });
    }

    // In the language `pt_BR`: `Name[pt_BR]`, `Name[pt]` or `Name`, the first one that the app can
    // show (isPlainName()). Empty without one.
    [[nodiscard]] std::string name(std::string_view language) const
    {
        const std::string whole(language);
        const std::string first = whole.substr(0, whole.find('_'));
        for (const std::string &key :
             {"Name[" + whole + "]", "Name[" + first + "]", std::string("Name")}) {
            if (std::string name = text(key); isPlainName(name)) {
                return name;
            }
        }
        return {};
    }

  private:
    static std::string unescaped(std::string_view value)
    {
        static constexpr std::string_view kNames = "sntr\\";
        static constexpr std::string_view kMeant = " \n\t\r\\";
        std::string text;
        for (std::size_t i = 0; i < value.size(); ++i) {
            const std::size_t name = value[i] == '\\' && i + 1 < value.size()
                                         ? kNames.find(value[i + 1])
                                         : std::string_view::npos;
            text += name != std::string_view::npos ? kMeant[name] : value[i];
            i += name != std::string_view::npos ? 1 : 0;
        }
        return text;
    }

    std::map<std::string, std::string_view, std::less<>> m_values; // of the text, as it is there
};

// The arguments in `Exec`. Nothing when a quote does not end.
//
// The specification only has double quotes, around a whole argument. Files also have the others
// that a shell knows, and the menus take them.
std::optional<std::vector<std::string>> splitExec(std::string_view exec)
{
    std::vector<std::string> arguments;
    std::optional<std::string> argument; // "" is one too
    char quote = '\0';
    for (std::size_t i = 0; i < exec.size(); ++i) {
        const char c = exec[i];
        const bool isLast = i + 1 == exec.size();
        if (quote == '\0' && kSpaces.find(c) != std::string_view::npos) {
            if (argument.has_value()) {
                arguments.push_back(std::move(*argument));
                argument.reset();
            }
            continue;
        }
        std::string &text = argument.has_value() ? *argument : argument.emplace();
        if (c == quote) {
            quote = '\0';
        } else if (quote == '\0' && (c == '"' || c == '\'')) {
            quote = c;
        } else if (c == '\\' && quote != '\'' && !isLast &&
                   (quote == '\0' ||
                    std::string_view("\"`$\\").find(exec[i + 1]) != std::string_view::npos)) {
            text += exec[++i];
        } else {
            text += c;
        }
    }
    if (quote != '\0') {
        return std::nullopt;
    }
    if (argument.has_value()) {
        arguments.push_back(std::move(*argument));
    }
    return arguments;
}

// The argument with what its codes stand for when the program opens no file. Empty text when it had
// nothing else, and nothing at all for a code that the specification does not have.
std::optional<std::string> withoutCodes(std::string_view argument, const std::string &name,
                                        const fs::path &file)
{
    std::string text;
    for (std::size_t i = 0; i < argument.size(); ++i) {
        if (argument[i] != '%') {
            text += argument[i];
            continue;
        }
        const char code = ++i < argument.size() ? argument[i] : '\0';
        if (code == '%') {
            text += '%';
        } else if (code == 'c') {
            text += name;
        } else if (code == 'k') {
            text += file.string();
        } else if (code == '\0' ||
                   std::string_view("fFuUidDnNvm").find(code) == std::string_view::npos) {
            return std::nullopt; // must not be started, says the specification
        }
    }
    return text;
}

// The program and its arguments. Nothing when there is none that can be started.
std::optional<std::vector<std::string>> argumentsOf(const Entry &entry, const std::string &name,
                                                    const fs::path &file)
{
    const auto parts = splitExec(entry.text("Exec"));
    std::vector<std::string> arguments;
    for (const std::string &part : parts.value_or(std::vector<std::string>())) {
        std::optional<std::string> argument = withoutCodes(part, name, file);
        if (!argument.has_value()) {
            return std::nullopt;
        }
        if (!argument->empty() || part.empty()) {
            arguments.push_back(std::move(*argument));
        }
    }
    return arguments.empty() ? std::nullopt : std::optional(std::move(arguments));
}

std::optional<CommandChoice> choiceIn(const fs::path &file, const ProgramPlaces &places,
                                      std::string_view language)
{
    const auto read = json::readFile(file, kMaxEntryBytes);
    const auto *text = std::get_if<std::string>(&read);
    if (text == nullptr) {
        return std::nullopt;
    }
    const Entry entry(*text);
    if (entry.text("Type") != "Application" || entry.isTrue("Hidden") ||
        entry.isTrue("NoDisplay") || entry.isTrue("Terminal") ||
        entry.hasOneOf("NotShowIn", places.desktops) ||
        (!entry.text("OnlyShowIn").empty() && !entry.hasOneOf("OnlyShowIn", places.desktops))) {
        return std::nullopt;
    }
    std::string name = entry.name(language);
    auto arguments = argumentsOf(entry, name, file);
    const std::string tried = entry.text("TryExec");
    if (name.empty() || !arguments.has_value() ||
        arguments->front().starts_with('%') || // the shell takes it for a job, also in quotes
        !isInstalled(arguments->front(), places.programs) ||
        (!tried.empty() && !isInstalled(tried, places.programs))) {
        return std::nullopt;
    }
    if (std::string folder = entry.text("Path"); !folder.empty()) {
        // `env` would take such a program for an option or a variable, and start something else.
        if (arguments->front().starts_with('-') ||
            arguments->front().find('=') != std::string::npos) {
            return std::nullopt;
        }
        arguments->insert(arguments->begin(), {"env", "-C", std::move(folder)});
    }
    std::string command = shellCommand(*arguments);
    if (!schema::isCommand(command)) {
        return std::nullopt;
    }
    return CommandChoice{.name = std::move(name), .command = std::move(command)};
}

// Every `.desktop` file by its id, which is its path in the folder with a `-` for each `/`.
std::map<std::string, fs::path> entryFiles(std::span<const fs::path> folders)
{
    std::map<std::string, fs::path> files;
    for (const fs::path &folder : folders) {
        std::error_code error;
        fs::recursive_directory_iterator entry(
            folder, fs::directory_options::skip_permission_denied, error);
        for (; !error && entry != fs::recursive_directory_iterator(); entry.increment(error)) {
            if (entry.depth() == kMaxDepth) {
                entry.disable_recursion_pending();
            }
            if (entry->path().extension() == ".desktop" && files.size() < kMaxEntries) {
                std::string id = entry->path().lexically_relative(folder).string();
                std::ranges::replace(id, '/', '-');
                files.try_emplace(std::move(id), entry->path());
            }
        }
    }
    return files;
}

// Whether a shell reads this word as something else than the name of a program, when it comes
// first: a keyword, or what looks like an option. In quotes, it is a name.
bool isShellWord(std::string_view word)
{
    static constexpr auto kKeywords = std::to_array<std::string_view>({
        "case",
        "coproc",
        "do",
        "done",
        "elif",
        "else",
        "esac",
        "fi",
        "for",
        "function",
        "if",
        "in",
        "select",
        "then",
        "time",
        "until",
        "while",
    });
    return word.starts_with('-') || word.starts_with('+') ||
           std::ranges::find(kKeywords, word) != kKeywords.end();
}

} // namespace

bool isInstalled(std::string_view program, std::span<const fs::path> folders)
{
    const auto isThere = [](const fs::path &path) {
        const QFileInfo file(QString::fromStdString(path.string()));
        return file.isFile() && file.isExecutable();
    };
    if (program.find('/') != std::string_view::npos) {
        return fs::path(program).is_absolute() && isThere(program);
    }
    return !program.empty() && std::ranges::any_of(folders, [&](const fs::path &folder) {
        return isThere(folder / program);
    });
}

std::string shellCommand(std::span<const std::string> arguments)
{
    // What a shell never reads as anything else.
    static constexpr std::string_view kPlain =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
        "0123456789_@%+:,./-";
    std::string command;
    for (const std::string &argument : arguments) {
        const bool isFirst = command.empty();
        const bool isPlain =
            !argument.empty() && !(isFirst && isShellWord(argument)) &&
            std::ranges::all_of(argument, [&](char c) {
                // Before the program, `a=b` sets a variable.
                return kPlain.find(c) != std::string_view::npos || (c == '=' && !isFirst);
            });
        command += isFirst ? "" : " ";
        if (isPlain) {
            command += argument;
            continue;
        }
        command += '\'';
        for (const char c : argument) {
            command += c == '\'' ? std::string(R"('\'')") : std::string(1, c);
        }
        command += '\'';
    }
    return command;
}

std::vector<CommandChoice> installedPrograms(const ProgramPlaces &places, std::string_view language)
{
    std::vector<CommandChoice> choices;
    for (const auto &[id, file] : entryFiles(places.entries)) {
        if (std::optional<CommandChoice> choice = choiceIn(file, places, language)) {
            choices.push_back(std::move(*choice));
        }
    }
    // As people of that language expect it.
    const QCollator order(language.empty()
                              ? QLocale(QLocale::English)
                              : QLocale(QString::fromStdString(std::string(language))));
    std::ranges::stable_sort(choices, [&order](const CommandChoice &a, const CommandChoice &b) {
        const int names =
            order.compare(QString::fromStdString(a.name), QString::fromStdString(b.name));
        return names != 0 ? names < 0 : a.command < b.command;
    });
    const auto repeated = std::ranges::unique(choices);
    choices.erase(repeated.begin(), repeated.end());
    return choices;
}

} // namespace hyprconfig::core

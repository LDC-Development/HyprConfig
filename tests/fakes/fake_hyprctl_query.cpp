// A fake `hyprctl` for the questions about options, and for trying a change (docs/testing.md,
// "hyprctl and the running Hyprland"). It never contacts Hyprland and never starts anything.
//
// Every call appends its arguments to $HOME/query/calls, separated by spaces. It knows:
// - `-j --batch <requests>`, with the requests `configerrors` and `getoption <name>` and a `;`
//   between them. The answer to each is the file $HOME/query/<name> (or $HOME/query/configerrors)
//   as it is, or without that file what Hyprland says of an option it does not have. The answers
//   come in order, with three newlines between them, as from Hyprland.
// - `-j binds`, `-j globalshortcuts` and `-j devices`. The answer is the file $HOME/query/<name>,
//   or without it `unknown request`.
// - `eval <text>` and `reload`. The answer is the file $HOME/query/eval or $HOME/query/reload, or
//   `ok` without it. It does not run the text.
//
// When a file is empty, it sleeps for a minute, to be killed by the timeout.
//
// It exits with 64 for any other arguments, and also for a request that could make the desktop
// stand still, because Hyprland 0.56 waits for more after a full read, or that has a `/`, which
// could count as another request.

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

constexpr int kUnknown = 64;
constexpr std::string_view kGetOption = "getoption ";
constexpr std::size_t kOneRead = 1023;

// What Hyprland gets: `[[BATCH]]`, and `j/` in front of each request.
std::size_t sizeForHyprland(const std::string &requests, std::size_t count)
{
    return std::string_view("[[BATCH]]").size() + requests.size() + (2 * count);
}

// What the file at `path` holds, or `without` when there is none.
std::string answerFrom(const std::string &path, const std::string &without)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return without;
    }
    std::string answer{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (answer.empty()) {
        std::this_thread::sleep_for(std::chrono::minutes(1));
    }
    return answer;
}

int print(const std::string &answer)
{
    return std::fwrite(answer.data(), 1, answer.size(), stdout) == answer.size() ? 0 : 71;
}

} // namespace

int main(int argc, char **argv)
{
    const char *home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') {
        return 70;
    }
    const std::string folder = std::string(home) + "/query/";
    const std::vector<std::string> args(argv + 1, argv + argc);
    {
        std::ofstream calls(folder + "calls", std::ios::app | std::ios::binary);
        for (std::size_t i = 0; i < args.size(); ++i) {
            calls << (i == 0 ? "" : " ") << args[i];
        }
        calls << '\n';
    }
    if (args == std::vector<std::string>{"reload"}) {
        return print(answerFrom(folder + "reload", "ok\n"));
    }
    if (args.size() == 2 && args[0] == "-j" &&
        (args[1] == "binds" || args[1] == "globalshortcuts" || args[1] == "devices")) {
        return print(answerFrom(folder + args[1], "unknown request"));
    }
    if (args.size() == 2 && args[0] == "eval") {
        const std::string request = "/eval " + args[1];
        const bool isSafe = args[1].find('/') == std::string::npos && !args[1].empty() &&
                            request.size() % kOneRead != 0;
        return isSafe ? print(answerFrom(folder + "eval", "ok\n")) : kUnknown;
    }
    if (args.size() != 3 || args[0] != "-j" || args[1] != "--batch") {
        return kUnknown;
    }

    std::string answers;
    std::size_t count = 0;
    std::istringstream requests(args[2]);
    for (std::string request; std::getline(requests, request, ';'); ++count) {
        std::string name = request;
        if (request.starts_with(kGetOption)) {
            name = request.substr(kGetOption.size());
        } else if (request != "configerrors") {
            return kUnknown;
        }
        answers += (count == 0 ? "" : "\n\n\n") + answerFrom(folder + name, "no such option");
    }
    if (sizeForHyprland(args[2], count) >= kOneRead) {
        return kUnknown;
    }
    return print(answers + '\n');
}

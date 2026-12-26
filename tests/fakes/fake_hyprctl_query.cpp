// A fake `hyprctl` for the questions about options (docs/testing.md, "hyprctl and the running
// Hyprland"). It never contacts Hyprland and never starts anything.
//
// Every call appends its arguments to $HOME/query/calls, separated by spaces. It knows
// `-j --batch <requests>`, with the requests `configerrors` and `getoption <name>` and a `;`
// between them. The answer to each is the file $HOME/query/<name> (or $HOME/query/configerrors) as
// it is, or without that file what Hyprland says of an option it does not have. The answers come in
// order, with three newlines between them, as from Hyprland. When a file is empty, it sleeps for a
// minute, to be killed by the timeout.
//
// It exits with 64 for any other arguments, and also for requests that are too long for one read of
// Hyprland 0.56, which could make the desktop stand still.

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

// What Hyprland gets: `[[BATCH]]`, and `j/` in front of each request.
std::size_t sizeForHyprland(const std::string &requests, std::size_t count)
{
    return std::string_view("[[BATCH]]").size() + requests.size() + (2 * count);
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
        std::string answer = "no such option";
        if (std::ifstream in(folder + name, std::ios::binary); in) {
            answer.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            if (answer.empty()) {
                std::this_thread::sleep_for(std::chrono::minutes(1));
            }
        }
        answers += (count == 0 ? "" : "\n\n\n") + answer;
    }
    constexpr std::size_t kOneRead = 1023;
    if (sizeForHyprland(args[2], count) >= kOneRead) {
        return kUnknown;
    }
    answers += '\n';
    return std::fwrite(answers.data(), 1, answers.size(), stdout) == answers.size() ? 0 : 71;
}

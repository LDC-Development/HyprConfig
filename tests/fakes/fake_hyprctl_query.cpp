// A fake `hyprctl` for the questions about options (docs/testing.md, "hyprctl and the running
// Hyprland"). It never contacts Hyprland and never starts anything.
//
// Every call appends its arguments to $HOME/query/calls, separated by spaces. It knows
// `-j configerrors` and `-j getoption <name>`, and prints the file $HOME/query/<name> (or
// $HOME/query/configerrors) as it is. Without that file, it answers as Hyprland does for an option
// it does not have. When the file is empty, it sleeps for a minute, to be killed by the timeout.
// Any other arguments make it exit with 64.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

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

    const bool errors = args == std::vector<std::string>{"-j", "configerrors"};
    if (!errors && (args.size() != 3 || args[0] != "-j" || args[1] != "getoption")) {
        return 64;
    }
    std::ifstream in(folder + args.back(), std::ios::binary);
    std::string reply = "no such option\n";
    if (in) {
        reply.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        if (reply.empty()) {
            std::this_thread::sleep_for(std::chrono::minutes(1));
        }
    }
    return std::fwrite(reply.data(), 1, reply.size(), stdout) == reply.size() ? 0 : 71;
}

// A fake program for tests (docs/testing.md, "hyprctl and the running Hyprland").
// Built four times: as fake_hyprctl, which knows only `-j version`; as fake_hyprctl_reload, which
// knows only `reload`; as fake_hyprctl_monitors, which knows only `-j monitors`; and as
// fake_caelestia_version, which knows only `-t`. It never contacts Hyprland and never starts
// anything.
//
// Every call appends one line to $HOME/<FAKE_NAME>.calls: the arguments, separated by tabs.
// Any other arguments than the known ones make it exit with 64, so an unexpected call makes the
// test fail. For the known ones, it does what $HOME/<FAKE_NAME>.mode says (default `reply`):
// - `reply`: prints $HOME/<FAKE_NAME>.reply as it is (nothing when the file is missing) and
//   exits with the number in $HOME/<FAKE_NAME>.exit (default 0);
// - `flood`: prints 1 MiB of `x`;
// - `hang`: sleeps for a minute, to be killed by the timeout;
// - `wait`: goes on once the file says something else, for a minute at most.
//
// It also knows `-j status`, once there is a file $HOME/<FAKE_NAME>.status: it prints that file, or
// sleeps for a minute when it holds only `hang`.

#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#ifndef FAKE_NAME
#error "FAKE_NAME must be defined"
#endif

namespace {

std::string readFile(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string firstWord(const std::string &text)
{
    std::istringstream in(text);
    std::string word;
    in >> word;
    return word;
}

} // namespace

int main(int argc, char **argv)
{
    const char *home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') {
        return 70;
    }
    const std::string base = std::string(home) + "/" + FAKE_NAME;

    const std::vector<std::string> args(argv + 1, argv + argc);
    {
        std::ofstream calls(base + ".calls", std::ios::app | std::ios::binary);
        for (std::size_t i = 0; i < args.size(); ++i) {
            calls << (i == 0 ? "" : "\t") << args[i];
        }
        calls << '\n';
    }

    const std::string status = readFile(base + ".status");
    if (!status.empty() && args == std::vector<std::string>{"-j", "status"}) {
        if (status == "hang") {
            std::this_thread::sleep_for(std::chrono::minutes(1));
        }
        return std::fwrite(status.data(), 1, status.size(), stdout) == status.size() ? 0 : 71;
    }

    const std::vector<std::string> known = {FAKE_ARGS};
    if (args != known) {
        return 64;
    }

    std::string mode = firstWord(readFile(base + ".mode"));
    for (int i = 0; mode == "wait" && i < 6000; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        mode = firstWord(readFile(base + ".mode"));
    }
    if (mode == "hang") {
        std::this_thread::sleep_for(std::chrono::minutes(1));
        return 0;
    }
    if (mode == "flood") {
        const std::string block(4096, 'x');
        for (int i = 0; i < 256; ++i) {
            if (std::fwrite(block.data(), 1, block.size(), stdout) != block.size()) {
                return 0; // the reader stopped reading, as it should
            }
        }
        return 0;
    }

    const std::string reply = readFile(base + ".reply");
    if (std::fwrite(reply.data(), 1, reply.size(), stdout) != reply.size() ||
        std::fflush(stdout) != 0) {
        return 71;
    }

    const std::string exitText = firstWord(readFile(base + ".exit"));
    int exitCode = 0;
    const auto [end, error] =
        std::from_chars(exitText.data(), exitText.data() + exitText.size(), exitCode);
    if (exitText.empty() || error != std::errc() || end != exitText.data() + exitText.size()) {
        return 0;
    }
    return exitCode;
}

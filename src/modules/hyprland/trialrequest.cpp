#include "modules/hyprland/trialrequest.h"

#include "modules/hyprland/listcalls.h"

#include <cstddef>
#include <string_view>

namespace hyprconfig::modules::hyprland {

namespace {

// What `hyprctl` sends in front of the text.
constexpr std::string_view kEval = "/eval ";

// How many bytes Hyprland 0.56 reads at a time. After a full piece it waits for more, and the whole
// desktop with it, so no request may end with one.
constexpr std::size_t kReadBytes = 1023;

} // namespace

std::optional<std::string> trialRequest(std::span<const core::StoredValue> values)
{
    const auto lists = listCalls(values);
    if (!lists.has_value()) {
        return std::nullopt;
    }
    std::string request;
    for (const ListCalls &list : *lists) {
        if (!list.opening.empty()) {
            return std::nullopt; // only for the file: without the function, the calls run at once
        }
        for (const ListCall &call : list.calls) {
            request += request.empty() ? "" : "; ";
            request += call.text;
        }
    }
    if (request.find('/') != std::string::npos) {
        return std::nullopt;
    }
    if (!request.empty() && (kEval.size() + request.size()) % kReadBytes == 0) {
        request += ' ';
    }
    return request;
}

} // namespace hyprconfig::modules::hyprland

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
    for (const std::vector<std::string> &calls : *lists) {
        for (const std::string &call : calls) {
            request += request.empty() ? "" : "; ";
            request += call;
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

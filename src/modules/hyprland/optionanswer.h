#pragma once

#include "core/module.h"
#include "core/valueschema.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Reading what `hyprctl` says about the options that are set (docs/contracts/ui-bridge.md §6.8,
// docs/hyprland-module.md §5). It is text from another program, and Hyprland puts strings in it
// without escaping them, so nothing here guesses or repairs: what is not exactly as expected is
// unknown.
namespace hyprconfig::modules::hyprland {

// The most that is read from one answer, and from one call with several.
inline constexpr std::size_t kMaxAnswerBytes = std::size_t{16} * 1024;
inline constexpr std::size_t kMaxCallBytes = std::size_t{64} * 1024;

// The form that Hyprland gives a value in, and that HyprConfig's schema asks for.
enum class AnswerForm : std::uint8_t
{
    Boolean,
    Integer, // also the weight of a font, which comes as text
    Number,
    Text,
    Color,
    Pair,            // two numbers
    Gaps,            // a group with `top`, `right`, `bottom` and `left`
    Gradient,        // a group with `colors` and `angle`
    GradientNoAngle, // the same without `angle`, for the options where Hyprland does not use it
};

// The form of an option, or nothing when Hyprland has none like it.
[[nodiscard]] std::optional<AnswerForm> answerForm(const core::schema::ValueSchema &schema);

// The name of an option for `getoption`, from its path: the keys with a `.` between them. Nothing
// for a path that holds anything but names (isLuaPathSegment()), so neither `hyprctl` nor Hyprland
// can take the name for a flag, or for the end of a request and the start of another.
[[nodiscard]] std::optional<std::string> optionName(std::span<const std::string> path);

// The answer to `getoption <name>`, as JSON. Without a form, it only says whether the option is
// set: one that is stays unknown.
[[nodiscard]] core::OutsideAnswer::Value
readOptionAnswer(std::string_view output, std::string_view name, std::optional<AnswerForm> form);

// Whether the answer to `configerrors`, as JSON, says that there are none.
[[nodiscard]] bool saysNoErrors(std::string_view output);

} // namespace hyprconfig::modules::hyprland

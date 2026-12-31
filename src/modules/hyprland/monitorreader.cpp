#include "modules/hyprland/monitorreader.h"

#include "core/json.h"
#include "core/scalarcheck.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <QByteArray>
#include <QFile>
#include <QStringList>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace hyprconfig::modules::hyprland {

namespace json = core::json;

namespace {

constexpr json::Limits kLimits{.maxBytes = MonitorReader::kMaxOutputBytes, .maxDepth = 8};
constexpr std::size_t kMaxMonitors = 64;
constexpr std::size_t kMaxNameBytes = 256;
constexpr std::size_t kMaxModes = 1000;
// More than any real layout has, and far from what an int can't hold.
constexpr int kMaxPixels = 1'000'000;

// The whole number `key`, from `least` to kMaxPixels.
std::optional<int> pixelsOf(const json::Value &monitor, std::string_view key, int least)
{
    const json::Value *value = monitor.find(key);
    const std::optional<std::int64_t> number =
        value != nullptr ? value->integer() : std::optional<std::int64_t>{};
    if (!number.has_value() || *number < least || *number > kMaxPixels) {
        return std::nullopt;
    }
    return static_cast<int>(*number);
}

// `pixels` on a monitor of this scale. Hyprland only takes scales that give whole numbers, but what
// it prints is rounded.
int scaled(int pixels, double scale)
{
    const double size = std::round(pixels / scale);
    return static_cast<int>(std::clamp(size, 1.0, double{kMaxPixels}));
}

// The text `key`, for the user to read. Empty when there is none.
std::string textOf(const json::Value &monitor, std::string_view key)
{
    const json::Value *text = monitor.find(key);
    const bool isFine = text != nullptr && text->kind() == json::Kind::String &&
                        text->string().size() <= kMaxNameBytes &&
                        !core::schema::checkString(text->string(), {}).has_value();
    return isFine ? std::string(text->string()) : std::string();
}

// Takes 1 to `most` digits from the start of `text`. Whether there were any.
bool takeDigits(std::string_view &text, std::size_t most)
{
    const std::size_t count = std::min(text.find_first_not_of("0123456789"), text.size());
    if (count == 0 || count > most) {
        return false;
    }
    text.remove_prefix(count);
    return true;
}

bool take(std::string_view &text, std::string_view expected)
{
    const bool isThere = text.starts_with(expected);
    text.remove_prefix(isThere ? expected.size() : 0);
    return isThere;
}

// `1920x1080@59.94` from `1920x1080@59.94Hz`. Nothing for any other text.
std::optional<std::string> modeFrom(std::string_view text)
{
    constexpr std::size_t kSizeDigits = 5;
    constexpr std::size_t kRateDigits = 4;
    constexpr std::size_t kFractionDigits = 3;
    std::string_view rest = text;
    const bool isMode = takeDigits(rest, kSizeDigits) && take(rest, "x") &&
                        takeDigits(rest, kSizeDigits) && take(rest, "@") &&
                        takeDigits(rest, kRateDigits) && take(rest, ".") &&
                        takeDigits(rest, kFractionDigits) && rest == "Hz";
    return isMode && !text.starts_with('0')
               ? std::optional(std::string(text.substr(0, text.size() - rest.size())))
               : std::nullopt;
}

std::vector<std::string> modesOf(const json::Value &monitor)
{
    std::vector<std::string> modes;
    const json::Value *all = monitor.find("availableModes");
    if (all == nullptr || all->items().size() > kMaxModes) {
        return modes;
    }
    for (const json::Value &one : all->items()) {
        std::optional<std::string> mode = modeFrom(one.string());
        if (mode.has_value() && std::ranges::find(modes, *mode) == modes.end()) {
            modes.push_back(*std::move(mode));
        }
    }
    return modes;
}

// The mode in use. The list has rates with two digits after the point, and Hyprland can round this
// one the other way, so the nearest one there with this size counts.
std::string modeInUse(const json::Value &monitor, int width, int height,
                      const std::vector<std::string> &modes)
{
    constexpr double kSameRate = 0.02;
    constexpr double kMostRate = 9999;
    const json::Value *value = monitor.find("refreshRate");
    const double rate = value != nullptr ? value->number() : 0;
    if (rate <= 0 || rate > kMostRate) {
        return {};
    }
    const std::string size = std::to_string(width) + 'x' + std::to_string(height) + '@';
    for (const std::string &mode : modes) {
        if (mode.starts_with(size) &&
            std::abs(QByteArray::fromStdString(mode.substr(size.size())).toDouble() - rate) <
                kSameRate) {
            return mode;
        }
    }
    return size + QByteArray::number(rate, 'f', 2).toStdString();
}

std::optional<core::ConnectedMonitor> monitorOf(const json::Value &monitor)
{
    const json::Value *name = monitor.find("name");
    if (name == nullptr || name->kind() != json::Kind::String || name->string().empty() ||
        name->string().size() > kMaxNameBytes) {
        return std::nullopt;
    }
    core::ConnectedMonitor result;
    result.name = std::string(name->string());
    result.description = textOf(monitor, "description");
    result.modes = modesOf(monitor);
    const json::Value *off = monitor.find("disabled");
    if (off != nullptr && off->boolean()) {
        result.turnedOn = false; // where it is and how it looks is from before
        return result;
    }

    const json::Value *scale = monitor.find("scale");
    const json::Value *transform = monitor.find("transform");
    const auto x = pixelsOf(monitor, "x", -kMaxPixels);
    const auto y = pixelsOf(monitor, "y", -kMaxPixels);
    // The pixels of the screen itself, before scale and rotation.
    auto width = pixelsOf(monitor, "width", 1);
    auto height = pixelsOf(monitor, "height", 1);
    if (scale == nullptr || transform == nullptr || !x || !y || !width || !height) {
        return std::nullopt;
    }
    // A number that is not one gives 0.
    constexpr double kLeastScale = 0.01;
    constexpr double kMostScale = 100;
    if (scale->number() < kLeastScale || scale->number() > kMostScale) {
        return std::nullopt;
    }
    // Those of Wayland: four quarter turns, and the same mirrored.
    const std::optional<std::int64_t> turns = transform->integer();
    if (!turns.has_value() || *turns < 0 || *turns > 7) {
        return std::nullopt;
    }
    result.mode = modeInUse(monitor, *width, *height, result.modes);
    if (*turns % 2 == 1) {
        std::swap(width, height);
    }
    result.x = *x;
    result.y = *y;
    result.width = scaled(*width, scale->number());
    result.height = scaled(*height, scale->number());
    result.scale = scale->number();
    result.rotation = static_cast<int>(*turns);
    return result;
}

// Hyprland names the monitor whose picture another one shows by its number, as text, or `none`.
void addMirrors(std::vector<core::ConnectedMonitor> &monitors, const json::Value &list)
{
    std::map<std::string, std::string, std::less<>> names; // by that number
    for (std::size_t i = 0; i < monitors.size(); ++i) {
        const json::Value *id = list.items()[i].find("id");
        if (id != nullptr && id->integer().has_value()) {
            names.emplace(std::to_string(id->integer().value_or(0)), monitors[i].name);
        }
    }
    for (std::size_t i = 0; i < monitors.size(); ++i) {
        const json::Value *mirror = list.items()[i].find("mirrorOf");
        const auto found = mirror != nullptr ? names.find(mirror->string()) : names.end();
        if (monitors[i].turnedOn && found != names.end()) {
            monitors[i].mirrorOf = found->second;
        }
    }
}

} // namespace

core::ConnectedMonitors parseMonitors(std::string_view output)
{
    const auto read = json::parse(output, kLimits);
    const auto *list = std::get_if<json::Value>(&read);
    if (list == nullptr || list->kind() != json::Kind::Array ||
        list->items().size() > kMaxMonitors) {
        return std::nullopt;
    }
    std::vector<core::ConnectedMonitor> monitors;
    for (const json::Value &item : list->items()) {
        auto monitor = monitorOf(item);
        if (!monitor.has_value() ||
            std::ranges::find(monitors, monitor->name, &core::ConnectedMonitor::name) !=
                monitors.end()) {
            return std::nullopt;
        }
        monitors.push_back(*std::move(monitor));
    }
    addMirrors(monitors, *list);
    return monitors;
}

MonitorReader::MonitorReader(const std::filesystem::path &hyprctl, QObject *parent)
    : QObject(parent), m_hyprctl(QFile::decodeName(hyprctl.c_str()))
{
    m_settle.setSingleShot(true);
    m_settle.setInterval(kSettleTime);
    connect(&m_settle, &QTimer::timeout, this, &MonitorReader::start);
}

void MonitorReader::read()
{
    if (m_running) {
        m_again = true;
    } else {
        m_settle.start();
    }
}

void MonitorReader::start()
{
    m_running = true;
    // Owned by this object as its Qt parent until it ends.
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
    auto *run = new core::ProgramRun(
        {
            .program = m_hyprctl,
            .arguments = {QStringLiteral("-j"), QStringLiteral("monitors"), QStringLiteral("all")},
            .timeout = kTimeout,
            .maxOutputBytes = kMaxOutputBytes,
        },
        this);
    connect(run, &core::ProgramRun::finished, this, [this, run](const core::ProgramResult &result) {
        run->deleteLater();
        finish(result);
    });
    run->start();
}

void MonitorReader::finish(const core::ProgramResult &result)
{
    m_running = false;
    if (std::exchange(m_again, false)) {
        read(); // what it said may be old already
        return;
    }
    emit answered(result.end == core::ProgramEnd::Done ? parseMonitors(result.output)
                                                       : std::nullopt);
}

} // namespace hyprconfig::modules::hyprland

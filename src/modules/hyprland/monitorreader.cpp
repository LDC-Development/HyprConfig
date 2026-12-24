#include "modules/hyprland/monitorreader.h"

#include "core/json.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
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

std::optional<core::ConnectedMonitor> monitorOf(const json::Value &monitor)
{
    const json::Value *name = monitor.find("name");
    const json::Value *scale = monitor.find("scale");
    const json::Value *transform = monitor.find("transform");
    const auto x = pixelsOf(monitor, "x", -kMaxPixels);
    const auto y = pixelsOf(monitor, "y", -kMaxPixels);
    // The pixels of the screen itself, before scale and rotation.
    auto width = pixelsOf(monitor, "width", 1);
    auto height = pixelsOf(monitor, "height", 1);
    if (name == nullptr || name->kind() != json::Kind::String || name->string().empty() ||
        name->string().size() > kMaxNameBytes || scale == nullptr || transform == nullptr || !x ||
        !y || !width || !height) {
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
    if (*turns % 2 == 1) {
        std::swap(width, height);
    }
    return core::ConnectedMonitor{
        .name = std::string(name->string()),
        .x = *x,
        .y = *y,
        .width = scaled(*width, scale->number()),
        .height = scaled(*height, scale->number()),
    };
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
            .arguments = {QStringLiteral("-j"), QStringLiteral("monitors")},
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

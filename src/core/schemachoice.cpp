#include "core/schemachoice.h"

namespace hyprconfig::core::version {

namespace {

SchemaChoice unsupported(UnsupportedReason reason)
{
    return SchemaChoice{.state = VersionState::Unsupported, .reason = reason, .index = {}};
}

// Whether the range at `candidate` has a greater min than the one at `best` (or there is no
// best yet).
bool hasGreaterMin(std::span<const schema::VersionRange> ranges, std::optional<std::size_t> best,
                   std::size_t candidate)
{
    return !best || ranges[*best].min() < ranges[candidate].min();
}

} // namespace

SchemaChoice chooseSchema(const Result &detected, std::span<const schema::VersionRange> ranges)
{
    if (detected.failure == Failure::NotInstalled) {
        return unsupported(UnsupportedReason::NotInstalled);
    }
    if (detected.failure != Failure::None || !detected.version) {
        return unsupported(UnsupportedReason::NotDetected);
    }
    if (ranges.empty()) {
        return unsupported(UnsupportedReason::NoSchema);
    }

    const schema::Version version = *detected.version;
    std::optional<std::size_t> containing;
    std::optional<std::size_t> newestNotAbove; // greatest min that is at most the version
    for (std::size_t i = 0; i < ranges.size(); ++i) {
        if (ranges[i].contains(version) && hasGreaterMin(ranges, containing, i)) {
            containing = i;
        }
        if (ranges[i].min() <= version && hasGreaterMin(ranges, newestNotAbove, i)) {
            newestNotAbove = i;
        }
    }

    if (!newestNotAbove) {
        return unsupported(UnsupportedReason::TooOld);
    }
    if (detected.oldConfigFormat) {
        return unsupported(UnsupportedReason::OldConfigFormat);
    }
    if (containing) {
        return SchemaChoice{
            .state = VersionState::Exact,
            .reason = UnsupportedReason::None,
            .index = containing,
        };
    }
    return SchemaChoice{
        .state = VersionState::Untested,
        .reason = UnsupportedReason::None,
        .index = newestNotAbove,
    };
}

} // namespace hyprconfig::core::version

#include "core/duplicates.h"

#include <algorithm>
#include <cmath>
#include <compare>
#include <cstdint>

namespace hyprconfig::core::schema {

namespace {

// An exact order on scalar values: booleans, then numbers by mathematical value, then strings by
// bytes (the same order as code points). Values that are equal as in §5.2 compare equal, so a sort
// puts duplicates next to each other.
constexpr int kNotScalar = 3;

int scalarClass(const json::Value &value)
{
    switch (value.kind()) {
    case json::Kind::Boolean:
        return 0;
    case json::Kind::Integer:
        return 1;
    case json::Kind::Number:
        return std::isfinite(value.number()) ? 1 : kNotScalar; // NaN has no place in an order
    case json::Kind::String:
        return 2;
    case json::Kind::Null:
    case json::Kind::Array:
    case json::Kind::Object:
        break;
    }
    return kNotScalar;
}

// Compares an integer with a double exactly, without rounding the integer to a double.
std::strong_ordering compareExact(std::int64_t integer, double number)
{
    constexpr double edge = 9223372036854775808.0; // 2^63
    if (number >= edge) {
        return std::strong_ordering::less;
    }
    if (number < -edge) {
        return std::strong_ordering::greater;
    }
    const double whole = std::trunc(number);
    const auto wholeInteger = static_cast<std::int64_t>(whole); // exact: |whole| < 2^63
    if (integer != wholeInteger) {
        return integer <=> wholeInteger;
    }
    const double fraction = number - whole;
    if (fraction > 0) {
        return std::strong_ordering::less;
    }
    return fraction < 0 ? std::strong_ordering::greater : std::strong_ordering::equal;
}

std::strong_ordering compareNumbers(const json::Value &lhs, const json::Value &rhs)
{
    const bool lhsInteger = lhs.kind() == json::Kind::Integer;
    const bool rhsInteger = rhs.kind() == json::Kind::Integer;
    if (lhsInteger && rhsInteger) {
        return lhs.integer().value_or(0) <=> rhs.integer().value_or(0);
    }
    if (lhsInteger) {
        return compareExact(lhs.integer().value_or(0), rhs.number());
    }
    if (rhsInteger) {
        const std::strong_ordering reversed = compareExact(rhs.integer().value_or(0), lhs.number());
        if (std::is_lt(reversed)) {
            return std::strong_ordering::greater;
        }
        return std::is_gt(reversed) ? std::strong_ordering::less : std::strong_ordering::equal;
    }
    // Both are finite; -0.0 and 0.0 are equal.
    const double a = lhs.number();
    const double b = rhs.number();
    if (a < b) {
        return std::strong_ordering::less;
    }
    return a > b ? std::strong_ordering::greater : std::strong_ordering::equal;
}

bool scalarLess(const json::Value *lhs, const json::Value *rhs)
{
    const int lhsClass = scalarClass(*lhs);
    const int rhsClass = scalarClass(*rhs);
    if (lhsClass != rhsClass) {
        return lhsClass < rhsClass;
    }
    switch (lhsClass) {
    case 0:
        return !lhs->boolean() && rhs->boolean();
    case 1:
        return std::is_lt(compareNumbers(*lhs, *rhs));
    case 2:
        return lhs->string() < rhs->string();
    default:
        return false;
    }
}

} // namespace

std::vector<std::size_t> duplicateItems(std::span<const json::Value> items)
{
    std::vector<const json::Value *> sorted;
    sorted.reserve(items.size());
    for (const json::Value &item : items) {
        if (scalarClass(item) != kNotScalar) {
            sorted.push_back(&item);
        }
    }
    // Stable, so of several equal items the first in the list stays first.
    std::ranges::stable_sort(sorted, scalarLess);
    std::vector<std::size_t> duplicates;
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        if (!scalarLess(sorted[i - 1], sorted[i])) {
            duplicates.push_back(static_cast<std::size_t>(sorted[i] - items.data()));
        }
    }
    std::ranges::sort(duplicates);
    return duplicates;
}

} // namespace hyprconfig::core::schema

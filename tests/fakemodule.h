#pragma once

#include "core/luawriter.h"
#include "core/module.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// A module of a target that does not exist, for the tests of the core. It touches no file and
// starts no program: it keeps the reports, and answers when the test says so.
class FakeModule : public hyprconfig::core::Module
{
  public:
    explicit FakeModule(hyprconfig::core::ModuleInfo info) : m_info(std::move(info)) {}

    [[nodiscard]] const hyprconfig::core::ModuleInfo &info() const override { return m_info; }

    // The number of values, which is enough to see that the text comes from here.
    [[nodiscard]] std::optional<std::string>
    render(const std::filesystem::path & /*path*/,
           std::span<const hyprconfig::core::StoredValue> values) const override
    {
        return "return " + std::to_string(values.size()) + "\n";
    }

    // Line 1 is for the first item of the first value, line 2 for the second one, and so on.
    [[nodiscard]] std::vector<std::optional<hyprconfig::core::RenderedItem>>
    itemsAt(const std::filesystem::path & /*path*/,
            std::span<const hyprconfig::core::StoredValue> values,
            std::span<const std::size_t> lines) const override
    {
        std::vector<std::optional<hyprconfig::core::RenderedItem>> items(lines.size());
        const std::size_t last = values.empty() ? 0 : values.front().value.items().size();
        for (std::size_t i = 0; i < lines.size(); ++i) {
            if (lines[i] > 0 && lines[i] <= last) {
                items[i] = hyprconfig::core::RenderedItem{.value = 0, .item = lines[i] - 1};
            }
        }
        return items;
    }

    void apply(const hyprconfig::core::SaveReport &report) override
    {
        reports.push_back(report);
        if (answersAtOnce) {
            answer(report.number);
        }
    }

    void askOutside(const hyprconfig::core::OutsideQuestion &question) override
    {
        questions.push_back(question);
    }

    void tryValues(const hyprconfig::core::Trial &trial) override
    {
        trials.push_back({.number = trial.number, .values = {}});
        for (const hyprconfig::core::StoredValue &value : trial.values) {
            trials.back().values.push_back(
                value.path.back() + " = " +
                hyprconfig::core::luaValue(value.value).value_or("refused"));
        }
    }

    void endTrial(std::uint64_t number) override { endedTrials.push_back(number); }

    void answer(std::uint64_t number,
                hyprconfig::core::ReloadResult reload = hyprconfig::core::ReloadResult::Done)
    {
        emit applied({.number = number, .reload = reload, .needRestart = {}, .notices = {}});
    }

    std::vector<hyprconfig::core::SaveReport> reports;
    std::vector<hyprconfig::core::OutsideQuestion> questions;
    struct TriedValues
    {
        std::uint64_t number = 0;
        std::vector<std::string> values; // such as `size = 3`, in Lua
    };
    std::vector<TriedValues> trials;
    std::vector<std::uint64_t> endedTrials;
    bool answersAtOnce = false; // from inside apply(), which the contract forbids

  private:
    hyprconfig::core::ModuleInfo m_info;
};

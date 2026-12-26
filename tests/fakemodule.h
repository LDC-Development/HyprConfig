#pragma once

#include "core/module.h"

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

    void answer(std::uint64_t number,
                hyprconfig::core::ReloadResult reload = hyprconfig::core::ReloadResult::Done)
    {
        emit applied({.number = number, .reload = reload, .needRestart = {}, .notices = {}});
    }

    std::vector<hyprconfig::core::SaveReport> reports;
    std::vector<hyprconfig::core::OutsideQuestion> questions;
    bool answersAtOnce = false; // from inside apply(), which the contract forbids

  private:
    hyprconfig::core::ModuleInfo m_info;
};

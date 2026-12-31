#include "modules/hyprland/optionquery.h"

#include "core/programrun.h"
#include "modules/hyprland/hyprland.h"
#include "modules/hyprland/listanswer.h"

#include <algorithm>
#include <memory>
#include <QStringList>
#include <string_view>
#include <utility>

namespace hyprconfig::modules::hyprland {

namespace {

// What `hyprctl` puts before the requests of a call, and before each of them.
constexpr std::string_view kBatch = "[[BATCH]]";
constexpr std::string_view kAsJson = "j/";

// The first request of every call, and what comes before the name of each option after it.
constexpr std::string_view kErrors = "configerrors";
constexpr std::string_view kGetOption = ";getoption ";

// How many bytes Hyprland gets for the errors alone, and how many more for an option.
constexpr std::size_t kErrorsBytes = kBatch.size() + kAsJson.size() + kErrors.size();
std::size_t bytesFor(const std::string &name)
{
    return kAsJson.size() + kGetOption.size() + name.size();
}

// The answers to the requests of one call.
std::vector<std::string_view> answersIn(std::string_view output)
{
    constexpr std::string_view kBetween = "\n\n\n";
    std::vector<std::string_view> answers;
    for (std::size_t end = output.find(kBetween); end != std::string_view::npos;
         end = output.find(kBetween)) {
        answers.push_back(output.substr(0, end));
        output.remove_prefix(end + kBetween.size());
    }
    answers.push_back(output);
    return answers;
}

} // namespace

OptionQuery::OptionQuery(const core::OutsideQuestion &question, QString hyprctl,
                         std::chrono::milliseconds timeout, QObject *parent)
    : QObject(parent), m_hyprctl(std::move(hyprctl)), m_timeout(timeout)
{
    m_answer.number = question.number;
    m_answer.values.resize(question.options.size()); // all unknown
    for (std::size_t i = 0; i < question.options.size(); ++i) {
        const core::OutsideQuestion::Option &option = question.options[i];
        if (option.joins) {
            addLists(i, option.path.back());
            continue;
        }
        auto name = optionName(option.path);
        if (name && kErrorsBytes + bytesFor(*name) <= kMaxRequestBytes) {
            m_options.push_back(
                {.index = i, .name = *std::move(name), .form = answerForm(*option.schema)});
        }
    }
}

// Hyprland has no option for a list, but it can tell the things that are in it.
void OptionQuery::addLists(std::size_t index, std::string_view key)
{
    if (key == kDevicesKey) {
        m_lists.push_back({
            .name = QStringLiteral("devices"),
            .read =
                [this](const std::string &output) { m_answer.inputDevices = readDevices(output); },
        });
        return;
    }
    if (key != kShortcutsKey) {
        return;
    }
    m_lists.push_back({
        .name = QStringLiteral("binds"),
        .read =
            [this, index](const std::string &output) {
                if (std::optional<core::json::Value> shortcuts = readShortcuts(output)) {
                    m_answer.values[index] = {
                        .state = core::OutsideAnswer::Value::State::Listed,
                        .value = std::make_shared<const core::json::Value>(*std::move(shortcuts)),
                    };
                }
            },
    });
    m_lists.push_back({
        .name = QStringLiteral("globalshortcuts"),
        .read =
            [this](const std::string &output) {
                m_answer.globalShortcuts =
                    readGlobalShortcuts(output).value_or(std::vector<core::GlobalShortcut>());
            },
    });
}

void OptionQuery::start()
{
    if (!std::exchange(m_started, true)) {
        askNext();
    }
}

void OptionQuery::askNext()
{
    std::string requests{kErrors};
    std::size_t size = kErrorsBytes;
    std::size_t count = 0;
    for (; m_next + count < m_options.size(); ++count) {
        const std::string &name = m_options[m_next + count].name;
        size += bytesFor(name);
        if (count > 0 && (m_alone > 0 || size > kMaxRequestBytes)) {
            break;
        }
        requests.append(kGetOption).append(name);
    }
    run({QStringLiteral("-j"), QStringLiteral("--batch"), QString::fromStdString(requests)},
        kMaxCallBytes, [this, count](const Output &output) {
            if (output.has_value()) {
                read(*output, count);
            } else {
                finish(false);
            }
        });
}

void OptionQuery::askNextList()
{
    if (m_nextList == m_lists.size()) {
        finish(true);
        return;
    }
    const List &list = m_lists[m_nextList++];
    run({QStringLiteral("-j"), list.name}, kMaxListBytes, [this, &list](const Output &output) {
        if (output.has_value()) {
            list.read(*output);
        }
        askNextList();
    });
}

void OptionQuery::read(const std::string &output, std::size_t count)
{
    const std::vector<std::string_view> answers = answersIn(output);
    // With errors, Hyprland may still use the values from before them.
    if (!saysNoErrors(answers.front())) {
        m_answer.refused = readRefused(answers.front());
        finish(false);
        return;
    }
    if (answers.size() == count + 1) {
        for (std::size_t i = 0; i < count; ++i) {
            const Option &option = m_options[m_next + i];
            m_answer.values[option.index] =
                readOptionAnswer(answers[i + 1], option.name, option.form);
        }
    } else if (count > 1) {
        // A text with empty lines in it looks like more answers. One by one, only its own option
        // stays unknown.
        m_alone = count;
        askNext();
        return;
    }
    m_next += count;
    m_alone -= std::min(m_alone, count);
    if (m_next < m_options.size()) {
        askNext();
    } else {
        askNextList();
    }
}

void OptionQuery::run(const QStringList &arguments, std::size_t maxBytes,
                      const std::function<void(const Output &)> &next)
{
    // Owned by this object as its Qt parent, until it has finished.
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
    auto *program = new core::ProgramRun(
        {
            .program = m_hyprctl,
            .arguments = arguments,
            .timeout = m_timeout,
            .maxOutputBytes = maxBytes,
        },
        this);
    connect(program, &core::ProgramRun::finished, this,
            [this, program, next](const core::ProgramResult &result) {
                program->deleteLater();
                next(result.end == core::ProgramEnd::Done ? Output(result.output) : Output());
            });
    program->start();
}

void OptionQuery::finish(bool known)
{
    m_answer.known = known;
    if (!known) {
        m_answer.values.clear();
    }
    emit finished(m_answer);
}

} // namespace hyprconfig::modules::hyprland

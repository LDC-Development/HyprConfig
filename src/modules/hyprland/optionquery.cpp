#include "modules/hyprland/optionquery.h"

#include "core/programrun.h"

#include <algorithm>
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
            continue; // Hyprland has no option of this name
        }
        auto name = optionName(option.path);
        if (name && kErrorsBytes + bytesFor(*name) <= kMaxRequestBytes) {
            m_options.push_back(
                {.index = i, .name = *std::move(name), .form = answerForm(*option.schema)});
        }
    }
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
    run(requests, [this, count](const std::string &output) { read(output, count); });
}

void OptionQuery::read(const std::string &output, std::size_t count)
{
    const std::vector<std::string_view> answers = answersIn(output);
    // With errors, Hyprland may still use the values from before them.
    if (!saysNoErrors(answers.front())) {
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
        finish(true);
    }
}

void OptionQuery::run(const std::string &requests,
                      const std::function<void(const std::string &)> &next)
{
    // Owned by this object as its Qt parent, until it has finished.
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
    auto *program = new core::ProgramRun(
        {
            .program = m_hyprctl,
            .arguments =
                {
                    QStringLiteral("-j"),
                    QStringLiteral("--batch"),
                    QString::fromStdString(requests),
                },
            .timeout = m_timeout,
            .maxOutputBytes = kMaxCallBytes,
        },
        this);
    connect(program, &core::ProgramRun::finished, this,
            [this, program, next](const core::ProgramResult &result) {
                program->deleteLater();
                if (result.end == core::ProgramEnd::Done) {
                    next(result.output);
                } else {
                    finish(false);
                }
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

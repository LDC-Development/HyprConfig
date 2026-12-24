#include "modules/hyprland/optionquery.h"

#include "core/programrun.h"

#include <utility>

namespace hyprconfig::modules::hyprland {

OptionQuery::OptionQuery(const core::OutsideQuestion &question, QString hyprctl,
                         std::chrono::milliseconds timeout, QObject *parent)
    : QObject(parent), m_hyprctl(std::move(hyprctl)), m_timeout(timeout)
{
    m_answer.number = question.number;
    m_options.reserve(question.options.size());
    for (const core::OutsideQuestion::Option &option : question.options) {
        m_options.push_back(
            {.name = optionName(option.path).value_or(""), .form = answerForm(*option.schema)});
    }
}

void OptionQuery::start()
{
    if (std::exchange(m_started, true)) {
        return;
    }
    // With errors, Hyprland may still use the values from before them.
    run({QStringLiteral("-j"), QStringLiteral("configerrors")}, [this](const std::string &output) {
        if (saysNoErrors(output)) {
            m_answer.known = true;
            askNext();
        } else {
            emit finished(m_answer);
        }
    });
}

void OptionQuery::askNext()
{
    while (m_answer.values.size() < m_options.size() &&
           m_options[m_answer.values.size()].name.empty()) {
        m_answer.values.emplace_back(); // unknown
    }
    if (m_answer.values.size() == m_options.size()) {
        emit finished(m_answer);
        return;
    }
    const Option &option = m_options[m_answer.values.size()];
    run({QStringLiteral("-j"), QStringLiteral("getoption"), QString::fromStdString(option.name)},
        [this, &option](const std::string &output) {
            m_answer.values.push_back(readOptionAnswer(output, option.name, option.form));
            askNext();
        });
}

void OptionQuery::run(const QStringList &arguments,
                      const std::function<void(const std::string &)> &next)
{
    // Owned by this object as its Qt parent, until it has finished.
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
    auto *program = new core::ProgramRun(
        {
            .program = m_hyprctl,
            .arguments = arguments,
            .timeout = m_timeout,
            .maxOutputBytes = kMaxAnswerBytes,
        },
        this);
    connect(program, &core::ProgramRun::finished, this,
            [this, program, next](const core::ProgramResult &result) {
                program->deleteLater();
                if (result.end == core::ProgramEnd::Done) {
                    next(result.output);
                    return;
                }
                m_answer.known = false;
                m_answer.values.clear();
                emit finished(m_answer);
            });
    program->start();
}

} // namespace hyprconfig::modules::hyprland

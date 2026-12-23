#include "core/optionsearch.h"

#include <algorithm>
#include <QChar>
#include <QStringList>

namespace hyprconfig::core::schema {

namespace {

// `text` as it is compared: without case and accents, and with one space between words.
QString folded(std::string_view text)
{
    QString result = QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()))
                         .normalized(QString::NormalizationForm_KD);
    // The accents of Latin, Greek and Cyrillic letters. In other scripts, such as Thai, a mark can
    // be a letter of its own. A letter like `ø` has no accent to take away.
    result.removeIf([](QChar c) { return c >= QChar(0x0300) && c <= QChar(0x036F); });
    // Capitals, because only they make `ß` the same as `ss`. Small letters first, for `ẞ`.
    return result.toLower().toUpper().simplified();
}

} // namespace

OptionSearch::OptionSearch(const Catalog &catalog, const Translation &translation)
{
    const Translation english;
    m_entries.reserve(catalog.options.size());
    for (const Page &page : catalog.pages) {
        for (const Section &section : page.sections) {
            for (const std::size_t index : section.options) {
                const Option &option = catalog.options[index];
                const NodeTexts own = nodeTexts(option.value, option.id, translation);
                const NodeTexts inEnglish = nodeTexts(option.value, option.id, english);
                // No word has a line break, so none matches across two texts.
                QStringList texts{folded(own.title), folded(inEnglish.title)};
                const QString titles = texts.join(u'\n');
                texts << folded(own.description) << folded(inEnglish.description);
                for (const std::string_view word : searchWords(option, translation)) {
                    texts << folded(word);
                }
                m_entries.push_back({
                    .option = index,
                    .titles = titles,
                    .texts = texts.join(u'\n'),
                });
            }
        }
    }
}

std::vector<std::size_t> OptionSearch::find(std::string_view text) const
{
    const QStringList words = folded(text).split(u' ', Qt::SkipEmptyParts);
    if (words.isEmpty()) {
        return {};
    }
    const auto hasEveryWord = [&words](const QString &texts) {
        return std::ranges::all_of(words,
                                   [&texts](const QString &word) { return texts.contains(word); });
    };
    std::vector<std::size_t> found;
    std::vector<std::size_t> notByTitle;
    for (const Entry &entry : m_entries) {
        if (hasEveryWord(entry.titles)) {
            found.push_back(entry.option);
        } else if (hasEveryWord(entry.texts)) {
            notByTitle.push_back(entry.option);
        }
    }
    found.insert(found.end(), notByTitle.begin(), notByTitle.end());
    return found;
}

} // namespace hyprconfig::core::schema

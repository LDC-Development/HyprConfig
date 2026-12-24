#pragma once

#include "core/schemacatalog.h"
#include "core/schematranslation.h"

#include <cstddef>
#include <QString>
#include <string_view>
#include <vector>

// Finding options by their texts and ids (docs/contracts/ui-bridge.md §5.3, "Search").
namespace hyprconfig::core::schema {

// Searches the options of one catalog: their titles, descriptions and search words, translated and
// in English, and their ids. It keeps its own copy of all that, ready to compare.
class OptionSearch
{
  public:
    OptionSearch(const Catalog &catalog, const Translation &translation);

    // The options that have every word of `text`, as indexes in Catalog::options. Those with every
    // word in the title come first, then those with every word in their texts, and last those that
    // need their id for a word. Each group is in the order of the pages. A word matches inside a
    // longer one, case and accents make no difference, and a `:` counts as a `.`. Without a word,
    // nothing matches.
    //
    // Options that the installed version does not have are found too: the caller leaves them out.
    [[nodiscard]] std::vector<std::size_t> find(std::string_view text) const;

  private:
    struct Entry
    {
        std::size_t option;
        QString titles;
        QString texts; // all of them, the titles included
        QString textsAndId;
    };
    std::vector<Entry> m_entries; // in the order of the pages
};

} // namespace hyprconfig::core::schema

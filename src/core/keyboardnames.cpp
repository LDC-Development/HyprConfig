#include "core/keyboardnames.h"

#include "core/scalarcheck.h"

#include <algorithm>
#include <clocale>
#include <cstddef>
#include <functional>
#include <libintl.h>
#include <locale.h> // NOLINT(modernize-deprecated-headers): newlocale() is only here
#include <map>
#include <memory>
#include <QCollator>
#include <QLocale>
#include <QString>
#include <utility>
#include <xkbcommon/xkbregistry.h>

namespace hyprconfig::core {

namespace {

// The name of xkeyboard-config's own translations.
constexpr const char *kTexts = "xkeyboard-config";

constexpr std::size_t kMaxNameLength = 256;

struct Unref
{
    void operator()(rxkb_context *context) const { rxkb_context_unref(context); }
};

QLocale localeOf(std::string_view language)
{
    return language.empty() ? QLocale(QLocale::English)
                            : QLocale(QString::fromUtf8(language.data(),
                                                        static_cast<qsizetype>(language.size())));
}

// Gives the names in one language while it lives. gettext takes the language from the locale of the
// thread, which this changes and puts back.
class Translation
{
  public:
    explicit Translation(const QLocale &language)
    {
        if (language.language() == QLocale::English) {
            return; // what the list itself has
        }
        const std::string name = language.name().toStdString() + ".UTF-8";
        m_locale = ::newlocale(LC_MESSAGES_MASK, name.c_str(), nullptr);
        if (m_locale != nullptr) { // the system has that language
            ::bind_textdomain_codeset(kTexts, "UTF-8");
            m_before = ::uselocale(m_locale);
        }
    }
    ~Translation()
    {
        if (m_locale != nullptr) {
            ::uselocale(m_before);
            ::freelocale(m_locale);
        }
    }
    Translation(const Translation &) = delete;
    Translation &operator=(const Translation &) = delete;
    Translation(Translation &&) = delete;
    Translation &operator=(Translation &&) = delete;

    // The name of `code`, whose description in English is `text`.
    [[nodiscard]] std::string nameOf(const char *text, std::string_view code) const
    {
        if (text == nullptr || *text == '\0') {
            return std::string(code);
        }
        const std::string_view name = m_locale != nullptr ? ::dgettext(kTexts, text) : text;
        return std::string(schema::isLine(name, kMaxNameLength) ? name : code);
    }

  private:
    locale_t m_locale = nullptr;
    locale_t m_before = nullptr;
};

// In the order of the names, as people of that language expect it.
template <typename Named> void sortByName(std::vector<Named> &all, const QCollator &order)
{
    std::ranges::stable_sort(all, [&order](const Named &a, const Named &b) {
        return order.compare(QString::fromStdString(a.name), QString::fromStdString(b.name)) < 0;
    });
}

// Whether a value of `format` can have `code` as one of its codes.
bool isCode(const char *code, schema::Format format)
{
    const std::string_view text = code != nullptr ? code : "";
    return !text.empty() && text.find(',') == std::string_view::npos &&
           schema::matchesFormat(text, format, false);
}

// The library gives a layout once, and its variants after it.
std::vector<KeyboardLayout> readLayouts(rxkb_context *context, const Translation &translation)
{
    std::vector<KeyboardLayout> layouts;
    std::map<std::string, std::size_t, std::less<>> places; // in `layouts`, by code
    for (rxkb_layout *one = rxkb_layout_first(context); one != nullptr;
         one = rxkb_layout_next(one)) {
        const char *code = rxkb_layout_get_name(one);
        const char *variant = rxkb_layout_get_variant(one);
        const char *text = rxkb_layout_get_description(one);
        if (!isCode(code, schema::Format::XkbLayouts)) {
            continue;
        }
        if (variant == nullptr) {
            places.emplace(code, layouts.size());
            layouts.push_back(
                {.code = code, .name = translation.nameOf(text, code), .variants = {}});
        } else if (const auto at = places.find(code);
                   at != places.end() && isCode(variant, schema::Format::XkbVariants)) {
            layouts[at->second].variants.push_back(
                {.code = variant, .name = translation.nameOf(text, variant)});
        }
    }
    return layouts;
}

std::vector<KeyboardOptionGroup> readOptions(rxkb_context *context, const Translation &translation)
{
    std::vector<KeyboardOptionGroup> groups;
    for (rxkb_option_group *group = rxkb_option_group_first(context); group != nullptr;
         group = rxkb_option_group_next(group)) {
        const char *code = rxkb_option_group_get_name(group);
        KeyboardOptionGroup found;
        found.name = translation.nameOf(rxkb_option_group_get_description(group),
                                        code != nullptr ? code : "");
        found.several = rxkb_option_group_allows_multiple(group);
        for (rxkb_option *one = rxkb_option_first(group); one != nullptr;
             one = rxkb_option_next(one)) {
            const char *option = rxkb_option_get_name(one);
            if (isCode(option, schema::Format::XkbOptions)) {
                const char *text = rxkb_option_get_description(one);
                found.options.push_back({.code = option, .name = translation.nameOf(text, option)});
            }
        }
        if (!found.options.empty()) {
            groups.push_back(std::move(found));
        }
    }
    return groups;
}

} // namespace

std::vector<std::filesystem::path> keyboardFolders()
{
    return {"/etc/xkb", HYPRCONFIG_XKB_FOLDER};
}

KeyboardNames readKeyboardNames(const std::vector<std::filesystem::path> &folders,
                                std::string_view language)
{
    const std::unique_ptr<rxkb_context, Unref> context(
        rxkb_context_new(RXKB_CONTEXT_NO_DEFAULT_INCLUDES));
    if (context == nullptr) {
        return {};
    }
    for (const std::filesystem::path &folder : folders) {
        rxkb_context_include_path_append(context.get(), folder.c_str()); // skips a missing one
    }
    if (!rxkb_context_parse_default_ruleset(context.get())) {
        return {};
    }
    const QLocale locale = localeOf(language);
    KeyboardNames names;
    {
        const Translation translation(locale);
        names.layouts = readLayouts(context.get(), translation);
        names.options = readOptions(context.get(), translation);
    }
    const QCollator order(locale);
    sortByName(names.layouts, order);
    for (KeyboardLayout &layout : names.layouts) {
        sortByName(layout.variants, order);
    }
    sortByName(names.options, order);
    for (KeyboardOptionGroup &group : names.options) {
        sortByName(group.options, order);
    }
    return names;
}

} // namespace hyprconfig::core

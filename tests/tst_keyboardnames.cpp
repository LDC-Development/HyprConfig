#include "core/keyboardnames.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <libintl.h>
#include <locale.h> // NOLINT(modernize-deprecated-headers): newlocale() is only here
#include <memory>
#include <QTemporaryDir>
#include <QTest>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

// The names of the keyboard layouts that the system knows (docs/contracts/ui-bridge.md §4.1), from
// lists written here, in the format of xkeyboard-config, and from the one of this system.

namespace fs = std::filesystem;

using hyprconfig::core::KeyboardChoice;
using hyprconfig::core::keyboardFolders;
using hyprconfig::core::KeyboardLayout;
using hyprconfig::core::KeyboardNames;
using hyprconfig::core::KeyboardOptionGroup;
using hyprconfig::core::readKeyboardNames;

namespace {

using Choices = std::vector<KeyboardChoice>;
using Texts = std::vector<std::pair<std::string, std::string>>;

std::string item(const std::string &code, const std::string &name)
{
    return "<configItem><name>" + code + "</name>" +
           (name.empty() ? "" : "<description>" + name + "</description>") + "</configItem>";
}

std::string layout(const std::string &code, const std::string &name, const Texts &variants = {})
{
    std::string text = "<layout>" + item(code, name) + "<variantList>";
    for (const auto &[variant, variantName] : variants) {
        text += "<variant>" + item(variant, variantName) + "</variant>";
    }
    return text + "</variantList></layout>";
}

std::string group(const std::string &code, const std::string &name, bool several,
                  const Texts &options)
{
    std::string text = std::string("<group allowMultipleSelection=\"") +
                       (several ? "true" : "false") + "\">" + item(code, name);
    for (const auto &[option, optionName] : options) {
        text += "<option>" + item(option, optionName) + "</option>";
    }
    return text + "</group>";
}

std::string list(const std::string &layouts, const std::string &options = "")
{
    return R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE xkbConfigRegistry SYSTEM "xkb.dtd">
<xkbConfigRegistry version="1.1"><layoutList>)" +
           layouts + "</layoutList><optionList>" + options + "</optionList></xkbConfigRegistry>\n";
}

std::vector<std::string> codes(const std::vector<KeyboardLayout> &layouts)
{
    std::vector<std::string> all;
    all.reserve(layouts.size());
    for (const KeyboardLayout &one : layouts) {
        all.push_back(one.code);
    }
    return all;
}

struct Free
{
    void operator()(locale_t locale) const { ::freelocale(locale); }
};

// Whether this system can give texts in that language.
bool systemHas(const char *language)
{
    const std::string name = std::string(language) + ".UTF-8";
    const std::unique_ptr<std::remove_pointer_t<locale_t>, Free> found(
        ::newlocale(LC_MESSAGES_MASK, name.c_str(), nullptr));
    return found != nullptr;
}

// Translations as gettext reads them, a .mo file: the texts in English, in the order of their
// bytes, and the others.
std::string translations(Texts texts)
{
    texts.emplace_back("", "Content-Type: text/plain; charset=UTF-8\n");
    std::ranges::sort(texts);
    const auto count = static_cast<std::uint32_t>(texts.size());
    constexpr std::uint32_t kHeader = 28;
    constexpr std::uint32_t kEntry = 8;
    std::vector<std::uint32_t> numbers{
        0x950412de, 0, count, kHeader, kHeader + (count * kEntry), 0, 0,
    };
    std::string bytes;
    const auto add = [&](const std::string &text) {
        numbers.push_back(static_cast<std::uint32_t>(text.size()));
        numbers.push_back(
            static_cast<std::uint32_t>(kHeader + (2 * count * kEntry) + bytes.size()));
        bytes += text + '\0';
    };
    for (const auto &[english, other] : texts) {
        add(english);
    }
    for (const auto &[english, other] : texts) {
        add(other);
    }
    std::string file(numbers.size() * sizeof(std::uint32_t), '\0');
    std::memcpy(file.data(), numbers.data(), file.size());
    return file + bytes;
}

class TestKeyboardNames : public QObject
{
    Q_OBJECT

  private:
    std::unique_ptr<QTemporaryDir> m_folder;

    [[nodiscard]] fs::path folder(const char *name) const
    {
        return fs::path(m_folder->path().toStdString()) / name;
    }

    static void put(const fs::path &file, const std::string &content)
    {
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << content;
    }

    // What the app finds in a list with that content.
    [[nodiscard]] KeyboardNames read(const std::string &content,
                                     std::string_view language = {}) const
    {
        put(folder("system") / "rules" / "evdev.xml", content);
        return readKeyboardNames({folder("system")}, language);
    }

  private slots:
    void init()
    {
        m_folder = std::make_unique<QTemporaryDir>();
        QVERIFY(m_folder->isValid());
    }

    // In the order of the names, not of the codes nor of the file.
    void layoutsAndOptions()
    {
        const KeyboardNames names = read(list(
            layout("us", "English (US)",
                   {{"intl", "English (US, intl.)"}, {"dvorak", "English (Dvorak)"}}) +
                layout("br", "Portuguese (Brazil)") + layout("de", "German"),
            group("grp", "Switching to another layout", true,
                  {{"grp:win_space_toggle", "Win+Space"}, {"grp:alt_shift_toggle", "Alt+Shift"}}) +
                group("caps", "Caps Lock behavior", false, {{"caps:escape", "Another Esc"}})));

        KeyboardNames expected;
        expected.layouts = {
            {
                .code = "us",
                .name = "English (US)",
                .variants =
                    {
                        {.code = "dvorak", .name = "English (Dvorak)"},
                        {.code = "intl", .name = "English (US, intl.)"},
                    },
            },
            {.code = "de", .name = "German", .variants = {}},
            {.code = "br", .name = "Portuguese (Brazil)", .variants = {}},
        };
        expected.options = {
            {
                .name = "Caps Lock behavior",
                .several = false,
                .options = {{.code = "caps:escape", .name = "Another Esc"}},
            },
            {
                .name = "Switching to another layout",
                .several = true,
                .options =
                    {
                        {.code = "grp:alt_shift_toggle", .name = "Alt+Shift"},
                        {.code = "grp:win_space_toggle", .name = "Win+Space"},
                    },
            },
        };
        QVERIFY(names == expected);
    }

    // The code, when there is no name to show. The list is text that the app did not write.
    void namesThatAreOdd()
    {
        const auto nameOf = [this](const std::string &name) {
            const KeyboardNames names = read(list(layout("br", name)));
            return names.layouts.size() == 1 ? names.layouts.front().name : "no layout";
        };
        QCOMPARE(nameOf(""), "br");
        QCOMPARE(nameOf("two\nlines"), "br");
        QCOMPARE(nameOf(std::string(257, 'a')), "br");
        QCOMPARE(nameOf(std::string(256, 'a')), std::string(256, 'a'));
        QCOMPARE(nameOf("&lt;b&gt;a&lt;/b&gt;"), "<b>a</b>"); // the UI shows it as plain text
    }

    // No value could hold them.
    void codesThatAreOdd()
    {
        const KeyboardNames names = read(
            list(layout("us(intl)", "A", {{"b", "B"}}) + layout("us,br", "C") + layout("a b", "D") +
                     layout("us", "E", {{"a,b", "F"}, {"a b", "G"}, {"ok", "H"}}),
                 group("x", "I", false, {{"x:a,x:b", "J"}, {"x:a b", "K"}}) +
                     group("y", "L", false, {{"y:a+b.c", "M"}, {"y:/x", "N"}})));
        QCOMPARE(codes(names.layouts), std::vector<std::string>{"us"});
        QVERIFY(names.layouts.front().variants == (Choices{{.code = "ok", .name = "H"}}));
        QCOMPARE(names.options.size(), 1U); // the other group has nothing left
        QVERIFY(names.options.front().options == (Choices{{.code = "y:a+b.c", .name = "M"}}));
    }

    // What the administrator added goes together with what the system has.
    void twoFolders()
    {
        put(folder("extra") / "rules" / "evdev.xml",
            list(layout("us", "Another name", {{"mine", "Mine"}}) + layout("own", "Our own")));
        put(folder("system") / "rules" / "evdev.xml",
            list(layout("us", "English (US)", {{"intl", "Intl."}})));
        const KeyboardNames names =
            readKeyboardNames({folder("extra"), folder("system"), folder("none")}, {});
        QCOMPARE(codes(names.layouts), (std::vector<std::string>{"us", "own"}));
        QCOMPARE(names.layouts.front().name, "English (US)");
        QVERIFY(names.layouts.front().variants ==
                (Choices{{.code = "intl", .name = "Intl."}, {.code = "mine", .name = "Mine"}}));
    }

    void noList_data()
    {
        QTest::addColumn<QByteArray>("content");
        QTest::newRow("empty") << QByteArray("");
        QTest::newRow("no XML") << QByteArray("br\n");
        QTest::newRow("cut") << QByteArray::fromStdString(list(layout("us", "A"))).chopped(30);
        QTest::newRow("something else") << QByteArray("<html/>");
        QTest::newRow("nothing in it") << QByteArray::fromStdString(list(""));
    }

    void noList()
    {
        QFETCH(const QByteArray, content);
        QVERIFY(read(content.toStdString()) == KeyboardNames());
    }

    void noFolder()
    {
        QVERIFY(readKeyboardNames({}, {}) == KeyboardNames());
        QVERIFY(readKeyboardNames({folder("none")}, "pt_BR") == KeyboardNames());
        fs::create_directories(folder("empty"));
        QVERIFY(readKeyboardNames({folder("empty")}, {}) == KeyboardNames());
    }

    // The names come in the language of the app, whatever the locale of the program is.
    void inAnotherLanguage()
    {
        constexpr auto candidates = std::to_array({"pt_BR", "pt_PT", "de_DE", "fr_FR", "es_ES"});
        const auto *const language = std::ranges::find_if(candidates, systemHas);
        if (language == candidates.end()) {
            QSKIP("This system can't give texts in any language but English.");
        }
        put(folder("texts") / *language / "LC_MESSAGES" / "xkeyboard-config.mo",
            translations({{"Arabic", "Árabe"}, {"Bulgarian", "Búlgaro"}, {"German", "a\nb"}}));
        ::bindtextdomain("xkeyboard-config", folder("texts").c_str());
        locale_t const before = ::uselocale(nullptr);

        const std::string content = list(layout("bg", "Bulgarian") + layout("ara", "Arabic") +
                                         layout("de", "German") + layout("cz", "Czech"));
        const auto names = [this, &content](std::string_view wanted) {
            std::vector<std::string> all;
            for (const KeyboardLayout &one : read(content, wanted).layouts) {
                all.push_back(one.name);
            }
            return all;
        };
        // An accent does not put a name at the end. The one without a translation is in English.
        QCOMPARE(names(*language), (std::vector<std::string>{"Árabe", "Búlgaro", "Czech", "de"}));
        QVERIFY(::uselocale(nullptr) == before);
        const std::vector<std::string> english{"Arabic", "Bulgarian", "Czech", "German"};
        QCOMPARE(names(""), english);
        QCOMPARE(names("en_GB"), english);
        QCOMPARE(names("xx_YY"), english);
    }

    // The real list, which comes with every system that has libxkbregistry.
    void theListOfThisSystem()
    {
        const KeyboardNames names = readKeyboardNames(keyboardFolders(), {});
        const auto br = std::ranges::find(names.layouts, "br", &KeyboardLayout::code);
        QVERIFY(br != names.layouts.end());
        QCOMPARE(br->name, "Portuguese (Brazil)");
        QVERIFY(std::ranges::find(br->variants, "nodeadkeys", &KeyboardChoice::code) !=
                br->variants.end());
        QVERIFY(std::ranges::any_of(names.options, [](const KeyboardOptionGroup &one) {
            return std::ranges::find(one.options, "grp:alt_shift_toggle", &KeyboardChoice::code) !=
                   one.options.end();
        }));
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestKeyboardNames)

#include "tst_keyboardnames.moc"

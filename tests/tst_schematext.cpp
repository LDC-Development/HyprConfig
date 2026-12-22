// Tests for the rules of schema texts (core/schematext.h).
//
// Each rule of the contract's §10 gets its own examples, the edges of the limits, and the texts
// that come close but are fine (`a < b`, a word that ends in `www`). Every code point up to U+FFFF
// is tried in every kind of text, so nothing outside the lists is refused.

#include "core/schematext.h"

#include <array>
#include <cstddef>
#include <optional>
#include <QByteArray>
#include <QChar>
#include <QString>
#include <QTest>
#include <string>
#include <string_view>

using namespace hyprconfig::core::schema;
using namespace std::string_view_literals;

namespace {

constexpr auto kKinds =
    std::to_array<TextKind>({TextKind::Title, TextKind::Description, TextKind::SearchWord});

QByteArray show(std::string_view text)
{
    return QByteArray(text.data(), static_cast<qsizetype>(text.size())).toPercentEncoding();
}

std::string utf8(char32_t c)
{
    return QString::fromUcs4(&c, 1).toStdString();
}

std::string repeated(std::string_view text, std::size_t count)
{
    std::string result;
    for (std::size_t i = 0; i < count; ++i) {
        result += text;
    }
    return result;
}

std::size_t limitOf(TextKind kind)
{
    switch (kind) {
    case TextKind::Title:
        return 80;
    case TextKind::Description:
        return 1000;
    case TextKind::SearchWord:
        return 32;
    }
    return 0;
}

class TestSchemaText : public QObject
{
    Q_OBJECT

  private slots:
    void plainTexts();
    void lengths();
    void newlines();
    void links();
    void markup();
    void everyCodePoint();
    void notUtf8();
    void firstProblem();
};

} // namespace

void TestSchemaText::plainTexts()
{
    for (const std::string_view text : {
             ""sv,
             "Panel height"sv,
             "Altura do painel, em pixels (½ é \"meio\")"sv,
             "パネル 😀"sv,
             "50% & up; $HOME {x} [y] \\ `z` 'w'"sv,
         }) {
        QVERIFY2(!checkText(text, TextKind::Title), show(text).constData());
        QVERIFY2(!checkText(text, TextKind::Description), show(text).constData());
    }
}

// Lengths are in code points: neither bytes nor UTF-16 units (§2).
void TestSchemaText::lengths()
{
    for (const TextKind kind : kKinds) {
        const std::size_t limit = limitOf(kind);
        for (const std::string_view one : {"x"sv, "é"sv, "😀"sv}) {
            QCOMPARE(checkText(repeated(one, limit), kind), std::nullopt);
            QCOMPARE(checkText(repeated(one, limit + 1), kind), TextProblem::TooLong);
        }
    }
}

void TestSchemaText::newlines()
{
    QCOMPARE(checkText("a\nb", TextKind::Description), std::nullopt);
    QCOMPARE(checkText("a\nb", TextKind::Title), TextProblem::ControlCharacter);
    QCOMPARE(checkText("a\nb", TextKind::SearchWord), TextProblem::ControlCharacter);
    QCOMPARE(checkText("a\r\nb", TextKind::Description), TextProblem::ControlCharacter);
    QCOMPARE(checkText("a\0b"sv, TextKind::Description), TextProblem::ControlCharacter);
}

void TestSchemaText::links()
{
    for (const std::string_view text : {
             "https://x"sv,
             "see file:///etc"sv,
             "Z://"sv,
             "1a://x"sv,
             "a ://b c://d"sv, // the second one
             "www."sv,
             "www.example"sv,
             "see www.example"sv,
             "(www.example"sv,
             "éwww.example"sv, // é is not an ASCII letter
             "_www.x"sv,
             "xwww.y www.z"sv, // the second one
             "wwww. www.x"sv,
         }) {
        for (const TextKind kind : kKinds) {
            QVERIFY2(checkText(text, kind) == TextProblem::Link, show(text).constData());
        }
    }
    for (const std::string_view text : {
             "a ://b"sv,
             "://"sv,
             "1://x"sv,
             "é://x"sv,
             "a:/b //c a: //d"sv,
             "xwww.y"sv,
             "9www.y"sv,
             "wwww.y"sv,
             "www"sv,
             "www x."sv,
             "WWW.x"sv, // the contract lists only `www.`
         }) {
        for (const TextKind kind : kKinds) {
            QVERIFY2(!checkText(text, kind), show(text).constData());
        }
    }
}

void TestSchemaText::markup()
{
    for (const std::string_view text :
         {"<b>"sv, "a<B"sv, "</b"sv, "<!--"sv, "<?xml"sv, "a < b <i"sv, "<<a"sv}) {
        for (const TextKind kind : kKinds) {
            QVERIFY2(checkText(text, kind) == TextProblem::Markup, show(text).constData());
        }
    }
    for (const std::string_view text :
         {"a < b"sv, "a <3"sv, "<"sv, "a<"sv, "<<"sv, "<é"sv, "<\"a"sv, "a > b"sv, "&lt;b"sv}) {
        for (const TextKind kind : kKinds) {
            QVERIFY2(!checkText(text, kind), show(text).constData());
        }
    }
}

void TestSchemaText::everyCodePoint()
{
    for (char32_t c = 0; c <= 0xFFFF; ++c) {
        if (QChar::isSurrogate(c)) {
            continue;
        }
        const std::string text = "a" + utf8(c) + "b";
        const bool control = QChar::category(c) == QChar::Other_Control;
        const bool bidi = (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069);
        for (const TextKind kind : kKinds) {
            std::optional<TextProblem> expected;
            if (control && (c != U'\n' || kind != TextKind::Description)) {
                expected = TextProblem::ControlCharacter;
            } else if (c == U'<') {
                expected = TextProblem::Markup;
            } else if (bidi) {
                expected = TextProblem::BidiControl;
            }
            QVERIFY2(checkText(text, kind) == expected, show(text).constData());
        }
    }
}

void TestSchemaText::notUtf8()
{
    for (const std::string_view text : {"\xff"sv, "a\xc3"sv, "\xed\xa0\x80"sv, "\xc0\xaf"sv}) {
        for (const TextKind kind : kKinds) {
            QCOMPARE(checkText(text, kind), TextProblem::NotUtf8);
        }
    }
}

// With several problems, the first of the enum.
void TestSchemaText::firstProblem()
{
    const std::string everything = "\xe2\x80\xae<b>https://x\t"; // NOLINT(misc-misleading-bidi*)
    QCOMPARE(checkText(everything + repeated("x", 80) + "\xff", TextKind::Title),
             TextProblem::NotUtf8);
    QCOMPARE(checkText(everything + repeated("x", 80), TextKind::Title), TextProblem::TooLong);
    QCOMPARE(checkText(everything, TextKind::Title), TextProblem::ControlCharacter);
    QCOMPARE(checkText("<b>https://x", TextKind::Title), TextProblem::Link);
}

QTEST_GUILESS_MAIN(TestSchemaText)
#include "tst_schematext.moc"

// Game text to UTF-8, on byte strings taken from the game's own data files. Shift-JIS pairs are decoded with the
// host's iconv (code page 932), as the client build decodes them with Windows'.
#include <iconv.h>

#include <cstring>
#include <vector>

#include "check.h"
#include "core/text.h"

using namespace bootleg;

namespace {

uint32_t cp932(uint8_t lead, uint8_t trail) {
    static iconv_t cd = iconv_open("UTF-32LE", "CP932");
    char in[2] = {char(lead), char(trail)};
    uint32_t cp = 0;
    char* ip = in;
    char* op = reinterpret_cast<char*>(&cp);
    size_t il = 2, ol = 4;
    if (cd == iconv_t(-1) || iconv(cd, &ip, &il, &op, &ol) == size_t(-1)) cp = 0;
    iconv(cd, nullptr, nullptr, nullptr, nullptr);
    return cp;
}

std::string utf8(std::string_view s) { return game_text_utf8(s, cp932); }

} // namespace

TEST(text_ascii_and_controls) {
    CHECK_EQ(utf8("I'd love to."), std::string("I'd love to."));
    CHECK_EQ(utf8(std::string_view("a\x01"
                                   "b\x7f"
                                   "c",
                                   5)),
             std::string("abc"));
}

TEST(text_european_row) {
    // German and French choices from the game's data files.
    CHECK_EQ(utf8("Ich \x85\xdb"
                  "berlege es mir noch einmal."),
             std::string("Ich überlege es mir noch einmal."));
    CHECK_EQ(utf8("Position \x85\xc3"
                  "ndern."),
             std::string("Position ändern."));
    CHECK_EQ(utf8("Revoir l'\x85\xc8v\x85\xc8nement."), std::string("Revoir l'événement."));
    CHECK_EQ(utf8("Encore une fois, s'il vous pla\x85\xcdt."), std::string("Encore une fois, s'il vous plaît."));
    CHECK_EQ(utf8("gro\x85\xbe"
                  "en \x85\xa3u\x85\xbe"
                  "ere"),
             std::string("großen Äußere"));
    CHECK_EQ(utf8("\x85\x44Ingrid die Unbarmherzige\x85S?"), std::string("„Ingrid die Unbarmherzige“?"));
    CHECK_EQ(utf8("Man\x85\\uvrer"), std::string("Manœuvrer"));
}

TEST(text_english_quotes_and_symbols) {
    CHECK_EQ(utf8("\x87\xb2Serpent Generals.\x87\xb3"), std::string("“Serpent Generals.”"));
    CHECK_EQ(utf8("Level restriction: \x81\x87."), std::string("Level restriction: ∞."));
    CHECK_EQ(utf8("Bossroom A!\x81\x9a"), std::string("Bossroom A!★"));
}

TEST(text_japanese) {
    // A choice in the English client's data: "どうする？" with rows "変更しない", "Mog House".
    CHECK_EQ(utf8("\x82\xc7\x82\xa4\x82\xb7\x82\xe9\x81H"), std::string("どうする？"));
    CHECK_EQ(utf8("\x95\xcf\x8dX\x82\xb5\x82\xc8\x82\xa2"), std::string("変更しない"));
    CHECK_EQ(utf8("\xb1\xb2"), std::string("ｱｲ"));
}

TEST(text_unknown) {
    // The element icons (lead 0xEF, trail below 0x40) have no Unicode character; a lone lead byte neither.
    CHECK_EQ(utf8("[\xef\x1f/\xef ]"), std::string("[\xEF\xBF\xBD/\xEF\xBF\xBD]"));
    CHECK_EQ(utf8("a\x81"), std::string("a\xEF\xBF\xBD"));
}

// Event messages as the game's message files hold them (Bastok Markets 7416 and 7425, Southern San d'Oria 15622).
TEST(text_timed_message_closes_by_itself) {
    using namespace std::string_view_literals;
    CHECK(closes_by_itself("In the Gustaberg Mountains of\x07Southern Quon lies the industrial Republic of Bastok.\x7f"
                           "4\x05\x00\x07"sv));
    CHECK(!closes_by_itself("Hey, Gwill!\x07Is it true? You really saw Captain Volker!?\x7f"
                            "1\x00\x07"sv));
    CHECK(!closes_by_itself("I, Gondebaud, am an esteemed member of the storied Jeuno Institute.\x7f"
                            "1\x00\x07"sv));
    // A short timed pause, then the prompt (Ghelsba Outpost 7701; every message with both codes has them this way).
    CHECK(!closes_by_itself("Your time in the battlefield is up!\x07Now exiting...\x7f"
                            "4\x01\x7f"
                            "1\x00\x07"sv));
    // No code at all: the message state decides, as before.
    CHECK(!closes_by_itself("Plain."sv));
    CHECK(!closes_by_itself(""sv));
}

// A loaded event message file with three messages: length word, offsets from the end of it, texts.
TEST(text_event_message_span) {
    const std::string texts[] = {std::string("A.\x7f"
                                             "1\x00\x07",
                                             6),
                                 std::string("Bb.\x7f"
                                             "4\x05\x00\x07",
                                             8),
                                 "C"};
    std::vector<uint32_t> words = {0, 3 * 4}; // length (filled in below), first offset
    uint32_t at = 3 * 4;
    std::string body;
    for (int i = 0; i < 3; ++i) {
        if (i) words.push_back(at);
        body += texts[i];
        at += uint32_t(texts[i].size());
    }
    std::string file(words.size() * 4, '\0');
    std::memcpy(file.data(), words.data(), file.size());
    file += body;
    const uint32_t size = uint32_t(file.size());
    std::memcpy(file.data(), &size, 4);
    auto word = [&](uint32_t a) -> std::optional<uint32_t> {
        if (a + 4 > file.size()) return std::nullopt;
        uint32_t v;
        std::memcpy(&v, file.data() + a, 4);
        return v;
    };
    // The client's own bound, (first - 4) / 4, lets it reach the last message (number 2 here).
    uint32_t from = 0, to = 0;
    std::vector<std::string> got;
    for (int64_t n = 0; n < 3; ++n) {
        CHECK(event_message_span(word, n, from, to));
        got.push_back(file.substr(4 + from, to - from));
    }
    CHECK_EQ(got[0], texts[0]);
    CHECK_EQ(got[1], texts[1]);
    CHECK_EQ(got[2], texts[2]);
    CHECK(!closes_by_itself(got[0]));
    CHECK(closes_by_itself(got[1]));
    CHECK(!event_message_span(word, 3, from, to));
    CHECK(!event_message_span(word, -1, from, to));
    // The length word with the flag the files on disk carry.
    const uint32_t flagged = size | 0x10000000;
    std::memcpy(file.data(), &flagged, 4);
    CHECK(event_message_span(word, 2, from, to));
    CHECK_EQ(file.substr(4 + from, to - from), texts[2]);
    // A file that can't be read.
    CHECK(!event_message_span([](uint32_t) { return std::optional<uint32_t>(); }, 0, from, to));
}

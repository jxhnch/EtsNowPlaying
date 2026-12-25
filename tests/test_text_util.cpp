#include "test.h"
#include "text_util.h"

using namespace ep;

TEST(text_key_ignores_case_and_punctuation) {
    CHECK(NormalizeKey(L"AC/DC - T.N.T.") == L"acdctnt");
}

TEST(text_key_folds_latin_accents) {
    CHECK(NormalizeKey(L"\u0130brahim Tatl\u0131ses") == NormalizeKey(L"IBRAHIM TATLISES"));
    CHECK(NormalizeKey(L"Beyonc\u00e9 \u00c7a\u011fla M\u00f8 \u0141ona") == L"beyoncecaglamolona");
    CHECK(NormalizeKey(L"Cafe\u0301") == L"cafe");
}

TEST(text_key_keeps_other_scripts) {
    CHECK(NormalizeKey(L"\u0439") != NormalizeKey(L"\u0438"));
    CHECK(NormalizeKey(L"\u304c") != NormalizeKey(L"\u304b"));
}

TEST(text_store_country) {
    CHECK(StoreCountry("de") == "DE");
    CHECK(StoreCountry("SR") == "RS");
    CHECK(StoreCountry("UK") == "GB");
    CHECK(StoreCountry("EN").empty());
    CHECK(StoreCountry("INT").empty());
    CHECK(StoreCountry("").empty());
}

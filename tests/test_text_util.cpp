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

TEST(text_url_with_query_or_login_is_not_sent_on) {
    CHECK(UrlCarriesSecrets("http://a.example/live?skey=1"));
    CHECK(UrlCarriesSecrets("http://user:pw@a.example/live"));
    CHECK(!UrlCarriesSecrets("http://a.example:8000/live.mp3"));
}

TEST(text_log_masks_queries_and_logins) {
    CHECK(RedactForLog("path='/s.mp3?skey=abc&sABC=1' icy=1") == "path='/s.mp3?***' icy=1");
    CHECK(RedactForLog("GET /a?k=1 HTTP/1.1\\r\\nHost: x") == "GET /a?*** HTTP/1.1\\r\\nHost: x");
    CHECK(RedactForLog("location='http://me:pw@x.example/a'") == "location='http://***@x.example/a'");
    CHECK(RedactForLog("station=? (none)") == "station=? (none)");
    CHECK(RedactForLog("http://x.example/a@b") == "http://x.example/a@b");
}

TEST(text_log_masks_headers) {
    CHECK(RedactForLog("A: 1\\r\\nAuthorization: Basic Zm9v\\r\\nB: 2") == "A: 1\\r\\nAuthorization: ***\\r\\nB: 2");
    CHECK(RedactForLog("Set-Cookie: id=5; path=/\r\nB: 2") == "Set-Cookie: ***\r\nB: 2");
}

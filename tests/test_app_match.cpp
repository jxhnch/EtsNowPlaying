#include "app_match.h"
#include "test.h"

using namespace ep;

TEST(match_desktop_exe) {
    CHECK(AudioSessionMatchesApp("Spotify.exe", "C:\\Users\\me\\AppData\\Roaming\\Spotify\\Spotify.exe", ""));
    CHECK(AudioSessionMatchesApp("spotify.exe", "C:\\X\\SPOTIFY.EXE", ""));
    CHECK(!AudioSessionMatchesApp("Spotify.exe", "C:\\X\\SpotifyWebHelper.exe", ""));
    CHECK(!AudioSessionMatchesApp("Spotify.exe", "C:\\Games\\eurotrucks2.exe", ""));
}

TEST(match_store_app) {
    const std::string id = "SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify";
    CHECK(AudioSessionMatchesApp(id, "C:\\Program Files\\WindowsApps\\SpotifyAB.SpotifyMusic_1.250.0.0_x64__zpdnekdrzrea0\\Spotify.exe", ""));
    CHECK(!AudioSessionMatchesApp(id, "C:\\Program Files\\WindowsApps\\SpotifyAB.SpotifyMusic_1.250.0.0_x64__otherpublisher\\Spotify.exe", ""));
    CHECK(!AudioSessionMatchesApp(id, "C:\\Users\\me\\AppData\\Roaming\\Spotify\\Spotify.exe", ""));
    // The process' own AUMID, when Windows tells it, is the exact answer.
    CHECK(AudioSessionMatchesApp(id, "C:\\Whatever\\host.exe", "spotifyab.spotifymusic_zpdnekdrzrea0!spotify"));
    CHECK(AudioSessionMatchesApp("AppleInc.AppleMusicWin_nzyj5cx40ttqa!App",
                                 "C:\\Program Files\\WindowsApps\\AppleInc.AppleMusicWin_1.0.0.0_x64__nzyj5cx40ttqa\\AppleMusic.exe", ""));
}

TEST(match_plain_name) {
    CHECK(AudioSessionMatchesApp("Chrome", "C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe", ""));
    CHECK(AudioSessionMatchesApp("MSEdge", "C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe", ""));
    CHECK(!AudioSessionMatchesApp("Chrome", "C:\\X\\chromedriver.exe", ""));
}

TEST(match_rejects_empty_and_malformed) {
    CHECK(!AudioSessionMatchesApp("", "C:\\X\\Spotify.exe", ""));
    CHECK(!AudioSessionMatchesApp("Spotify.exe", "", ""));
    CHECK(!AudioSessionMatchesApp("!App", "C:\\Program Files\\WindowsApps\\x\\a.exe", ""));
    CHECK(!AudioSessionMatchesApp("nounderscore!App", "C:\\Program Files\\WindowsApps\\nounderscore_1\\a.exe", ""));
}

TEST(match_filter_fallback) {
    CHECK(AudioSessionMatchesFilter("spotify", "C:\\X\\Spotify.exe"));
    CHECK(!AudioSessionMatchesFilter("spotify", "C:\\Spotify\\other.exe"));  // the folder does not count
    CHECK(!AudioSessionMatchesFilter("", "C:\\X\\Spotify.exe"));             // empty filter: no fallback
}

TEST(file_name_lower) {
    CHECK_EQ(FileNameLower("C:\\A\\B\\Spotify.EXE"), std::string("spotify.exe"));
    CHECK_EQ(FileNameLower("C:/a/b.exe"), std::string("b.exe"));
    CHECK_EQ(FileNameLower("plain.exe"), std::string("plain.exe"));
}

#include "test.h"
#include "home_dir.h"

#include <windows.h>
#include <shellapi.h>

using namespace ep;

namespace {

// Splits the command line the way the plugin does (CommandLineToArgvW).
std::wstring Home(const wchar_t* commandLine) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(commandLine, &argc);
    std::vector<std::wstring> args(argv, argv + argc);
    LocalFree(argv);
    return HomeDirFromArgs(args);
}

}  // namespace

TEST(homedir_absent) {
    CHECK(Home(L"\"C:\\Games\\ETS2\\bin\\win_x64\\eurotrucks2.exe\" -rdevice dx11").empty());
}

TEST(homedir_quoted_path_with_spaces) {
    CHECK(Home(L"eurotrucks2.exe -homedir \"D:\\My Games\\Trucks\" -nointro") == L"D:\\My Games\\Trucks");
}

TEST(homedir_unquoted_trailing_separator_and_case) {
    CHECK(Home(L"eurotrucks2.exe -HomeDir E:\\ets\\ -64bit") == L"E:\\ets");
}

TEST(homedir_unicode_path) {
    CHECK(Home(L"eurotrucks2.exe -homedir \"C:\\\u0418\u0433\u0440\u044b\\\u30c8\u30e9\u30c3\u30af\"") ==
          L"C:\\\u0418\u0433\u0440\u044b\\\u30c8\u30e9\u30c3\u30af");
}

TEST(homedir_drive_letter) {
    CHECK(Home(L"eurotrucks2.exe -homedir D:") == L"D:");
    CHECK(Home(L"eurotrucks2.exe -homedir D:\\") == L"D:");
}

TEST(homedir_without_value_is_ignored) {
    CHECK(Home(L"eurotrucks2.exe -homedir").empty());
}

TEST(homedir_last_one_wins) {
    CHECK(Home(L"eurotrucks2.exe -homedir D:\\a -homedir D:\\b") == L"D:\\b");
}

TEST(homedir_executable_path_is_not_an_option) {
    CHECK(Home(L"\"C:\\x -homedir y\\eurotrucks2.exe\"").empty());
}

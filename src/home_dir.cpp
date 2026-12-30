#include "home_dir.h"

#include <cwctype>

namespace ep {

namespace {

bool IsHomeDirOption(const std::wstring& arg) {
    static const wchar_t kOption[] = L"-homedir";
    if (arg.size() != sizeof(kOption) / sizeof(kOption[0]) - 1) return false;
    for (size_t i = 0; i < arg.size(); ++i) {
        if (std::towlower(arg[i]) != kOption[i]) return false;
    }
    return true;
}

}  // namespace

std::wstring HomeDirFromArgs(const std::vector<std::wstring>& args) {
    std::wstring home;
    for (size_t i = 1; i + 1 < args.size(); ++i) {
        if (IsHomeDirOption(args[i])) home = args[i + 1];
    }
    while (home.size() > 1 && (home.back() == L'\\' || home.back() == L'/')) home.pop_back();
    return home;
}

}  // namespace ep

#include "app_match.h"

#include <algorithm>
#include <cctype>

namespace ep {
namespace {

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool EndsWith(const std::string& s, const std::string& tail) {
    return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

}  // namespace

std::string FileNameLower(const std::string& path) {
    const size_t slash = path.find_last_of("\\/");
    return Lower(slash == std::string::npos ? path : path.substr(slash + 1));
}

bool AudioSessionMatchesApp(const std::string& mediaAppId, const std::string& exePath, const std::string& processAumid) {
    const std::string id = Lower(mediaAppId);
    if (id.empty()) return false;
    if (!processAumid.empty() && Lower(processAumid) == id) return true;

    const std::string exe = FileNameLower(exePath);
    if (exe.empty()) return false;

    if (EndsWith(id, ".exe")) return FileNameLower(id) == exe;

    const size_t bang = id.find('!');
    if (bang != std::string::npos) {
        // <name>_<publisher id>!<app>; installed under ...\WindowsApps\<name>_<version>_<arch>__<publisher id>\...
        const std::string family = id.substr(0, bang);
        const size_t us = family.rfind('_');
        if (us == std::string::npos || us == 0 || us + 1 >= family.size()) return false;
        const std::string name = family.substr(0, us), publisher = family.substr(us + 1);
        const std::string path = Lower(exePath);
        const size_t at = path.find("\\" + name + "_");
        return at != std::string::npos && path.find("__" + publisher, at) != std::string::npos;
    }

    const std::string stem = EndsWith(exe, ".exe") ? exe.substr(0, exe.size() - 4) : exe;
    return stem == id;
}

bool AudioSessionMatchesFilter(const std::string& filter, const std::string& exePath) {
    const std::string f = Lower(filter);
    if (f.empty()) return false;
    return FileNameLower(exePath).find(f) != std::string::npos;
}

}  // namespace ep

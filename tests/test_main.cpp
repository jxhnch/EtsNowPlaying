#include "test.h"

#include <cstring>

namespace t {

namespace {
int g_failures = 0;
bool g_currentFailed = false;
}  // namespace

std::vector<Case>& Registry() {
    static std::vector<Case> cases;
    return cases;
}

void Fail(const char* file, int line, const std::string& what) {
    ++g_failures;
    g_currentFailed = true;
    std::printf("    FAILED %s:%d: %s\n", file, line, what.c_str());
}

}  // namespace t

// Usage: etsnp_tests [name filter]
int main(int argc, char** argv) {
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int run = 0, failed = 0;
    for (const t::Case& c : t::Registry()) {
        if (filter && !std::strstr(c.name, filter)) continue;
        t::g_currentFailed = false;
        c.fn();
        ++run;
        if (t::g_currentFailed) ++failed;
        std::printf("%s %s\n", t::g_currentFailed ? "[FAIL]" : "[ ok ]", c.name);
    }
    std::printf("\n%d test(s), %d failed, %d check failure(s)\n", run, failed, t::g_failures);
    return failed == 0 && run > 0 ? 0 : 1;
}

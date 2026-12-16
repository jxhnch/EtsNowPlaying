#pragma once

// A tiny test runner: no dependencies, so the tests build with the same toolchain as the plugin.

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace t {

struct Case {
    const char* name;
    void (*fn)();
};

std::vector<Case>& Registry();
void Fail(const char* file, int line, const std::string& what);

struct Register {
    Register(const char* name, void (*fn)()) { Registry().push_back({name, fn}); }
};

template <typename A, typename B>
void Equal(const A& a, const B& b, const char* as, const char* bs, const char* file, int line) {
    if (!(a == b)) Fail(file, line, std::string(as) + " == " + bs);
}

}  // namespace t

#define TEST(name)                                     \
    static void test_##name();                         \
    static t::Register reg_##name(#name, &test_##name); \
    static void test_##name()

#define CHECK(cond)                                         \
    do {                                                    \
        if (!(cond)) t::Fail(__FILE__, __LINE__, #cond);    \
    } while (0)

#define CHECK_EQ(a, b) t::Equal((a), (b), #a, #b, __FILE__, __LINE__)

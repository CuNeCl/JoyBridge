#pragma once

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace jbtest {

struct TestCase {
    std::string name;
    std::function<void()> fn;
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> cases;
    return cases;
}

inline int& failureCount() {
    static int count = 0;
    return count;
}

inline int& checkCount() {
    static int count = 0;
    return count;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) {
        registry().push_back({name, std::move(fn)});
    }
};

inline int runAll() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    int failedTests = 0;
    for (auto& test : registry()) {
        const int before = failureCount();
        std::printf("[ RUN      ] %s\n", test.name.c_str());
        test.fn();
        if (failureCount() == before) {
            std::printf("[       OK ] %s\n", test.name.c_str());
        } else {
            std::printf("[  FAILED  ] %s\n", test.name.c_str());
            ++failedTests;
        }
    }
    std::printf("\n%d tests, %d checks, %d failed tests, %d failed checks\n",
                static_cast<int>(registry().size()), checkCount(), failedTests, failureCount());
    return failedTests == 0 ? 0 : 1;
}

}  // namespace jbtest

#define TEST_CASE(name)                                              \
    static void name();                                              \
    static jbtest::Registrar registrar_##name(#name, name);          \
    static void name()

#define CHECK_TRUE(cond)                                                                          \
    do {                                                                                          \
        ++jbtest::checkCount();                                                                   \
        if (!(cond)) {                                                                            \
            ++jbtest::failureCount();                                                             \
            std::printf("  FAIL %s:%d: CHECK_TRUE(%s)\n", __FILE__, __LINE__, #cond);             \
        }                                                                                         \
    } while (0)

#define CHECK_FALSE(cond) CHECK_TRUE(!(cond))

#define CHECK_EQ(a, b)                                                                            \
    do {                                                                                          \
        ++jbtest::checkCount();                                                                   \
        const auto _a = (a);                                                                      \
        const auto _b = (b);                                                                      \
        if (!(_a == _b)) {                                                                        \
            ++jbtest::failureCount();                                                             \
            std::printf("  FAIL %s:%d: CHECK_EQ(%s, %s)\n", __FILE__, __LINE__, #a, #b);          \
        }                                                                                         \
    } while (0)

#define CHECK_NEAR(a, b, eps)                                                                     \
    do {                                                                                          \
        ++jbtest::checkCount();                                                                   \
        const double _a = static_cast<double>(a);                                                 \
        const double _b = static_cast<double>(b);                                                 \
        if (std::fabs(_a - _b) > static_cast<double>(eps)) {                                      \
            ++jbtest::failureCount();                                                             \
            std::printf("  FAIL %s:%d: CHECK_NEAR(%s, %s) got %.6f vs %.6f\n", __FILE__, __LINE__, \
                        #a, #b, _a, _b);                                                          \
        }                                                                                         \
    } while (0)

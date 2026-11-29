#pragma once

// Mini framework de testes, sem dependências. Troca por GoogleTest quando
// o projeto crescer.

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace minitest {

struct Case {
    const char* name;
    std::function<void()> fn;
};

inline std::vector<Case>& registry() {
    static std::vector<Case> cases;
    return cases;
}

inline int& failures() {
    static int f = 0;
    return f;
}

struct Register {
    Register(const char* name, std::function<void()> fn) { registry().push_back({name, std::move(fn)}); }
};

inline int runAll() {
    for (const auto& c : registry()) {
        const int before = failures();
        c.fn();
        std::printf("[%s] %s\n", failures() == before ? " OK " : "FALHOU", c.name);
    }
    std::printf("\n%zu testes, %d falha(s)\n", registry().size(), failures());
    return failures() == 0 ? 0 : 1;
}

}  // namespace minitest

#define MT_CONCAT_(a, b) a##b
#define MT_CONCAT(a, b) MT_CONCAT_(a, b)

#define TEST(name)                                                              \
    static void MT_CONCAT(test_, name)();                                       \
    static minitest::Register MT_CONCAT(reg_, name)(#name, MT_CONCAT(test_, name)); \
    static void MT_CONCAT(test_, name)()

#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::printf("    %s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond);       \
            ++minitest::failures();                                                 \
        }                                                                           \
    } while (0)

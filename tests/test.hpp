// Minimal test runner: TEST(name) { CHECK(...); }
#pragma once
#include "arena.hpp"
#include "gamedata.hpp"
#include "json_util.hpp"
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

struct TestCase { const char* name; std::function<void()> run; };
std::vector<TestCase>& tests();
extern int g_failures;
struct Registrar { Registrar(const char* n, std::function<void()> f) { tests().push_back({n, std::move(f)}); } };

#define TEST(name)                                     \
    static void test_##name();                         \
    static Registrar reg_##name(#name, test_##name);   \
    static void test_##name()
#define REQUIRE(cond)                                                                          \
    do {                                                                                       \
        if (!(cond)) throw std::runtime_error("required: " #cond);                             \
    } while (0)
#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond)) {                                                         \
            std::printf("    FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            ++g_failures;                                                      \
        }                                                                      \
    } while (0)

inline const wz::GameData& testData() {
    static wz::GameData d = wz::parseGameData(wz::loadBalanceText(std::string(WZ_DATA_DIR) + "/balance"));
    return d;
}
inline wz::Arena loadMap(const std::string& id) { return wz::parseArena(id, wz::readTextFile(std::string(WZ_DATA_DIR) + "/maps/" + id + ".json")); }

inline wz::ElementSet spell(std::initializer_list<wz::Element> l) {
    wz::ElementSet s;
    for (auto e : l) s.add(e);
    return s;
}

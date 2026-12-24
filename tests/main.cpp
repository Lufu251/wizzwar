#include "test.hpp"
#include <cstring>
#include <enet/enet.h>

int g_failures = 0;
std::vector<TestCase>& tests() {
    static std::vector<TestCase> t;
    return t;
}

// [text]: only tests containing it, =name: exactly this test, --skip text: only tests not containing it, --list: names only
int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "--list")) {
        for (auto& t : tests()) std::puts(t.name);
        return 0;
    }
    enet_initialize();
    int ran = 0, failedTests = 0;
    for (auto& t : tests()) {
        bool skip = argc > 2 && !std::strcmp(argv[1], "--skip");
        if (argc > 1 && argv[1][0] == '=' ? std::strcmp(t.name, argv[1] + 1) != 0 : skip ? std::strstr(t.name, argv[2]) != nullptr : argc > 1 && !std::strstr(t.name, argv[1])) continue;
        int before = g_failures;
        try {
            t.run();
        } catch (const std::exception& e) {
            std::printf("    EXCEPTION: %s\n", e.what());
            ++g_failures;
        }
        ++ran;
        bool ok = g_failures == before;
        failedTests += !ok;
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", t.name);
        std::fflush(stdout);
    }
    std::printf("%d tests, %d failed\n", ran, failedTests);
    enet_deinitialize();
    return failedTests ? 1 : 0;
}

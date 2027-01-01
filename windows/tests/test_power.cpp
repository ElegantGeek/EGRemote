#include "Power.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace tv::power;

static int g_checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

int main() {
    // Default result: not shut down, no detail.
    {
        ShutdownResult r;
        CHECK(!r.ok);
        CHECK(r.error.empty());
    }

    // The shutdown entry point must be linked. Do not invoke it in the normal
    // test run: a real graceful shutdown would terminate the host machine. It
    // only fires when the explicit opt-in env var is set.
    auto* fn = &gracefulShutdown;
    CHECK(fn != nullptr);
    const char* optIn = std::getenv("EGREMOTE_TEST_REAL_SHUTDOWN");
    if (optIn && std::strcmp(optIn, "1") == 0) {
        ShutdownResult r = fn();
        CHECK(r.ok || !r.error.empty());
    }

    std::printf("test_power: ALL %d CHECKS PASSED\n", g_checks);
    return 0;
}

#include "SystemCheck.h"
#include <cstdio>
#include <cstdlib>

using tv::syscheck::GpuState;
using tv::syscheck::classifyGpu;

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
    CHECK(classifyGpu(true, false) == GpuState::Ok);
    CHECK(classifyGpu(true, true) == GpuState::BasicDisplay);
    CHECK(classifyGpu(false, true) == GpuState::BasicDisplay);
    CHECK(classifyGpu(false, false) == GpuState::Missing);
    std::printf("test_system_check: ALL %d CHECKS PASSED\n", g_checks);
    return 0;
}

#pragma once
#include <string>

namespace tv::syscheck {

enum class GpuState {
    Ok,
    BasicDisplay,
    Missing,
};

struct Environment {
    GpuState gpu = GpuState::Ok;
    std::wstring gpuName;
    bool vddInstalled = false;
    bool vddDisabled = false;
    bool hasPhysicalDisplay = true;
};

// Pure classification helper so the policy stays unit-testable without a real display stack.
inline GpuState classifyGpu(bool hasHardwareAdapter, bool activeDisplayUsesBasic) {
    if (!hasHardwareAdapter) return activeDisplayUsesBasic ? GpuState::BasicDisplay : GpuState::Missing;
    return activeDisplayUsesBasic ? GpuState::BasicDisplay : GpuState::Ok;
}

// Inspects the active displays, DXGI hardware adapters, and EGRemote's virtual display driver.
Environment check();

}

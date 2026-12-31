#include "SystemCheck.h"
#include "VirtualDisplay.h"
#include "media/Desktop.h"
#include <windows.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <algorithm>
#include <cwctype>
#include <string>

namespace tv::syscheck {
namespace {
using Microsoft::WRL::ComPtr;

std::wstring utf8ToWide(const std::string& text) {
    if (text.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), out.data(), n);
    return out;
}

std::wstring lower(std::wstring text) {
    for (auto& ch : text) ch = wchar_t(std::towlower(ch));
    return text;
}

bool looksLikeBasicAdapter(const std::string& gpuUtf8, UINT vendorId) {
    if (vendorId == 0x1414u) return true; // Microsoft Basic Render Driver / Basic Display Adapter
    const std::wstring g = lower(utf8ToWide(gpuUtf8));
    return g.find(L"microsoft basic") != std::wstring::npos;
}

} // namespace

Environment check() {
    Environment env;
    bool activeUsesBasic = false;
    bool foundPhysicalOutput = false;

    auto list = tv::displays();
    for (const auto& d : list) {
        if (tv::vdd::isVirtualOutput(d.name)) continue;
        foundPhysicalOutput = true;
        if (looksLikeBasicAdapter(d.gpu, d.vendor))
            activeUsesBasic = true;
    }
    env.hasPhysicalDisplay = foundPhysicalOutput;

    bool hasHardwareAdapter = false;
    std::wstring bestName;
    UINT64 bestVram = 0;
    ComPtr<IDXGIFactory1> factory;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && factory) {
        for (UINT i = 0;; ++i) {
            ComPtr<IDXGIAdapter1> adapter;
            const HRESULT hr = factory->EnumAdapters1(i, &adapter);
            if (hr == DXGI_ERROR_NOT_FOUND) break;
            if (FAILED(hr) || !adapter) continue;
            DXGI_ADAPTER_DESC1 desc{};
            if (FAILED(adapter->GetDesc1(&desc))) continue;
            if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) continue;
            if (desc.VendorId == 0x1414u) continue; // Microsoft software/basic adapter
            hasHardwareAdapter = true;
            if (bestName.empty() || desc.DedicatedVideoMemory > bestVram) {
                bestVram = desc.DedicatedVideoMemory;
                if (desc.Description[0]) {
                    const size_t len = wcsnlen(desc.Description, 128);
                    bestName.assign(desc.Description, len);
                }
            }
        }
    }

    env.gpu = classifyGpu(hasHardwareAdapter, activeUsesBasic);
    if (!bestName.empty()) env.gpuName = bestName;
    else if (env.gpu == GpuState::Ok) {
        for (const auto& d : list) {
            if (tv::vdd::isVirtualOutput(d.name)) continue;
            env.gpuName = utf8ToWide(d.gpu);
            if (!env.gpuName.empty()) break;
        }
    }

    const auto vddState = tv::vdd::queryDriverState();
    env.vddInstalled = vddState != tv::vdd::DriverState::NotInstalled;
    env.vddDisabled = vddState == tv::vdd::DriverState::Disabled;
    return env;
}

} // namespace tv::syscheck

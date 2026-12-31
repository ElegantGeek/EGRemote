#include "DirectNetwork.h"
#include "SettingsStore.h"
#include "WinFs.h"
#include <winsock2.h>
#include <iphlpapi.h>
#include <aclapi.h>
#include <sddl.h>
#include <atomic>
#include <cstdio>
#include <string>

using namespace tv;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "FAIL: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

int main() {
    // 1. Excluded IPv4 ranges (loopback, link-local, RFC 2544 benchmark/proxy TUN 198.18.0.0/15)
    CHECK(isExcludedDirectIPv4("127.0.0.1"));
    CHECK(isExcludedDirectIPv4("169.254.1.2"));
    CHECK(isExcludedDirectIPv4("198.18.0.1"));
    CHECK(isExcludedDirectIPv4("198.19.255.254"));

    CHECK(!isExcludedDirectIPv4("198.17.255.254"));
    CHECK(!isExcludedDirectIPv4("198.20.0.1"));
    CHECK(!isExcludedDirectIPv4("198.180.1.1"));
    CHECK(!isExcludedDirectIPv4("192.168.1.10"));
    CHECK(!isExcludedDirectIPv4("100.64.0.1"));

    // 1b. Adapter labels/filtering are generic: internal virtual switches and /32 host-only
    // addresses are excluded; non-LAN adapters take the system adapter name (no brand hard-coding).
    CHECK(isExcludedVirtualAdapter("vEthernet (Default Switch)", "Hyper-V Virtual Ethernet Adapter"));
    CHECK(isExcludedVirtualAdapter("vEthernet (WSL)", "Hyper-V Virtual Ethernet Adapter"));
    CHECK(isExcludedVirtualAdapter("DockerNAT", "Hyper-V Virtual Ethernet Adapter"));
    CHECK(isExcludedVirtualAdapter("Loopback Adapter", "Microsoft Loopback Adapter"));
    CHECK(!isExcludedVirtualAdapter("Ethernet", "Realtek PCIe GbE Family Controller"));
    CHECK(!isExcludedVirtualAdapter("EasyTier", "EasyTier Tunnel"));
    CHECK(classifyDirectInterface("10.144.144.6", "EasyTier", "EasyTier Tunnel", IF_TYPE_TUNNEL) == "EasyTier");
    CHECK(classifyDirectInterface("100.100.1.2", "Tailscale", "Tailscale Tunnel", IF_TYPE_TUNNEL) == "Tailscale");
    CHECK(classifyDirectInterface("10.200.0.2", "wg0", "WireGuard Tunnel", IF_TYPE_TUNNEL) == "wg0");
    CHECK(classifyDirectInterface("10.200.0.3", "", "Vendor Virtual Adapter", IF_TYPE_TUNNEL) ==
          "Vendor Virtual Adapter");
    CHECK(classifyDirectInterface("10.200.0.4", "", "", IF_TYPE_TUNNEL) == "Network");
    CHECK(classifyDirectInterface("192.168.137.1", "Virtual Hotspot", "Virtual Ethernet", IF_TYPE_TUNNEL) ==
          "Virtual Hotspot");
    CHECK(classifyDirectInterface("192.168.1.152", "Ethernet", "Realtek PCIe GbE Family Controller",
                                   IF_TYPE_ETHERNET_CSMACD) == "LAN");
    CHECK(isShareableDirectAddress("192.168.1.152", "Ethernet", "Realtek PCIe GbE Family Controller",
                                   IF_TYPE_ETHERNET_CSMACD, 24));
    CHECK(isShareableDirectAddress("10.144.144.6", "EasyTier", "EasyTier Tunnel", IF_TYPE_TUNNEL, 24));
    CHECK(isShareableDirectAddress("100.100.1.2", "Tailscale", "Tailscale Tunnel", IF_TYPE_TUNNEL, 24));
    CHECK(isShareableDirectAddress("10.200.0.2", "wg0", "WireGuard Tunnel", IF_TYPE_TUNNEL, 24));
    CHECK(isShareableDirectAddress("172.30.207.0", "vgate0", "Rust Wintun Tunnel", IF_TYPE_TUNNEL, 24));
    CHECK(!isShareableDirectAddress("172.30.225.91", "vgate0", "Rust Wintun Tunnel", IF_TYPE_TUNNEL, 32));
    CHECK(!isShareableDirectAddress("192.168.1.99", "Ethernet", "Realtek PCIe GbE Family Controller",
                                    IF_TYPE_ETHERNET_CSMACD, 32));
    CHECK(!isShareableDirectAddress("172.25.16.1", "vEthernet (Default Switch)", "Hyper-V Virtual Ethernet Adapter",
                                    IF_TYPE_ETHERNET_CSMACD, 20));
    {
        DirectInterface lanIf{"Ethernet", "192.168.1.152", "LAN \xC2\xB7 192.168.1.152"};
        DirectInterface ezIf{"EasyTier", "10.144.144.6", "EasyTier \xC2\xB7 10.144.144.6"};
        DirectInterface otherIf{"vgate0", "172.30.207.0", "vgate0 \xC2\xB7 172.30.207.0"};
        CHECK(directInterfaceRank(lanIf, IF_TYPE_ETHERNET_CSMACD, true, true) == 0);
        CHECK(directInterfaceRank(lanIf, IF_TYPE_ETHERNET_CSMACD, true, false) == 1);
        CHECK(directInterfaceRank(ezIf, IF_TYPE_TUNNEL, false, false) == 4);
        CHECK(directInterfaceRank(otherIf, IF_TYPE_TUNNEL, false, false) == 4);
    }

    // 2. Link-local IPv4 host resolution (RFC 3927 169.254.0.0/16)
    CHECK(isLinkLocalDirectIPv4("169.254.1.2"));
    CHECK(!isLinkLocalDirectIPv4("192.168.1.2"));

    DirectInterface wlan{"WLAN", "192.168.1.20", "LAN \xC2\xB7 192.168.1.20"};
    DirectInterface llEth{"Ethernet", "169.254.10.20", "Ethernet \xC2\xB7 169.254.10.20"};
    DirectInterface llAlt{"Ethernet 2", "169.254.88.5", "Ethernet 2 \xC2\xB7 169.254.88.5"};
    const std::vector<DirectInterface> active{wlan};
    const std::vector<DirectInterface> emptyActive{};
    const std::vector<DirectInterface> linkLocal{llEth, llAlt};
    const std::vector<DirectInterface> emptyLinkLocal{};

    // Explicit local 169.254.x.x Host header matches active local link-local interface
    CHECK(resolveDirectHostIP("169.254.10.20:7444", "169.254.42.9", active, linkLocal) == "169.254.10.20");
    CHECK(resolveDirectHostIP("[::ffff:169.254.10.20]:7444", "::ffff:169.254.42.9", active, linkLocal) == "169.254.10.20");
    CHECK(resolveDirectHostIP("169.254.88.5:7444", "169.254.42.9", active, linkLocal) == "169.254.88.5");
    CHECK(resolveDirectHostIP("169.254.10.20:7444", "169.254.42.9", emptyActive, linkLocal) == "169.254.10.20");

    // Link-local peer with non-IP Host header resolves to local link-local interface (/24 preferred, then /16)
    CHECK(resolveDirectHostIP("host.local:7444", "169.254.88.99", active, linkLocal) == "169.254.88.5");
    CHECK(resolveDirectHostIP("host.local:7444", "::ffff:169.254.88.99", active, linkLocal) == "169.254.88.5");
    CHECK(resolveDirectHostIP("host.local:7444", "169.254.42.9", active, linkLocal) == "169.254.10.20");
    CHECK(resolveDirectHostIP("host.local:7444", "169.254.42.9", emptyActive, linkLocal) == "169.254.10.20");

    // Spoofed/non-local 169.254.x.x Host header is rejected
    CHECK(resolveDirectHostIP("169.254.99.99:7444", "192.168.1.55", active, linkLocal) == "192.168.1.20");
    CHECK(resolveDirectHostIP("169.254.99.99:7444", "192.168.1.55", emptyActive, linkLocal).empty());
    CHECK(resolveDirectHostIP("169.254.10.20:7444", "192.168.1.55", active, emptyLinkLocal) == "192.168.1.20");

    // Normal non-link-local requests never fall back to link-local interfaces
    CHECK(resolveDirectHostIP("192.168.1.20:7444", "192.168.1.55", active, linkLocal) == "192.168.1.20");
    CHECK(resolveDirectHostIP("host.local:7444", "192.168.1.55", emptyActive, linkLocal).empty());

    // 3. Per-boot local management key persistence & safe removal
    {
        wchar_t tempRoot[MAX_PATH]{};
        DWORD n = GetTempPathW(ARRAYSIZE(tempRoot), tempRoot);
        CHECK(n > 0 && n < ARRAYSIZE(tempRoot));
        const std::wstring dir = fs::join(tempRoot, L"tr-local-key-test-" + std::to_wstring(GetCurrentProcessId()));
        const std::wstring keyPath = fs::join(dir, L"local.key");
        const std::string keyA = settings::generateLocalKey();
        const std::string keyB = settings::generateLocalKey();
        CHECK(settings::isValidLocalKey(keyA));
        CHECK(settings::isValidLocalKey(keyB));
        CHECK(keyA != keyB);
        CHECK(!settings::isValidLocalKey("short"));
        CHECK(settings::writeLocalKey(keyA, keyPath));
        CHECK(settings::readLocalKey(keyPath) == keyA);
        CHECK(settings::writeLocalKey(keyB, keyPath));
        CHECK(settings::readLocalKey(keyPath) == keyB);

        auto applyTestSddl = [](const std::wstring& target, const wchar_t* sddl) -> bool {
            PSECURITY_DESCRIPTOR sd = nullptr;
            if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &sd, nullptr) || !sd) {
                return false;
            }
            PACL dacl = nullptr;
            BOOL present = FALSE, defaulted = FALSE;
            bool ok = GetSecurityDescriptorDacl(sd, &present, &dacl, &defaulted) && present && dacl &&
                      SetNamedSecurityInfoW(const_cast<LPWSTR>(target.c_str()), SE_FILE_OBJECT,
                                            DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                            nullptr, nullptr, dacl, nullptr) == ERROR_SUCCESS;
            LocalFree(sd);
            return ok;
        };

        // Pre-login SYSTEM/Admins-only ACL followed by post-login refresh grants active user access.
        CHECK(applyTestSddl(dir, L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)"));
        CHECK(applyTestSddl(keyPath, L"D:P(A;;FA;;;SY)(A;;FA;;;BA)"));
        CHECK(settings::refreshLocalKeyAcl(keyPath));
        CHECK(settings::verifyLocalKeyAcl(dir, true));
        CHECK(settings::verifyLocalKeyAcl(keyPath, true));
        CHECK(settings::readLocalKey(keyPath) == keyB);

        // Unauthorized Users read ACE is rejected by read+write ACL verification and repaired on refresh.
        CHECK(applyTestSddl(keyPath, L"D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FR;;;BU)"));
        CHECK(settings::verifyLocalKeyAcl(keyPath, false));
        CHECK(!settings::verifyLocalKeyAcl(keyPath, true));
        CHECK(settings::refreshLocalKeyAcl(keyPath));
        CHECK(settings::verifyLocalKeyAcl(keyPath, true));

        settings::removeLocalKey(keyA, keyPath);
        CHECK(settings::readLocalKey(keyPath) == keyB);
        settings::removeLocalKey(keyB, keyPath);
        CHECK(settings::readLocalKey(keyPath).empty());
        RemoveDirectoryW(dir.c_str());
    }

    {
        auto emptyDoc = JsonDoc::parse("{}");
        auto unset = parseDirectConfig(emptyDoc.root());
        CHECK(unset.enabled);
        CHECK(unset.port == DirectConfig::kDefaultPort);
        CHECK(unset.totpSecret.empty());
        CHECK(!unset.totpQrShown);
        CHECK(!unset.totpBound);

        auto missingBoolDoc = JsonDoc::parse(R"({"directNetwork":{"port":8444}})");
        CHECK(parseDirectConfig(missingBoolDoc.root()).enabled);

        auto legacyTokenDoc = JsonDoc::parse(R"({"directNetwork":{"enabled":false,"port":7444,"token":"A3K9M7"}})");
        auto legacy = parseDirectConfig(legacyTokenDoc.root());
        CHECK(!legacy.enabled);
        CHECK(legacy.port == 7444);

        auto partialFalseDoc = JsonDoc::parse(R"({"directNetwork":{"enabled":false}})");
        auto partialFalse = parseDirectConfig(partialFalseDoc.root());
        CHECK(!partialFalse.enabled);
        CHECK(partialFalse.port == DirectConfig::kDefaultPort);

        auto totpDoc = JsonDoc::parse(R"({"directNetwork":{"enabled":true,"port":8444,"totpSecret":"JBSWY3DPEHPK3PXP","totpQrShown":true,"totpBound":true}})");
        auto totpCfg = parseDirectConfig(totpDoc.root());
        CHECK(totpCfg.enabled);
        CHECK(totpCfg.port == 8444);
        CHECK(totpCfg.totpSecret == "JBSWY3DPEHPK3PXP");
        CHECK(totpCfg.totpQrShown);
        CHECK(totpCfg.totpBound);

        auto doc = directStatusDoc(totpCfg, {}, true);
        auto d = doc.root().view();
        CHECK(d.boolean("enabled", false));
        CHECK(d.i32("port", 0) == 8444);
        CHECK(d["addresses"].isArray());
        CHECK(!d["token"].isString());
        CHECK(!d["urls"].isArray());
        CHECK(d.boolean("totpQrShown", false));
        CHECK(d.boolean("totpBound", false));
        auto remoteDoc = directStatusDoc(totpCfg, "boom", false);
        auto rv = remoteDoc.root().view();
        CHECK(!rv["totpQrShown"].isBool());
        CHECK(!rv["totpBound"].isBool());
        CHECK(rv.str("error") == "boom");
    }

    std::puts("test_direct_network: ALL PASSED");
    return 0;
}

#pragma once
#include <cstdint>
#include "Json.h"
#include <string>
#include <string_view>
#include <vector>

namespace tv {

struct DirectConfig {
    static constexpr uint16_t kDefaultPort = 7444;
    bool enabled = true;
    uint16_t port = kDefaultPort;
    std::string totpSecret;
    bool totpQrShown = false;
    bool totpBound = false;
};

struct DirectInterface {
    std::string name;
    std::string address;
    std::string label;
};

bool isValidDirectPort(int port);
bool constantTimeEqual(std::string_view a, std::string_view b);

DirectConfig parseDirectConfig(JsonVal root);
DirectConfig loadDirectConfig();
bool saveDirectConfig(const DirectConfig& cfg, std::string* err = nullptr);

bool isExcludedDirectIPv4(std::string_view ip);
bool isLinkLocalDirectIPv4(std::string_view ip);
int directInterfaceRank(const DirectInterface& item, uint32_t ifType, bool isHardware, bool hasGateway);
bool isExcludedVirtualAdapter(const std::string& friendlyName, const std::string& description);
std::string classifyDirectInterface(const std::string& ip, const std::string& friendlyName,
                                    const std::string& description, uint32_t ifType);
bool isShareableDirectAddress(const std::string& ip, const std::string& friendlyName,
                              const std::string& description, uint32_t ifType, uint8_t prefixLen);

std::vector<DirectInterface> listDirectInterfaces();
std::string resolveDirectHostIP(const std::string& hostHeader, const std::string& clientIP);
std::string resolveDirectHostIP(const std::string& hostHeader,
                                const std::string& clientIP,
                                const std::vector<DirectInterface>& active,
                                const std::vector<DirectInterface>& linkLocal);
std::string directBaseURL(const std::string& ip, uint16_t port);
void writeDirectStatus(MutJsonVal out, const DirectConfig& cfg, const std::string& error, bool includeLocal);
MutJsonDoc directStatusDoc(const DirectConfig& cfg, const std::string& error, bool includeLocal);

} // namespace tv

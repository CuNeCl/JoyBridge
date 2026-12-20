#include "DeviceInfo.h"

#include <algorithm>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace joybridge {
namespace {

constexpr uint64_t kFnvOffset = 1469598103934665603ULL;
constexpr uint64_t kFnvPrime = 1099511628211ULL;

void fnvMix(uint64_t& hash, uint64_t value) {
    for (int i = 0; i < 8; ++i) {
        hash ^= (value >> (i * 8)) & 0xFF;
        hash *= kFnvPrime;
    }
}

std::string toHex(uint64_t value) {
    std::ostringstream oss;
    oss << std::hex << std::setfill('0') << std::setw(16) << value;
    return oss.str();
}

}  // namespace

bool DeviceInfo::hasEventType(uint16_t type) const {
    return std::find(evTypes.begin(), evTypes.end(), type) != evTypes.end();
}

bool DeviceInfo::hasKey(uint16_t code) const {
    return std::find(keys.begin(), keys.end(), code) != keys.end();
}

bool DeviceInfo::hasAbs(uint16_t code) const {
    return std::find(absAxes.begin(), absAxes.end(), code) != absAxes.end();
}

bool DeviceInfo::hasRel(uint16_t code) const {
    return std::find(relAxes.begin(), relAxes.end(), code) != relAxes.end();
}

std::string DeviceInfo::capabilityFingerprint() const {
    uint64_t hash = kFnvOffset;
    fnvMix(hash, evTypes.size());
    for (auto v : evTypes) fnvMix(hash, v);
    fnvMix(hash, keys.size());
    for (auto v : keys) fnvMix(hash, v);
    fnvMix(hash, absAxes.size());
    for (auto v : absAxes) fnvMix(hash, v);
    fnvMix(hash, relAxes.size());
    for (auto v : relAxes) fnvMix(hash, v);
    return toHex(hash);
}

std::string DeviceInfo::identityKey() const {
    std::ostringstream oss;
    std::string anchor = !uniq.empty() ? uniq : (!phys.empty() ? phys : (!sysfsParent.empty() ? sysfsParent : path));
    oss << bustype << ":" << vendor << ":" << product << ":" << name << ":" << anchor << ":" << capabilityFingerprint();
    return oss.str();
}

std::string DeviceInfo::transport() const {
    // linux/input.h: BUS_USB=0x03, BUS_BLUETOOTH=0x05, BUS_VIRTUAL=0x06
    switch (bustype) {
        case 0x03: return "usb";
        case 0x05: return "bluetooth";
        case 0x06: return "virtual";
        default: return "unknown";
    }
}

bool DeviceInfo::isVirtual() const {
    return bustype == 0x06;
}

}  // namespace joybridge

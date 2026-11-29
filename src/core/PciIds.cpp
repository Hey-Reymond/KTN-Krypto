#include "core/PciIds.hpp"

#include <cctype>
#include <string>

namespace ktn {

namespace {

// Procura `key` (ex.: "DEV_") sem diferenciar maiúsculas e lê `digits` dígitos hex.
std::optional<uint32_t> readHexField(std::string_view s, std::string_view key, size_t digits) {
    std::string upper(s);
    for (char& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

    const size_t pos = upper.find(key);
    if (pos == std::string::npos) return std::nullopt;

    const size_t start = pos + key.size();
    if (start + digits > upper.size()) return std::nullopt;

    uint32_t value = 0;
    for (size_t i = 0; i < digits; ++i) {
        const char c = upper[start + i];
        uint32_t d;
        if (c >= '0' && c <= '9') d = static_cast<uint32_t>(c - '0');
        else if (c >= 'A' && c <= 'F') d = static_cast<uint32_t>(c - 'A' + 10);
        else return std::nullopt;
        value = (value << 4) | d;
    }
    return value;
}

bool inRange(uint16_t id, uint16_t lo, uint16_t hi) { return id >= lo && id <= hi; }

}  // namespace

std::optional<PciIdentity> parsePnpString(std::string_view pnp) {
    const auto ven = readHexField(pnp, "VEN_", 4);
    const auto dev = readHexField(pnp, "DEV_", 4);
    if (!ven || !dev) return std::nullopt;

    PciIdentity id;
    id.vendorId = static_cast<uint16_t>(*ven);
    id.deviceId = static_cast<uint16_t>(*dev);
    if (const auto sub = readHexField(pnp, "SUBSYS_", 8)) id.subsystemId = *sub;
    if (const auto rev = readHexField(pnp, "REV_", 2)) id.revision = static_cast<uint8_t>(*rev);
    return id;
}

GpuVendor vendorFromPciId(uint16_t vendorId) {
    switch (vendorId) {
        case 0x1002: return GpuVendor::Amd;
        case 0x10DE: return GpuVendor::Nvidia;
        default: return GpuVendor::Unknown;
    }
}

GpuFamily familyFromDeviceId(uint16_t vendorId, uint16_t d) {
    if (vendorId != 0x1002) return GpuFamily::Unknown;

    // Polaris: Ellesmere/Baffin (67Cx-67Fx), Lexa (698x-699x), Polaris 20 XL "2048SP" (6FDF).
    if (inRange(d, 0x67C0, 0x67FF) || inRange(d, 0x6980, 0x699F) || d == 0x6FDF)
        return GpuFamily::Polaris;
    // TeraScale 2: Evergreen (688x-68Fx) e Northern Islands (670x-677x), ex.: HD 6570 = 6759.
    if (inRange(d, 0x6700, 0x677F) || inRange(d, 0x6880, 0x68FF))
        return GpuFamily::TeraScale;
    // GCN 1-3: Tahiti/Pitcairn/Cape Verde/Oland/Bonaire/Hawaii/Tonga/Fiji (amostra das faixas).
    if (inRange(d, 0x6780, 0x67BF) || inRange(d, 0x6640, 0x665F) || inRange(d, 0x6600, 0x663F) ||
        inRange(d, 0x6800, 0x683F) || inRange(d, 0x6900, 0x693F) || d == 0x7300)
        return GpuFamily::GcnLegacy;
    // Vega 10/20.
    if (inRange(d, 0x6860, 0x687F) || inRange(d, 0x66A0, 0x66AF))
        return GpuFamily::Vega;
    // RDNA 1: Navi 10/14/12.
    if (inRange(d, 0x7310, 0x731F) || inRange(d, 0x7340, 0x734F) || inRange(d, 0x7360, 0x736F))
        return GpuFamily::Rdna1;
    // RDNA 2: Navi 21/22/23/24.
    if (inRange(d, 0x73A0, 0x73FF) || inRange(d, 0x7420, 0x743F))
        return GpuFamily::Rdna2;
    // RDNA 3: Navi 31/32/33.
    if (inRange(d, 0x7440, 0x744F) || inRange(d, 0x7460, 0x748F))
        return GpuFamily::Rdna3;
    // RDNA 4: Navi 48/44.
    if (inRange(d, 0x7550, 0x755F) || inRange(d, 0x7590, 0x759F))
        return GpuFamily::Rdna4;

    return GpuFamily::Unknown;
}

double adlClockToMHz(int raw) {
    // Nenhuma GPU passa de 20000 MHz; acima disso o valor está em 10 kHz.
    return raw >= 20000 ? raw / 100.0 : static_cast<double>(raw);
}

double adlTemperatureToC(int raw) {
    // Nenhuma GPU funcionando passa de 1000 °C; acima disso está em m°C.
    return raw >= 1000 ? raw / 1000.0 : static_cast<double>(raw);
}

double adlPowerToWatts(int raw) {
    return raw / 256.0;
}

}  // namespace ktn

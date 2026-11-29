#pragma once

// Utilidades portáveis (sem dependência de driver) para identificar a GPU
// e normalizar unidades. Separadas para poderem ser testadas em qualquer SO.

#include <cstdint>
#include <optional>
#include <string_view>

#include "core/Types.hpp"

namespace ktn {

struct PciIdentity {
    uint16_t vendorId = 0;
    uint16_t deviceId = 0;
    uint32_t subsystemId = 0;
    uint8_t revision = 0;
};

// Lê "PCI\VEN_1002&DEV_6FDF&SUBSYS_0B311002&REV_EF..." (strPNPString/strUDID da ADL).
std::optional<PciIdentity> parsePnpString(std::string_view pnp);

// Família pela faixa de Device ID. Aproximado: o backend confirma pela versão
// de Overdrive reportada pelo driver.
GpuFamily familyFromDeviceId(uint16_t vendorId, uint16_t deviceId);

GpuVendor vendorFromPciId(uint16_t vendorId);

// A ADL não é consistente nas unidades entre funções e gerações.
// Estes normalizadores aceitam as duas formas conhecidas.
// TODO(M1): confirmar na RX 580 real e remover a heurística se possível.
double adlClockToMHz(int raw);       // MHz ou unidades de 10 kHz
double adlTemperatureToC(int raw);   // °C ou milésimos de °C
double adlPowerToWatts(int raw);     // W com 8 bits fracionários (documentado)

}  // namespace ktn

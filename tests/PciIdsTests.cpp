#include "MiniTest.hpp"
#include "core/PciIds.hpp"

using namespace ktn;

TEST(le_string_pnp_completa) {
    const auto id = parsePnpString("PCI\\VEN_1002&DEV_6FDF&SUBSYS_0B311002&REV_EF\\4&1234");
    CHECK(id.has_value());
    CHECK(id->vendorId == 0x1002);
    CHECK(id->deviceId == 0x6FDF);
    CHECK(id->subsystemId == 0x0B311002);
    CHECK(id->revision == 0xEF);
}

TEST(le_string_pnp_minuscula_e_sem_subsys) {
    const auto id = parsePnpString("pci\\ven_1002&dev_67df");
    CHECK(id.has_value());
    CHECK(id->deviceId == 0x67DF);
    CHECK(id->subsystemId == 0);
}

TEST(rejeita_string_invalida) {
    CHECK(!parsePnpString("").has_value());
    CHECK(!parsePnpString("PCI\\VEN_10&DEV_").has_value());
    CHECK(!parsePnpString("PCI\\VEN_ZZZZ&DEV_6FDF").has_value());
}

TEST(familias_amd) {
    CHECK(familyFromDeviceId(0x1002, 0x6FDF) == GpuFamily::Polaris);   // RX 580 2048SP
    CHECK(familyFromDeviceId(0x1002, 0x67DF) == GpuFamily::Polaris);   // RX 470/480/570/580/590
    CHECK(familyFromDeviceId(0x1002, 0x73DF) == GpuFamily::Rdna2);     // RX 6700 XT
    CHECK(familyFromDeviceId(0x1002, 0x747E) == GpuFamily::Rdna3);     // RX 7800 XT
    CHECK(familyFromDeviceId(0x1002, 0x7480) == GpuFamily::Rdna3);     // RX 7600
    CHECK(familyFromDeviceId(0x1002, 0x7550) == GpuFamily::Rdna4);     // RX 9070 XT
    CHECK(familyFromDeviceId(0x1002, 0x6759) == GpuFamily::TeraScale); // HD 6570
    CHECK(familyFromDeviceId(0x1002, 0x6868) == GpuFamily::Vega);      // não confundir com Evergreen
    CHECK(familyFromDeviceId(0x1002, 0x6798) == GpuFamily::GcnLegacy); // HD 7970
    CHECK(familyFromDeviceId(0x10DE, 0x6FDF) == GpuFamily::Unknown);   // não é AMD
}

TEST(vendor) {
    CHECK(vendorFromPciId(0x1002) == GpuVendor::Amd);
    CHECK(vendorFromPciId(0x10DE) == GpuVendor::Nvidia);
    CHECK(vendorFromPciId(0x8086) == GpuVendor::Unknown);
}

TEST(normaliza_unidades_da_adl) {
    CHECK(adlClockToMHz(1340) == 1340.0);       // já em MHz
    CHECK(adlClockToMHz(134000) == 1340.0);     // em 10 kHz
    CHECK(adlClockToMHz(200000) == 2000.0);
    CHECK(adlTemperatureToC(65) == 65.0);
    CHECK(adlTemperatureToC(65000) == 65.0);
    CHECK(adlPowerToWatts(120 * 256) == 120.0);
    CHECK(adlPowerToWatts(128) == 0.5);
}

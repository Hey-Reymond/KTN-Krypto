#pragma once

// Tipos centrais do KTN Krypto.
// Todo valor de sensor é std::optional: "não disponível" é diferente de zero.

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ktn {

// Faixa suportada pela GPU/driver. Nunca fixamos limites no código:
// eles sempre vêm daqui.
struct Range {
    int min = 0;
    int max = 0;
    int step = 0;

    bool valid() const { return max > min; }
    bool contains(int v) const { return v >= min && v <= max; }
};

enum class GpuVendor { Amd, Nvidia, Unknown };

enum class GpuFamily { TeraScale, GcnLegacy, Polaris, Vega, Rdna1, Rdna2, Rdna3, Rdna4, Unknown };

// Identificação do adaptador.
struct GpuInfo {
    int adapterIndex = -1;          // índice interno do backend
    std::string name;
    GpuVendor vendor = GpuVendor::Unknown;
    GpuFamily family = GpuFamily::Unknown;
    uint16_t pciVendorId = 0;
    uint16_t pciDeviceId = 0;
    uint32_t pciSubsystemId = 0;    // identifica o modelo da fabricante da placa
    uint8_t pciRevision = 0;
    int busNumber = -1;
    std::string memoryType;         // ex.: "GDDR5"
    uint64_t memoryBytes = 0;
    std::optional<int> computeUnits;
    std::optional<int> shaders;     // CUs x PEs por CU (ex.: 2048 na RX 580 2048SP)
    int overdriveVersion = 0;       // 7 = OverdriveN (Polaris/Vega), 8 = Overdrive8 (RDNA)
    std::string backendName;
};

// Um P-State (Polaris) ou ponto da curva.
struct PerfLevel {
    int index = 0;
    int clockMHz = 0;
    int voltageMv = 0;
    bool enabled = true;
};

// O que a GPU permite ajustar na ferramenta oficial (Adrenalin/Afterburner).
struct GpuCapabilities {
    Range coreClockMHz;
    Range memClockMHz;
    Range voltageMv;
    Range powerLimitPct;
    Range fanSpeed;
    Range maxOperatingTempC;
    int coreLevelCount = 0;
    int memLevelCount = 0;
    bool memoryTimingSupported = false;
};

// Ajuste atualmente aplicado, lido do driver (somente leitura).
struct GpuProfile {
    std::string name;
    std::vector<PerfLevel> coreLevels;
    std::vector<PerfLevel> memLevels;
    std::optional<int> powerLimitPct;
    std::optional<int> maxOperatingTempC;
    std::optional<int> memoryTimingLevel;
};

// Uma amostra de sensores.
struct GpuTelemetry {
    std::chrono::system_clock::time_point timestamp{};
    std::optional<double> coreClockMHz;
    std::optional<double> effectiveClockMHz;   // RDNA; base do detector de clock stretching
    std::optional<double> memClockMHz;
    std::optional<double> gpuLoadPct;
    std::optional<double> temperatureC;
    std::optional<double> hotspotC;
    std::optional<double> memTemperatureC;
    std::optional<double> vrmTemperatureC;
    std::optional<double> coreVoltageMv;
    std::optional<double> powerW;
    std::optional<double> fanRpm;
    std::optional<double> fanPct;
    std::optional<int> currentCoreLevel;
    std::optional<int> currentMemLevel;
    std::optional<int> pcieLanes;
    std::optional<int> pcieMaxLanes;
    std::optional<int> vramUsedMB;
    std::optional<uint64_t> memoryErrors;   // EDC/ECC, quando alguma fonte expuser
    std::optional<double> psu12V;           // trilho de 12 V (sensor da placa-mãe, via HWiNFO)
};

enum class Verdict { Stable, Unstable, NoRealGain, Inconclusive };

enum class LossCause {
    None,
    PowerLimit,         // power limit no máximo
    Thermal,            // temperatura ou hotspot no teto
    HiddenInstability,  // clock/banda caindo sem limite atingido
    CpuBottleneck,      // uso da GPU < ~95%
    MemoryErrors,
    Crash
};

// Resultado de um degrau de teste.
struct ValidationResult {
    Verdict verdict = Verdict::Inconclusive;
    LossCause cause = LossCause::None;
    double setValue = 0.0;          // valor definido (ex.: 1450 MHz)
    double effectiveValue = 0.0;    // valor realmente operado (ex.: 1382 MHz)
    double expectedGainPct = 0.0;
    double measuredGainPct = 0.0;
    std::string explanation;        // por que o app decidiu isso
    std::string suggestion;         // o que o usuário deve fazer
};

const char* toString(GpuVendor v);
const char* toString(GpuFamily f);
const char* toString(Verdict v);
const char* toString(LossCause c);

}  // namespace ktn

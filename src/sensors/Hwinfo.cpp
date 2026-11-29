#include "sensors/Hwinfo.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace ktn {

namespace {

// Layout público da memória compartilhada do HWiNFO ("HWiNFO_SENS_SM2"),
// estruturas com #pragma pack(1). Lemos por deslocamento, e o tamanho de cada
// elemento vem do cabeçalho: versões novas acrescentam campos no fim e
// continuam compatíveis.
constexpr uint32_t kSignatureActive = 0x53695748;   // "HWiS"
constexpr uint32_t kSignatureDead = 0x44414544;     // "DEAD": HWiNFO fechou a memória
constexpr size_t kHeaderSize = 44;
constexpr size_t kNameLen = 128;
constexpr size_t kUnitLen = 16;
constexpr size_t kSensorMinSize = 8 + kNameLen * 2;                    // 264
constexpr size_t kReadingLabelOff = 12;
constexpr size_t kReadingUnitOff = kReadingLabelOff + kNameLen * 2;    // 268
constexpr size_t kReadingValueOff = kReadingUnitOff + kUnitLen;        // 284
constexpr size_t kReadingMinSize = kReadingValueOff + 8 * 4;           // 316

template <typename T>
T readAt(const uint8_t* p) {
    T v;
    std::memcpy(&v, p, sizeof(T));
    return v;
}

std::string readString(const uint8_t* p, size_t maxLen) {
    size_t n = 0;
    while (n < maxLen && p[n] != 0) ++n;
    return std::string(reinterpret_cast<const char*>(p), n);
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    // remove espaços nas pontas
    const auto b = s.find_first_not_of(' ');
    const auto e = s.find_last_not_of(' ');
    return b == std::string::npos ? std::string{} : s.substr(b, e - b + 1);
}

bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

template <typename T>
bool fill(std::optional<T>& field, double value) {
    if (field) return false;
    field = static_cast<T>(value);
    return true;
}

}  // namespace

std::optional<HwinfoSnapshot> parseHwinfoSharedMemory(const uint8_t* data, size_t size, std::string& error) {
    if (!data || size < kHeaderSize) { error = "bloco menor que o cabeçalho"; return std::nullopt; }

    const uint32_t sig = readAt<uint32_t>(data);
    if (sig == kSignatureDead) { error = "o HWiNFO desativou a memória compartilhada (limite de 12 h da versão gratuita?)"; return std::nullopt; }
    if (sig != kSignatureActive) { error = "assinatura inválida"; return std::nullopt; }

    HwinfoSnapshot snap;
    snap.version = readAt<uint32_t>(data + 4);
    snap.revision = readAt<uint32_t>(data + 8);
    snap.pollTimeUnix = readAt<int64_t>(data + 12);
    const uint64_t sensorOff = readAt<uint32_t>(data + 20);
    const uint64_t sensorSize = readAt<uint32_t>(data + 24);
    const uint64_t sensorCount = readAt<uint32_t>(data + 28);
    const uint64_t readingOff = readAt<uint32_t>(data + 32);
    const uint64_t readingSize = readAt<uint32_t>(data + 36);
    const uint64_t readingCount = readAt<uint32_t>(data + 40);

    if (sensorSize < kSensorMinSize || readingSize < kReadingMinSize) { error = "tamanho de elemento inesperado"; return std::nullopt; }
    if (sensorOff + sensorSize * sensorCount > size || readingOff + readingSize * readingCount > size) {
        error = "seções fora do bloco";
        return std::nullopt;
    }

    snap.sensors.reserve(sensorCount);
    for (uint64_t i = 0; i < sensorCount; ++i) {
        const uint8_t* p = data + sensorOff + i * sensorSize;
        snap.sensors.push_back({readAt<uint32_t>(p), readAt<uint32_t>(p + 4), readString(p + 8, kNameLen)});
    }

    snap.readings.reserve(readingCount);
    for (uint64_t i = 0; i < readingCount; ++i) {
        const uint8_t* p = data + readingOff + i * readingSize;
        HwinfoReading r;
        r.type = static_cast<HwinfoReadingType>(readAt<uint32_t>(p));
        r.sensorIndex = readAt<uint32_t>(p + 4);
        r.id = readAt<uint32_t>(p + 8);
        r.label = readString(p + kReadingLabelOff, kNameLen);
        r.unit = readString(p + kReadingUnitOff, kUnitLen);
        r.value = readAt<double>(p + kReadingValueOff);
        snap.readings.push_back(std::move(r));
    }
    return snap;
}

int enrichTelemetry(const HwinfoSnapshot& snap, GpuTelemetry& t, int gpuOrdinal) {
    // Sensores da GPU: "GPU [#0]: AMD Radeon RX 580: ..." (o HWiNFO pode ter mais de um por GPU).
    const std::string prefix = "gpu [#" + std::to_string(gpuOrdinal) + "]";
    std::vector<bool> isGpu(snap.sensors.size(), false);
    for (size_t i = 0; i < snap.sensors.size(); ++i) isGpu[i] = lower(snap.sensors[i].name).rfind(prefix, 0) == 0;

    int filled = 0;
    for (const auto& r : snap.readings) {
        if (r.sensorIndex >= snap.sensors.size()) continue;
        const std::string label = lower(r.label);
        const std::string unit = lower(r.unit);

        if (!isGpu[r.sensorIndex]) {
            // +12 V vem do sensor da placa-mãe (precisão varia por modelo).
            if (r.type == HwinfoReadingType::Voltage && (label == "+12v" || label == "12v" || label == "+12 v"))
                filled += fill(t.psu12V, r.value);
            continue;
        }

        switch (r.type) {
            case HwinfoReadingType::Temperature:
                if (has(label, "hot spot") || has(label, "hotspot")) filled += fill(t.hotspotC, r.value);
                else if (has(label, "memory")) filled += fill(t.memTemperatureC, r.value);
                else if (has(label, "vrm") || has(label, "vr vddc") || has(label, "vr soc")) filled += fill(t.vrmTemperatureC, r.value);
                else if (label == "gpu temperature") filled += fill(t.temperatureC, r.value);
                break;
            case HwinfoReadingType::Clock:
                if (has(label, "effective")) filled += fill(t.effectiveClockMHz, r.value);
                else if (label == "gpu clock") filled += fill(t.coreClockMHz, r.value);
                else if (label == "gpu memory clock") filled += fill(t.memClockMHz, r.value);
                break;
            case HwinfoReadingType::Voltage:
                if (has(label, "core voltage") || has(label, "vddc"))
                    filled += fill(t.coreVoltageMv, unit == "mv" ? r.value : r.value * 1000.0);
                break;
            case HwinfoReadingType::Power:
                if (has(label, "asic power") || has(label, "chip power") || has(label, "total board power") ||
                    has(label, "core power"))
                    filled += fill(t.powerW, r.value);
                break;
            case HwinfoReadingType::Fan:
                filled += fill(t.fanRpm, r.value);
                break;
            case HwinfoReadingType::Usage:
                if (label == "gpu utilization" || label == "gpu core load" || label == "gpu load")
                    filled += fill(t.gpuLoadPct, r.value);
                break;
            case HwinfoReadingType::Other:
            case HwinfoReadingType::None:
            case HwinfoReadingType::Current:
                if (has(label, "memory errors")) filled += fill(t.memoryErrors, std::max(0.0, r.value));
                break;
        }
    }
    return filled;
}

int enrichSystem(const HwinfoSnapshot& snap, SystemTelemetry& t) {
    std::vector<bool> isCpu(snap.sensors.size(), false);
    for (size_t i = 0; i < snap.sensors.size(); ++i) isCpu[i] = lower(snap.sensors[i].name).rfind("cpu [#0]", 0) == 0;

    int filled = 0;
    bool throttleSeen = false, throttling = false;
    for (const auto& r : snap.readings) {
        if (r.sensorIndex >= snap.sensors.size() || !isCpu[r.sensorIndex]) continue;
        const std::string label = lower(r.label);
        if (r.type == HwinfoReadingType::Temperature &&
            (label == "cpu package" || label == "cpu (tctl/tdie)" || label == "cpu die (average)" || label == "cpu (tdie)"))
            filled += fill(t.cpuTemperatureC, r.value);
        else if (r.type == HwinfoReadingType::Clock && label == "average effective clock")
            filled += fill(t.cpuClockMHz, r.value);
        else if (has(label, "thermal throttling") || has(label, "htc") || has(label, "prochot")) {
            // Indicadores Sim/Não do HWiNFO: 1 = ativo.
            throttleSeen = true;
            throttling = throttling || r.value >= 0.5;
        }
    }
    if (throttleSeen && !t.cpuThermalThrottling) {
        t.cpuThermalThrottling = throttling;
        ++filled;
    }
    return filled;
}

#if !defined(_WIN32)
struct HwinfoSource::Impl {};
HwinfoSource::HwinfoSource() : impl_(std::make_unique<Impl>()) {}
HwinfoSource::~HwinfoSource() = default;
bool HwinfoSource::open(std::string& error) {
    error = "HWiNFO disponível apenas no Windows";
    return false;
}
std::optional<HwinfoSnapshot> HwinfoSource::read(std::string& error) {
    error = "HWiNFO disponível apenas no Windows";
    return std::nullopt;
}
#endif

}  // namespace ktn

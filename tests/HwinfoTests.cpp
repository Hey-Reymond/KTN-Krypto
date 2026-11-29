#include <cstring>
#include <string>
#include <vector>

#include "MiniTest.hpp"
#include "sensors/Hwinfo.hpp"

using namespace ktn;

namespace {

// Monta um bloco no mesmo layout da memória compartilhada do HWiNFO.
// Usa elementos MAIORES que o mínimo, como as versões novas do HWiNFO.
struct FakeHwinfo {
    static constexpr size_t kHeader = 44;
    static constexpr size_t kSensorSize = 264 + 128;    // + nome UTF-8 das versões novas
    static constexpr size_t kReadingSize = 316 + 140;   // + campos extras
    struct Reading { uint32_t type, sensor; std::string label, unit; double value; };

    std::vector<std::string> sensors;
    std::vector<Reading> readings;
    uint32_t signature = 0x53695748;

    template <typename T>
    static void put(std::vector<uint8_t>& b, size_t off, T v) { std::memcpy(b.data() + off, &v, sizeof(T)); }
    static void putStr(std::vector<uint8_t>& b, size_t off, const std::string& s) { std::memcpy(b.data() + off, s.data(), s.size()); }

    std::vector<uint8_t> build() const {
        const size_t sensorOff = kHeader;
        const size_t readingOff = sensorOff + kSensorSize * sensors.size();
        std::vector<uint8_t> b(readingOff + kReadingSize * readings.size(), 0);
        put<uint32_t>(b, 0, signature);
        put<uint32_t>(b, 4, 2);
        put<uint32_t>(b, 8, 1);
        put<int64_t>(b, 12, 1764425021);
        put<uint32_t>(b, 20, static_cast<uint32_t>(sensorOff));
        put<uint32_t>(b, 24, static_cast<uint32_t>(kSensorSize));
        put<uint32_t>(b, 28, static_cast<uint32_t>(sensors.size()));
        put<uint32_t>(b, 32, static_cast<uint32_t>(readingOff));
        put<uint32_t>(b, 36, static_cast<uint32_t>(kReadingSize));
        put<uint32_t>(b, 40, static_cast<uint32_t>(readings.size()));
        for (size_t i = 0; i < sensors.size(); ++i) {
            const size_t o = sensorOff + i * kSensorSize;
            put<uint32_t>(b, o, 0xE0000000u + static_cast<uint32_t>(i));
            putStr(b, o + 8, sensors[i]);
            putStr(b, o + 136, "nome do usuario");
        }
        for (size_t i = 0; i < readings.size(); ++i) {
            const size_t o = readingOff + i * kReadingSize;
            const auto& r = readings[i];
            put<uint32_t>(b, o, r.type);
            put<uint32_t>(b, o + 4, r.sensor);
            put<uint32_t>(b, o + 8, static_cast<uint32_t>(i));
            putStr(b, o + 12, r.label);
            putStr(b, o + 140, "renomeado");
            putStr(b, o + 268, r.unit);
            put<double>(b, o + 284, r.value);
        }
        return b;
    }
};

FakeHwinfo rx580() {
    FakeHwinfo f;
    f.sensors = {"System: ASUS", "BIOSTAR H410MH (Nuvoton NCT5532D)", "GPU [#0]: AMD Radeon RX 580 2048SP: "};
    f.readings = {
        {1, 1, "CPU", "\xB0" "C", 45.0},
        {2, 1, "+12V", "V", 12.096},
        {1, 2, "GPU Temperature", "\xB0" "C", 66.0},
        {1, 2, "GPU VR VDDC Temperature", "\xB0" "C", 71.0},
        {2, 2, "GPU Core Voltage (VDDC)", "V", 1.050},
        {5, 2, "GPU ASIC Power", "W", 97.5},
        {6, 2, "GPU Clock", "MHz", 1340.0},
        {6, 2, "GPU Memory Clock", "MHz", 2000.0},
        {3, 2, "GPU Fan", "RPM", 1450.0},
        {8, 2, "GPU Memory Errors", "", 3.0},
    };
    return f;
}

}  // namespace

TEST(hwinfo_le_sensores_e_leituras) {
    const auto buf = rx580().build();
    std::string err;
    const auto snap = parseHwinfoSharedMemory(buf.data(), buf.size(), err);
    CHECK(snap.has_value());
    CHECK(snap->sensors.size() == 3);
    CHECK(snap->readings.size() == 10);
    CHECK(snap->sensors[2].name == "GPU [#0]: AMD Radeon RX 580 2048SP: ");   // nome original, não o do usuário
    CHECK(snap->readings[9].label == "GPU Memory Errors");
    CHECK(snap->readings[5].value == 97.5);
}

TEST(hwinfo_preenche_so_o_que_a_adl_nao_tem) {
    const auto buf = rx580().build();
    std::string err;
    const auto snap = parseHwinfoSharedMemory(buf.data(), buf.size(), err);

    GpuTelemetry t;
    t.temperatureC = 65.0;   // já veio da ADL
    t.powerW = 95.0;
    enrichTelemetry(*snap, t, 0);

    CHECK(*t.temperatureC == 65.0);          // ADL tem prioridade
    CHECK(*t.powerW == 95.0);
    CHECK(t.memoryErrors && *t.memoryErrors == 3);
    CHECK(t.vrmTemperatureC && *t.vrmTemperatureC == 71.0);
    CHECK(t.coreVoltageMv && *t.coreVoltageMv == 1050.0);   // V -> mV
    CHECK(t.fanRpm && *t.fanRpm == 1450.0);
    CHECK(t.psu12V && *t.psu12V == 12.096);  // da placa-mãe, não da GPU
    CHECK(!t.hotspotC.has_value());          // Polaris não tem hotspot
}

TEST(hwinfo_ignora_outra_gpu) {
    const auto buf = rx580().build();
    std::string err;
    const auto snap = parseHwinfoSharedMemory(buf.data(), buf.size(), err);
    GpuTelemetry t;
    enrichTelemetry(*snap, t, 1);   // GPU [#1] não existe
    CHECK(!t.memoryErrors.has_value());
    CHECK(t.psu12V.has_value());
}

TEST(hwinfo_rejeita_bloco_invalido) {
    std::string err;
    auto f = rx580();
    f.signature = 0x44414544;   // "DEAD"
    auto dead = f.build();
    CHECK(!parseHwinfoSharedMemory(dead.data(), dead.size(), err).has_value());
    CHECK(err.find("12 h") != std::string::npos);

    auto ok = rx580().build();
    CHECK(!parseHwinfoSharedMemory(ok.data(), 30, err).has_value());              // menor que o cabeçalho
    CHECK(!parseHwinfoSharedMemory(ok.data(), ok.size() - 100, err).has_value()); // seção cortada
    CHECK(!parseHwinfoSharedMemory(nullptr, 0, err).has_value());
}

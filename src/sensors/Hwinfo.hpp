#pragma once

// Leitura dos sensores do HWiNFO pela memória compartilhada ("Shared Memory
// Support" nas configurações do HWiNFO). Completa o que a ADL não expõe no
// Polaris: hotspot, temperatura da VRAM/VRM, erros de memória e +12 V.
//
// O driver de kernel é do HWiNFO; o KTN Krypto só lê a memória (user-mode).
// Na versão gratuita, o HWiNFO desliga a memória compartilhada após 12 horas.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/Types.hpp"
#include "sensors/System.hpp"

namespace ktn {

enum class HwinfoReadingType : uint32_t { None = 0, Temperature, Voltage, Fan, Current, Power, Clock, Usage, Other };

struct HwinfoSensor {
    uint32_t id = 0;
    uint32_t instance = 0;
    std::string name;        // nome original (em inglês), não o renomeado pelo usuário
};

struct HwinfoReading {
    HwinfoReadingType type = HwinfoReadingType::None;
    uint32_t sensorIndex = 0;
    uint32_t id = 0;
    std::string label;       // rótulo original, ex.: "GPU Memory Errors"
    std::string unit;
    double value = 0.0;
};

struct HwinfoSnapshot {
    uint32_t version = 0;
    uint32_t revision = 0;
    int64_t pollTimeUnix = 0;
    std::vector<HwinfoSensor> sensors;
    std::vector<HwinfoReading> readings;
};

// Interpreta uma cópia da memória compartilhada. Portável e testável.
// Devolve nullopt (com motivo em `error`) se o bloco não for válido.
std::optional<HwinfoSnapshot> parseHwinfoSharedMemory(const uint8_t* data, size_t size, std::string& error);

// Preenche campos VAZIOS de `t` com leituras do HWiNFO da GPU `gpuOrdinal`
// (0 = "GPU [#0]"). A ADL continua sendo a fonte principal do que ela expõe.
// Retorna quantos campos foram preenchidos.
int enrichTelemetry(const HwinfoSnapshot& snap, GpuTelemetry& t, int gpuOrdinal = 0);

// Preenche clock efetivo médio, temperatura e thermal throttling da CPU [#0].
int enrichSystem(const HwinfoSnapshot& snap, SystemTelemetry& t);

// Acesso à memória compartilhada (somente Windows).
class HwinfoSource {
public:
    HwinfoSource();
    ~HwinfoSource();
    HwinfoSource(const HwinfoSource&) = delete;
    HwinfoSource& operator=(const HwinfoSource&) = delete;

    bool open(std::string& error);
    std::optional<HwinfoSnapshot> read(std::string& error);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ktn

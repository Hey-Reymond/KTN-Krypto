#pragma once

// Detector de gargalo v1: decide pelo nível de utilização de cada componente
// numa janela de amostras. A v2 (M5) acrescenta frametime e GPU Busy do
// PresentMon e cruza cada stutter com o que subiu no mesmo instante.

#include <optional>
#include <string>
#include <vector>

#include "core/Types.hpp"
#include "sensors/System.hpp"

namespace ktn {

enum class BottleneckKind {
    Gpu,               // GPU no limite
    CpuSingleThread,   // um núcleo no limite, CPU total folgada
    CpuMultiThread,    // CPU inteira no limite
    NoneAtLimit,       // nada no limite: limite de FPS / V-Sync ou carga leve
    Inconclusive       // poucos dados
};

struct BottleneckThresholds {
    double gpuBound = 92.0;          // % de uso médio da GPU
    double coreBound = 88.0;         // % médio do núcleo mais ocupado (por amostra)
    double cpuBound = 85.0;          // % médio da CPU total
    double vramFull = 95.0;          // % da VRAM ocupada
    double ramFull = 92.0;           // % da RAM ocupada
    double hardFaultsHigh = 300.0;   // páginas lidas do disco por segundo
    double diskBusy = 85.0;          // % de tempo ativo do disco
    int minSamples = 5;
};

struct BottleneckReport {
    BottleneckKind kind = BottleneckKind::Inconclusive;
    std::string headline;                 // ex.: "Gargalo principal: CPU (thread única)"
    std::vector<std::string> evidence;    // números que sustentam a conclusão
    std::vector<std::string> alerts;      // causas prováveis de stutter (VRAM, RAM, disco, throttling)
    std::string advice;                   // o que isso significa para o OC

    std::optional<double> gpuLoadAvg;
    std::optional<double> cpuTotalAvg;
    std::optional<double> busiestCoreAvg;
    int samples = 0;
};

struct BottleneckInput {
    std::vector<GpuTelemetry> gpu;        // pode estar vazio (GPU sem suporte)
    std::vector<SystemTelemetry> system;
    std::optional<double> vramTotalMB;
};

BottleneckReport analyzeBottleneck(const BottleneckInput& in, const BottleneckThresholds& th = {});

const char* toString(BottleneckKind k);

}  // namespace ktn

#include "core/Bottleneck.hpp"

#include <algorithm>
#include <cstdio>
#include <functional>

namespace ktn {

namespace {

template <typename T, typename Get>
std::optional<double> average(const std::vector<T>& items, Get get) {
    double sum = 0;
    int n = 0;
    for (const auto& it : items) {
        if (const auto v = get(it)) { sum += *v; ++n; }
    }
    if (n == 0) return std::nullopt;
    return sum / n;
}

template <typename T, typename Get>
std::optional<double> maximum(const std::vector<T>& items, Get get) {
    std::optional<double> best;
    for (const auto& it : items)
        if (const auto v = get(it); v && (!best || *v > *best)) best = *v;
    return best;
}

std::string pct(double v) {
    char b[16];
    std::snprintf(b, sizeof(b), "%.0f%%", v);
    return b;
}

std::string num(double v, const char* unit) {
    char b[32];
    std::snprintf(b, sizeof(b), "%.0f%s", v, unit);
    return b;
}

}  // namespace

const char* toString(BottleneckKind k) {
    switch (k) {
        case BottleneckKind::Gpu: return "GPU";
        case BottleneckKind::CpuSingleThread: return "CPU (thread única)";
        case BottleneckKind::CpuMultiThread: return "CPU (todos os núcleos)";
        case BottleneckKind::NoneAtLimit: return "Nenhum componente no limite";
        case BottleneckKind::Inconclusive: return "Inconclusivo";
    }
    return "Inconclusivo";
}

BottleneckReport analyzeBottleneck(const BottleneckInput& in, const BottleneckThresholds& th) {
    BottleneckReport r;
    r.samples = static_cast<int>(std::max(in.gpu.size(), in.system.size()));

    r.gpuLoadAvg = average(in.gpu, [](const GpuTelemetry& t) { return t.gpuLoadPct; });
    r.cpuTotalAvg = average(in.system, [](const SystemTelemetry& t) { return t.cpuTotalPct; });
    // Média do núcleo mais ocupado EM CADA AMOSTRA: o Windows troca a thread de
    // núcleo o tempo todo, então a média por núcleo esconderia o gargalo.
    r.busiestCoreAvg = average(in.system, [](const SystemTelemetry& t) { return t.busiestCorePct(); });

    if (r.samples < th.minSamples || (!r.gpuLoadAvg && !r.cpuTotalAvg)) {
        r.kind = BottleneckKind::Inconclusive;
        r.headline = "Inconclusivo: poucas amostras";
        r.advice = "Rode por mais tempo com o jogo aberto.";
        return r;
    }

    if (r.gpuLoadAvg) r.evidence.push_back("GPU: " + pct(*r.gpuLoadAvg) + " de uso médio");
    if (r.cpuTotalAvg) r.evidence.push_back("CPU total: " + pct(*r.cpuTotalAvg));
    if (r.busiestCoreAvg) r.evidence.push_back("Núcleo mais ocupado: " + pct(*r.busiestCoreAvg) + " em média");

    // --- Veredito principal ---------------------------------------------------
    if (r.gpuLoadAvg && *r.gpuLoadAvg >= th.gpuBound) {
        r.kind = BottleneckKind::Gpu;
        r.advice = "A GPU é o limite: undervolt e overclock na GPU tendem a dar ganho real.";
    } else if (r.busiestCoreAvg && *r.busiestCoreAvg >= th.coreBound && (!r.cpuTotalAvg || *r.cpuTotalAvg < th.cpuBound)) {
        r.kind = BottleneckKind::CpuSingleThread;
        r.advice = "Um núcleo da CPU segura o jogo: OC na GPU vai render pouco aqui. "
                   "Undervolt ainda reduz temperatura e consumo sem perder FPS.";
    } else if (r.cpuTotalAvg && *r.cpuTotalAvg >= th.cpuBound) {
        r.kind = BottleneckKind::CpuMultiThread;
        r.advice = "A CPU inteira está no limite: OC na GPU vai render pouco. Feche programas em segundo plano.";
    } else if (r.gpuLoadAvg) {
        r.kind = BottleneckKind::NoneAtLimit;
        r.advice = "Nada está no limite: provavelmente há limite de FPS, V-Sync ou a carga é leve. "
                   "Desative o limite para medir o ganho de um OC.";
    } else {
        r.kind = BottleneckKind::Inconclusive;
        r.advice = "Sem dados da GPU: só dá para avaliar CPU, RAM e disco.";
    }
    r.headline = r.kind == BottleneckKind::Inconclusive ? std::string("Inconclusivo (sem dados da GPU)")
                                                        : std::string("Gargalo principal: ") + toString(r.kind);

    // --- Alertas de stutter (independem do veredito) ------------------------
    if (in.vramTotalMB && *in.vramTotalMB > 0) {
        if (const auto maxUsed = maximum(in.gpu, [](const GpuTelemetry& t) -> std::optional<double> {
                return t.vramUsedMB ? std::optional<double>(*t.vramUsedMB) : std::nullopt; })) {
            const double usedPct = 100.0 * *maxUsed / *in.vramTotalMB;
            if (usedPct >= th.vramFull)
                r.alerts.push_back("VRAM quase cheia (" + pct(usedPct) + "): texturas trocadas pela RAM causam stutter. Reduza a qualidade de textura.");
        }
    }
    if (const auto ram = maximum(in.system, [](const SystemTelemetry& t) { return t.ramUsedPct; }); ram && *ram >= th.ramFull)
        r.alerts.push_back("RAM quase cheia (" + pct(*ram) + "): o Windows passa a usar o disco e o jogo engasga.");
    if (const auto faults = average(in.system, [](const SystemTelemetry& t) { return t.hardFaultsPerSec; });
        faults && *faults >= th.hardFaultsHigh)
        r.alerts.push_back("Paginação alta (" + num(*faults, " páginas/s") + " lidas do disco): falta de RAM.");
    if (const auto disk = average(in.system, [](const SystemTelemetry& t) { return t.diskActivePct; }); disk && *disk >= th.diskBusy)
        r.alerts.push_back("Disco ocupado " + pct(*disk) + " do tempo: carregamento ou compilação de shaders.");
    const bool throttled = std::any_of(in.system.begin(), in.system.end(),
                                       [](const SystemTelemetry& t) { return t.cpuThermalThrottling.value_or(false); });
    if (throttled) r.alerts.push_back("A CPU entrou em thermal throttling: verifique cooler e pasta térmica.");

    return r;
}

}  // namespace ktn

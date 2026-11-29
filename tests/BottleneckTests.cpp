#include <algorithm>
#include <string>
#include <vector>

#include "MiniTest.hpp"
#include "core/Bottleneck.hpp"

using namespace ktn;

namespace {

BottleneckInput make(int n, double gpuLoad, std::vector<double> cores, double ramPct = 50, double disk = 5) {
    BottleneckInput in;
    for (int i = 0; i < n; ++i) {
        if (gpuLoad >= 0) {
            GpuTelemetry g;
            g.gpuLoadPct = gpuLoad;
            g.vramUsedMB = 3000;
            in.gpu.push_back(g);
        }
        SystemTelemetry s;
        // Gira o núcleo ocupado a cada amostra, como o agendador do Windows faz.
        std::vector<double> c = cores;
        if (!c.empty()) std::rotate(c.begin(), c.begin() + (i % static_cast<int>(c.size())), c.end());
        s.corePct = c;
        double sum = 0;
        for (double v : c) sum += v;
        s.cpuTotalPct = c.empty() ? 0 : sum / static_cast<double>(c.size());
        s.ramUsedPct = ramPct;
        s.diskActivePct = disk;
        in.system.push_back(s);
    }
    in.vramTotalMB = 8192;
    return in;
}

bool hasAlert(const BottleneckReport& r, const char* word) {
    for (const auto& a : r.alerts)
        if (a.find(word) != std::string::npos) return true;
    return false;
}

}  // namespace

TEST(gargalo_gpu) {
    const auto r = analyzeBottleneck(make(20, 98, {60, 40, 35, 30}));
    CHECK(r.kind == BottleneckKind::Gpu);
    CHECK(r.headline.find("GPU") != std::string::npos);
}

TEST(gargalo_cpu_thread_unica_mesmo_com_nucleo_girando) {
    // 16 threads, uma sempre no talo (em núcleos diferentes): total ~ 11%.
    std::vector<double> cores(16, 5.0);
    cores[0] = 99;
    const auto r = analyzeBottleneck(make(20, 60, cores));
    CHECK(r.kind == BottleneckKind::CpuSingleThread);
    CHECK(r.busiestCoreAvg && *r.busiestCoreAvg > 98);
    CHECK(r.cpuTotalAvg && *r.cpuTotalAvg < 20);
}

TEST(gargalo_cpu_todos_os_nucleos) {
    const auto r = analyzeBottleneck(make(20, 55, {95, 92, 90, 93}));
    CHECK(r.kind == BottleneckKind::CpuMultiThread);
}

TEST(nada_no_limite_sugere_limite_de_fps) {
    const auto r = analyzeBottleneck(make(20, 55, {50, 30, 20, 10}));
    CHECK(r.kind == BottleneckKind::NoneAtLimit);
    CHECK(r.advice.find("V-Sync") != std::string::npos);
}

TEST(sem_gpu_ainda_detecta_cpu_no_limite) {
    std::vector<double> cores(8, 3.0);
    cores[0] = 100;
    const auto r = analyzeBottleneck(make(10, -1, cores));
    CHECK(r.kind == BottleneckKind::CpuSingleThread);
}

TEST(sem_gpu_e_cpu_folgada_e_inconclusivo) {
    const auto r = analyzeBottleneck(make(10, -1, {20, 10}));
    CHECK(r.kind == BottleneckKind::Inconclusive);
}

TEST(poucas_amostras_e_inconclusivo) {
    const auto r = analyzeBottleneck(make(3, 99, {50}));
    CHECK(r.kind == BottleneckKind::Inconclusive);
}

TEST(alertas_de_stutter) {
    auto in = make(20, 98, {40, 40}, 95, 90);
    in.gpu.back().vramUsedMB = 8100;      // pico de VRAM
    in.system[3].hardFaultsPerSec = 9000;   // média alta
    in.system[5].cpuThermalThrottling = true;
    const auto r = analyzeBottleneck(in);
    CHECK(r.kind == BottleneckKind::Gpu);
    CHECK(hasAlert(r, "VRAM"));
    CHECK(hasAlert(r, "RAM quase cheia"));
    CHECK(hasAlert(r, "Paginação"));
    CHECK(hasAlert(r, "Disco"));
    CHECK(hasAlert(r, "throttling"));
}

TEST(sem_alertas_quando_tudo_folgado) {
    const auto r = analyzeBottleneck(make(20, 98, {40, 40}));
    CHECK(r.alerts.empty());
}

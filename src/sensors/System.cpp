#include "sensors/System.hpp"

#include <algorithm>
#include <cstdlib>
#include <tuple>

namespace ktn {

int SystemTelemetry::busiestCore() const {
    if (corePct.empty()) return -1;
    return static_cast<int>(std::max_element(corePct.begin(), corePct.end()) - corePct.begin());
}

std::optional<double> SystemTelemetry::busiestCorePct() const {
    const int i = busiestCore();
    if (i < 0) return std::nullopt;
    return corePct[static_cast<size_t>(i)];
}

CoreUsage parseCoreInstances(const std::vector<CounterInstance>& instances) {
    CoreUsage out;
    std::vector<std::tuple<long, long, double>> cores;   // (grupo, índice, valor)

    for (const auto& inst : instances) {
        const auto clamped = std::clamp(inst.value, 0.0, 100.0);   // "% Processor Utility" passa de 100 com turbo
        if (inst.name == "_Total") { out.total = clamped; continue; }
        if (inst.name.find("_Total") != std::string::npos) continue;   // "0,_Total": total de um grupo

        const auto comma = inst.name.find(',');
        const std::string groupText = comma == std::string::npos ? "0" : inst.name.substr(0, comma);
        const std::string indexText = comma == std::string::npos ? inst.name : inst.name.substr(comma + 1);
        char* end1 = nullptr;
        char* end2 = nullptr;
        const long group = std::strtol(groupText.c_str(), &end1, 10);
        const long index = std::strtol(indexText.c_str(), &end2, 10);
        if (groupText.empty() || indexText.empty() || *end1 != '\0' || *end2 != '\0') continue;
        cores.emplace_back(group, index, clamped);
    }

    std::sort(cores.begin(), cores.end());
    for (const auto& c : cores) out.cores.push_back(std::get<2>(c));

    if (!out.total && !out.cores.empty()) {
        double sum = 0;
        for (double v : out.cores) sum += v;
        out.total = sum / static_cast<double>(out.cores.size());
    }
    return out;
}

#if !defined(_WIN32)
struct SystemMonitor::Impl {};
SystemMonitor::SystemMonitor() : impl_(std::make_unique<Impl>()) {}
SystemMonitor::~SystemMonitor() = default;
bool SystemMonitor::open(std::string& error) {
    error = "monitor de sistema disponível apenas no Windows";
    return false;
}
CpuInfo SystemMonitor::cpuInfo() const { return {}; }
SystemTelemetry SystemMonitor::read() {
    SystemTelemetry t;
    t.timestamp = std::chrono::system_clock::now();
    return t;
}
#endif

}  // namespace ktn

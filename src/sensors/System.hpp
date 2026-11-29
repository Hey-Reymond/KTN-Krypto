#pragma once

// Telemetria do sistema (CPU, RAM, disco) para o detector de gargalo.
// No Windows usa os contadores de desempenho (PDH) pelos nomes em inglês,
// que funcionam em qualquer idioma do sistema. 100% user-mode.

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ktn {

struct CpuInfo {
    std::string name;            // ex.: "Intel(R) Xeon(R) CPU E5-2650 v2 @ 2.60GHz"
    int logicalCores = 0;
    int physicalCores = 0;
    std::optional<int> baseClockMHz;
};

struct SystemTelemetry {
    std::chrono::system_clock::time_point timestamp{};
    std::optional<double> cpuTotalPct;
    std::vector<double> corePct;            // por núcleo lógico, na ordem do Windows
    std::optional<double> cpuClockMHz;      // clock médio real (PDH; HWiNFO só se faltar)
    std::optional<double> cpuTemperatureC;  // HWiNFO
    std::optional<bool> cpuThermalThrottling;
    std::optional<double> ramTotalMB;
    std::optional<double> ramAvailableMB;
    std::optional<double> ramUsedPct;
    std::optional<double> commitUsedPct;    // memória comprometida / limite (RAM + arquivo de paginação)
    std::optional<double> hardFaultsPerSec; // páginas lidas do disco por segundo (Pages Input/sec)
    std::optional<double> diskActivePct;    // 100 - % de tempo ocioso (todos os discos físicos)
    std::optional<double> diskQueueLength;

    // Núcleo mais ocupado nesta amostra (-1 se não houver dados).
    int busiestCore() const;
    std::optional<double> busiestCorePct() const;
};

// Resultado da leitura de um contador com curinga, ex.: "\Processor Information(*)\...".
struct CounterInstance {
    std::string name;    // "0,3", "0,_Total", "_Total", "5"
    double value = 0.0;
};

struct CoreUsage {
    std::optional<double> total;
    std::vector<double> cores;
};

// Ordena as instâncias por (grupo, índice) e separa o total. Portável e testável.
CoreUsage parseCoreInstances(const std::vector<CounterInstance>& instances);

class SystemMonitor {
public:
    SystemMonitor();
    ~SystemMonitor();
    SystemMonitor(const SystemMonitor&) = delete;
    SystemMonitor& operator=(const SystemMonitor&) = delete;

    bool open(std::string& error);
    CpuInfo cpuInfo() const;
    SystemTelemetry read();   // espera no mínimo 250 ms entre coletas para o uso ser confiável

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ktn

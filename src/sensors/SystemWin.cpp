// Monitor de sistema no Windows: PDH (contadores de desempenho) + APIs Win32.

#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>

#include <algorithm>
#include <chrono>
#include <thread>
#include <vector>

#include "sensors/System.hpp"

namespace ktn {

namespace {

std::string toUtf8(const wchar_t* w) {
    if (!w) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

std::string trim(std::string s) {
    const auto b = s.find_first_not_of(' ');
    const auto e = s.find_last_not_of(' ');
    return b == std::string::npos ? std::string{} : s.substr(b, e - b + 1);
}

std::optional<double> readSingle(PDH_HCOUNTER c) {
    if (!c) return std::nullopt;
    PDH_FMT_COUNTERVALUE v{};
    if (PdhGetFormattedCounterValue(c, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, nullptr, &v) != ERROR_SUCCESS) return std::nullopt;
    if (v.CStatus != PDH_CSTATUS_VALID_DATA && v.CStatus != PDH_CSTATUS_NEW_DATA) return std::nullopt;
    return v.doubleValue;
}

std::vector<CounterInstance> readArray(PDH_HCOUNTER c) {
    std::vector<CounterInstance> out;
    if (!c) return out;
    DWORD bytes = 0, count = 0;
    if (PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, nullptr) != static_cast<PDH_STATUS>(PDH_MORE_DATA))
        return out;
    std::vector<unsigned char> buf(bytes);
    auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buf.data());
    if (PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, items) != ERROR_SUCCESS)
        return out;
    for (DWORD i = 0; i < count; ++i) {
        if (items[i].FmtValue.CStatus != PDH_CSTATUS_VALID_DATA && items[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA) continue;
        out.push_back({toUtf8(items[i].szName), items[i].FmtValue.doubleValue});
    }
    return out;
}

CpuInfo queryCpuInfo() {
    CpuInfo info;
    info.logicalCores = static_cast<int>(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));

    DWORD len = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &len);
    if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && len > 0) {
        std::vector<unsigned char> buf(len);
        auto* base = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buf.data());
        if (GetLogicalProcessorInformationEx(RelationProcessorCore, base, &len)) {
            for (DWORD off = 0; off < len;) {
                auto* item = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buf.data() + off);
                if (item->Relationship == RelationProcessorCore) ++info.physicalCores;
                off += item->Size;
            }
        }
    }

    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &key) == ERROR_SUCCESS) {
        wchar_t name[256] = {};
        DWORD size = sizeof(name) - sizeof(wchar_t);
        if (RegQueryValueExW(key, L"ProcessorNameString", nullptr, nullptr, reinterpret_cast<BYTE*>(name), &size) == ERROR_SUCCESS)
            info.name = trim(toUtf8(name));
        DWORD mhz = 0;
        size = sizeof(mhz);
        if (RegQueryValueExW(key, L"~MHz", nullptr, nullptr, reinterpret_cast<BYTE*>(&mhz), &size) == ERROR_SUCCESS && mhz > 0)
            info.baseClockMHz = static_cast<int>(mhz);
        RegCloseKey(key);
    }
    return info;
}

}  // namespace

struct SystemMonitor::Impl {
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER cores = nullptr;        // \Processor Information(*)\% Processor Utility (ou % Processor Time)
    PDH_HCOUNTER diskIdle = nullptr;     // \PhysicalDisk(_Total)\% Idle Time
    PDH_HCOUNTER diskQueue = nullptr;    // \PhysicalDisk(_Total)\Avg. Disk Queue Length
    PDH_HCOUNTER pagesInput = nullptr;   // \Memory\Pages Input/sec
    PDH_HCOUNTER committed = nullptr;    // \Memory\% Committed Bytes In Use
    PDH_HCOUNTER performance = nullptr;  // \Processor Information(_Total)\% Processor Performance
    CpuInfo cpu;
    std::chrono::steady_clock::time_point lastCollect{};

    ~Impl() { if (query) PdhCloseQuery(query); }

    PDH_HCOUNTER add(const wchar_t* path) {
        PDH_HCOUNTER c = nullptr;
        return PdhAddEnglishCounterW(query, path, 0, &c) == ERROR_SUCCESS ? c : nullptr;
    }
};

SystemMonitor::SystemMonitor() : impl_(std::make_unique<Impl>()) {}
SystemMonitor::~SystemMonitor() = default;

bool SystemMonitor::open(std::string& error) {
    auto& d = *impl_;
    d.cpu = queryCpuInfo();
    if (PdhOpenQueryW(nullptr, 0, &d.query) != ERROR_SUCCESS) {
        error = "PdhOpenQuery falhou";
        return false;
    }
    // "% Processor Utility" é o que o Gerenciador de Tarefas mostra (considera turbo);
    // não existe em sistemas antigos, então caímos para "% Processor Time".
    d.cores = d.add(L"\\Processor Information(*)\\% Processor Utility");
    if (!d.cores) d.cores = d.add(L"\\Processor Information(*)\\% Processor Time");
    if (!d.cores) d.cores = d.add(L"\\Processor(*)\\% Processor Time");
    d.diskIdle = d.add(L"\\PhysicalDisk(_Total)\\% Idle Time");
    d.diskQueue = d.add(L"\\PhysicalDisk(_Total)\\Avg. Disk Queue Length");
    d.pagesInput = d.add(L"\\Memory\\Pages Input/sec");
    d.committed = d.add(L"\\Memory\\% Committed Bytes In Use");
    // Clock real da CPU sem driver: "% Processor Performance" x clock base
    // (mesma conta do Gerenciador de Tarefas; passa de 100% com turbo).
    d.performance = d.add(L"\\Processor Information(_Total)\\% Processor Performance");

    if (!d.cores) {
        error = "contadores de CPU indisponíveis (contadores de desempenho do Windows desativados?)";
        return false;
    }
    PdhCollectQueryData(d.query);   // contadores de taxa precisam de duas coletas
    d.lastCollect = std::chrono::steady_clock::now();
    return true;
}

CpuInfo SystemMonitor::cpuInfo() const { return impl_->cpu; }

SystemTelemetry SystemMonitor::read() {
    auto& d = *impl_;
    SystemTelemetry t;
    t.timestamp = std::chrono::system_clock::now();

    // Uso é medido entre duas coletas: com intervalo curto demais o valor é ruído
    // (ex.: 100% num núcleo logo após abrir). Garante pelo menos 250 ms.
    constexpr auto kMinInterval = std::chrono::milliseconds(250);
    const auto elapsed = std::chrono::steady_clock::now() - d.lastCollect;
    if (elapsed < kMinInterval) std::this_thread::sleep_for(kMinInterval - elapsed);

    if (d.query && PdhCollectQueryData(d.query) == ERROR_SUCCESS) {
        d.lastCollect = std::chrono::steady_clock::now();
        const auto usage = parseCoreInstances(readArray(d.cores));
        t.cpuTotalPct = usage.total;
        t.corePct = usage.cores;
        if (const auto idle = readSingle(d.diskIdle)) t.diskActivePct = std::clamp(100.0 - *idle, 0.0, 100.0);
        t.diskQueueLength = readSingle(d.diskQueue);
        t.hardFaultsPerSec = readSingle(d.pagesInput);
        t.commitUsedPct = readSingle(d.committed);
        if (const auto perf = readSingle(d.performance); perf && *perf > 0 && d.cpu.baseClockMHz)
            t.cpuClockMHz = *perf / 100.0 * *d.cpu.baseClockMHz;
    }

    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem)) {
        t.ramTotalMB = static_cast<double>(mem.ullTotalPhys) / (1024.0 * 1024.0);
        t.ramAvailableMB = static_cast<double>(mem.ullAvailPhys) / (1024.0 * 1024.0);
        t.ramUsedPct = 100.0 * (1.0 - static_cast<double>(mem.ullAvailPhys) / static_cast<double>(mem.ullTotalPhys));
    }
    return t;
}

}  // namespace ktn

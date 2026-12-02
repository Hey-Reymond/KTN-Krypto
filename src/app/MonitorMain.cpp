// KTN Krypto — M1: monitor de console.
//
// Objetivo do M1: provar, na GPU real, o que a API do driver entrega
// (clocks, tensões, faixas, sensores) antes de construir a interface.
//
// Uso:
//   ktn_monitor                      monitora a cada 500 ms até Ctrl+C
//   ktn_monitor --interval 1000      intervalo em ms
//   ktn_monitor --samples 20         para depois de N amostras
//   ktn_monitor --csv log.csv        grava as amostras em CSV
//   ktn_monitor --report gpu.json    grava um relatório (info, faixas, perfil, amostras)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "backends/BackendFactory.hpp"
#include "core/Bottleneck.hpp"
#include "core/TelemetryCsv.hpp"
#include "core/Types.hpp"
#include "platform/Rebar.hpp"
#include "platform/Smbios.hpp"
#include "sensors/Hwinfo.hpp"
#include "sensors/System.hpp"
#include "watchdog/CrashEvents.hpp"
#include "watchdog/Watchdog.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

using namespace ktn;

namespace {

std::atomic<bool> g_stop{false};

void onSignal(int) { g_stop = true; }

// Texto UTF-8 de um caminho (para imprimir e logar com acentos).
std::string utf8(const std::filesystem::path& p) {
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

// --- Diagnóstico: etapa atual + log em disco -------------------------------
// Se o programa travar ou fechar sozinho, o log mostra a última etapa.
std::atomic<const char*> g_stage{"início"};
std::filesystem::path g_logPath;

void logLine(const std::string& text) {
    if (g_logPath.empty()) return;
    std::ofstream out(g_logPath, std::ios::app);
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
    out << buf << "  " << text << "\n";
}

void stage(const char* name) {
    g_stage = name;
    logLine(std::string("etapa: ") + name);
}

#if defined(_WIN32)
// Aberto com dois cliques = este processo é o único usando o console.
bool launchedByDoubleClick() {
    DWORD ids[2];
    return GetConsoleProcessList(ids, 2) == 1;
}

std::filesystem::path exeDir() {
    wchar_t buf[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n == 0 || n == MAX_PATH) return std::filesystem::current_path();
    return std::filesystem::path(buf).parent_path();
}
#else
bool launchedByDoubleClick() { return false; }
std::filesystem::path exeDir() { return std::filesystem::current_path(); }
#endif

bool g_waitOnExit = false;

void waitOnExitIfNeeded() {
    if (!g_waitOnExit) return;
    std::cout << "\nPressione Enter para fechar...";
    std::cout.flush();
    std::string dummy;
    std::getline(std::cin, dummy);
}

#if defined(_WIN32)
// Crash nativo (ex.: falha dentro da DLL do driver): mostra a etapa e o código
// em vez de a janela simplesmente sumir.
LONG WINAPI onCrash(EXCEPTION_POINTERS* info) {
    char msg[160];
    std::snprintf(msg, sizeof(msg), "Erro fatal 0x%08lX na etapa \"%s\"",
                  static_cast<unsigned long>(info->ExceptionRecord->ExceptionCode), g_stage.load());
    std::fprintf(stderr, "\n%s\n", msg);
    logLine(msg);
    std::cerr << "Detalhes salvos em: " << utf8(g_logPath) << "\n";
    waitOnExitIfNeeded();
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

struct Options {
    int intervalMs = 500;
    int samples = 0;   // 0 = infinito
    std::filesystem::path csvPath;
    std::filesystem::path reportPath;
};

void printUsage() {
    std::cout << "Uso: ktn_monitor [--interval ms] [--samples N] [--csv arquivo.csv] [--report arquivo.json]\n";
}

std::optional<Options> parseArgs(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::optional<std::string> {
            if (i + 1 >= argc) return std::nullopt;
            return std::string(argv[++i]);
        };
        if (a == "--help" || a == "-h") { printUsage(); return std::nullopt; }
        auto v = next();
        if (!v) { std::cerr << "Falta o valor de " << a << "\n"; return std::nullopt; }
        try {
            if (a == "--interval") o.intervalMs = std::max(100, std::stoi(*v));
            else if (a == "--samples") o.samples = std::max(0, std::stoi(*v));
            else if (a == "--csv") o.csvPath = *v;
            else if (a == "--report") o.reportPath = *v;
            else { std::cerr << "Opção desconhecida: " << a << "\n"; printUsage(); return std::nullopt; }
        } catch (const std::exception&) {
            std::cerr << "Valor inválido para " << a << ": " << *v << "\n";
            return std::nullopt;
        }
    }
    return o;
}

template <typename T>
std::string fmt(const std::optional<T>& v, const char* unit, int decimals = 0) {
    if (!v) return "--";
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.*f%s", decimals, static_cast<double>(*v), unit);
    return buf;
}

std::string hex(uint32_t v, int width) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%0*X", width, v);
    return buf;
}

std::string rangeText(const Range& r, const char* unit) {
    if (!r.valid()) return "não suportado";
    return std::to_string(r.min) + " a " + std::to_string(r.max) + unit + " (passo " + std::to_string(r.step) + ")";
}

template <typename T>
nlohmann::json opt(const std::optional<T>& v) { return v ? nlohmann::json(*v) : nlohmann::json(nullptr); }

nlohmann::json toJson(const Range& r) { return {{"min", r.min}, {"max", r.max}, {"step", r.step}}; }

nlohmann::json toJson(const GpuInfo& g) {
    return {{"name", g.name}, {"vendor", toString(g.vendor)}, {"family", toString(g.family)},
            {"pci_vendor_id", hex(g.pciVendorId, 4)}, {"pci_device_id", hex(g.pciDeviceId, 4)},
            {"pci_subsystem_id", hex(g.pciSubsystemId, 8)}, {"pci_revision", hex(g.pciRevision, 2)},
            {"bus", g.busNumber}, {"memory_type", g.memoryType}, {"memory_bytes", g.memoryBytes},
            {"compute_units", opt(g.computeUnits)}, {"shaders", opt(g.shaders)},
            {"overdrive_version", g.overdriveVersion}, {"backend", g.backendName}};
}

nlohmann::json toJson(const GpuTelemetry& t) {
    return {{"core_mhz", opt(t.coreClockMHz)}, {"mem_mhz", opt(t.memClockMHz)},
            {"load_pct", opt(t.gpuLoadPct)}, {"temp_c", opt(t.temperatureC)},
            {"vddc_mv", opt(t.coreVoltageMv)}, {"power_w", opt(t.powerW)},
            {"fan_rpm", opt(t.fanRpm)}, {"fan_pct", opt(t.fanPct)},
            {"core_level", opt(t.currentCoreLevel)}, {"mem_level", opt(t.currentMemLevel)},
            {"pcie_lanes", opt(t.pcieLanes)}, {"pcie_max_lanes", opt(t.pcieMaxLanes)},
            {"vram_used_mb", opt(t.vramUsedMB)}, {"hotspot_c", opt(t.hotspotC)},
            {"mem_temp_c", opt(t.memTemperatureC)}, {"vrm_temp_c", opt(t.vrmTemperatureC)},
            {"effective_mhz", opt(t.effectiveClockMHz)}, {"mem_errors", opt(t.memoryErrors)},
            {"psu_12v", opt(t.psu12V)}};
}

nlohmann::json levelsJson(const std::vector<PerfLevel>& levels) {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& l : levels)
        arr.push_back({{"index", l.index}, {"mhz", l.clockMHz}, {"mv", l.voltageMv}, {"enabled", l.enabled}});
    return arr;
}

void printLevels(const char* title, const std::vector<PerfLevel>& levels) {
    std::cout << "  " << title << ":\n";
    if (levels.empty()) { std::cout << "    (não disponível)\n"; return; }
    for (const auto& l : levels)
        std::printf("    P%d  %5d MHz  %5d mV%s\n", l.index, l.clockMHz, l.voltageMv, l.enabled ? "" : "  (desativado)");
}

int64_t nowUnix() {
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

std::string localTimeText(int64_t unix) {
    const auto t = static_cast<std::time_t>(unix);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%d/%m/%Y %H:%M:%S", std::localtime(&t));
    return buf;
}

void printEvents(const std::vector<CrashEvent>& events, size_t maxShown) {
    const size_t start = events.size() > maxShown ? events.size() - maxShown : 0;
    for (size_t i = start; i < events.size(); ++i) {
        const auto& e = events[i];
        std::cout << "    " << localTimeText(e.timeUnix) << "  " << describe(e.kind);
        if (!e.detail.empty() && e.kind == CrashEventKind::DriverTimeout) std::cout << " [" << e.detail << "]";
        std::cout << "\n";
    }
}

nlohmann::json eventsJson(const std::vector<CrashEvent>& events) {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& e : events)
        arr.push_back({{"time_utc", toIsoUtc(e.timeUnix)}, {"kind", describe(e.kind)},
                       {"provider", e.provider}, {"event_id", e.eventId}, {"detail", e.detail}});
    return arr;
}

// Exibe o resultado do watchdog. Retorna false se o usuário precisa agir antes.
bool handleWatchdog(Watchdog& wd) {
    const auto report = wd.checkOnStartup();
    switch (report.action) {
        case StartupAction::CleanStart:
            std::cout << "[watchdog] " << report.message << "\n";
            return true;
        case StartupAction::RecoverAfterCrash:
        case StartupAction::StateCorrupted:
            std::cout << "\n[watchdog] ATENÇÃO: " << report.message << "\n";
            if (report.action == StartupAction::RecoverAfterCrash && report.previous.startedAtUnix > 0) {
                std::string err;
                const auto events = queryCrashEvents(report.previous.startedAtUnix - 60, err);
                if (!events.empty()) {
                    std::cout << "  O Windows registrou durante o teste:\n";
                    printEvents(events, 5);
                    for (const auto& e : events) logLine(std::string("crash no teste: ") + describe(e.kind));
                } else {
                    std::cout << "  Nenhum TDR/tela azul registrado: provavelmente o app foi fechado à força.\n";
                }
            }
            std::cout << "Depois de restaurar, pressione Enter para confirmar...";
            std::cin.get();
            wd.acknowledgeRecovery();
            return true;
    }
    return true;
}

}  // namespace

int run(const Options& o) {
    const Options* opts = &o;
    try {
        std::cout << "KTN Krypto — monitor 0.2.0\n\n";

        stage("watchdog");

        Watchdog watchdog(Watchdog::defaultDataDir() / "state.json");
        handleWatchdog(watchdog);

        stage("lendo Log de Eventos");
        std::string eventsError;
        const auto recentCrashes = queryCrashEvents(nowUnix() - 7 * 86400, eventsError);
        if (eventsError.empty()) {
            std::cout << "[eventos] Crashes e erros de hardware nos últimos 7 dias: " << recentCrashes.size() << "\n";
            printEvents(recentCrashes, 5);
        } else {
            std::cout << "[eventos] " << eventsError << "\n";
            logLine("eventos: " + eventsError);
        }

        stage("conectando ao HWiNFO");
        HwinfoSource hwinfo;
        std::string hwinfoError;
        const bool hwinfoOk = hwinfo.open(hwinfoError);
        std::cout << "[hwinfo] " << (hwinfoOk ? std::string("conectado (sensores extras: hotspot, VRAM, erros de memória, +12 V)")
                                              : hwinfoError) << "\n";
        if (!hwinfoOk) logLine("hwinfo: " + hwinfoError);

        stage("lendo CPU, RAM e disco");
        SystemMonitor sysmon;
        std::string sysError;
        const bool sysOk = sysmon.open(sysError);
        if (sysOk) {
            const auto cpu = sysmon.cpuInfo();
            std::cout << "[sistema] CPU: " << (cpu.name.empty() ? std::string("desconhecida") : cpu.name) << " — "
                      << cpu.physicalCores << " núcleos / " << cpu.logicalCores << " threads"
                      << (cpu.baseClockMHz ? ", base " + std::to_string(*cpu.baseClockMHz) + " MHz" : std::string()) << "\n";
        } else {
            std::cout << "[sistema] " << sysError << "\n";
            logLine("sistema: " + sysError);
        }

        stage("carregando driver AMD (ADL)");
        auto selection = selectBackend();
        IGpuBackend* backend = selection.backend.get();
        std::vector<GpuInfo> gpus;
        if (!backend) {
            std::cout << "\nNenhum backend de GPU disponível:\n";
            for (const auto& a : selection.attempts) {
                std::cout << "  - " << a << "\n";
                logLine("backend falhou: " + a);
            }
            if (!sysOk) return 2;
            std::cout << "Continuando só com CPU, RAM e disco.\n";
        } else {
            gpus = backend->adapters();
        }
        const bool haveGpu = backend && !gpus.empty();
        const GpuInfo gpu = haveGpu ? gpus.front() : GpuInfo{};

        if (haveGpu) {
            std::cout << "\nBackend: " << backend->name() << "\n";
            std::cout << "GPU: " << gpu.name << " (" << toString(gpu.family) << ")\n";
            std::cout << "  PCI " << hex(gpu.pciVendorId, 4) << ":" << hex(gpu.pciDeviceId, 4)
                      << "  subsistema " << hex(gpu.pciSubsystemId, 8) << "  rev " << hex(gpu.pciRevision, 2) << "\n";
            std::cout << "  Shaders: " << fmt(gpu.shaders, "") << "  CUs: " << fmt(gpu.computeUnits, "") << "\n";
            std::cout << "  Memória: " << gpu.memoryType << "  " << (gpu.memoryBytes >> 20) << " MB\n";
            std::cout << "  Overdrive: versão " << gpu.overdriveVersion
                      << (gpu.overdriveVersion == 7 ? " (OverdriveN)" : "") << "\n";
            if (gpus.size() > 1) std::cout << "  (+" << gpus.size() - 1 << " GPU(s) adicionais; lendo só a primeira)\n";
        }
        // Ajuste guiado exige OverdriveN (7, Polaris/Vega) ou Overdrive8 (RDNA, via ADLX no futuro).
        const bool supported = haveGpu && gpu.overdriveVersion >= 7;
        if (haveGpu && !supported) {
            std::cout << "\n  [!] GPU NÃO SUPORTADA para ajuste guiado.\n"
                      << "      Ela usa Overdrive " << gpu.overdriveVersion
                      << ", de uma geração anterior ao Polaris. O KTN Krypto suporta\n"
                      << "      Radeon RX 400/500 (Polaris) em diante. Sensores desta placa ainda não são lidos.\n";
            logLine("GPU não suportada: overdrive " + std::to_string(gpu.overdriveVersion));
        }

        // --- Plataforma: RAM/XMP e ReBAR ---------------------------------------
        stage("lendo plataforma (SMBIOS, ReBAR)");
        std::cout << "\nPlataforma:\n";
        std::string smbiosError;
        const auto smbios = readSmbios(smbiosError);
        std::optional<MemoryReport> memReport;
        if (smbios) {
            if (!smbios->boardProduct.empty())
                std::cout << "  Placa-mãe: " << smbios->boardManufacturer << " " << smbios->boardProduct << "\n";
            for (const auto& m : smbios->modules)
                std::cout << "  RAM " << (m.locator.empty() ? m.bankLocator : m.locator) << ": " << m.sizeMB / 1024 << " GB "
                          << m.type << "  " << m.manufacturer << " " << m.partNumber << "  (rodando a "
                          << m.configuredMTs << " MT/s)\n";
            memReport = assessMemory(*smbios);
            std::cout << "  " << memReport->headline << "\n";
            if (!memReport->advice.empty()) std::cout << "    → " << memReport->advice << "\n";
        } else {
            std::cout << "  RAM: " << smbiosError << "\n";
            logLine("smbios: " + smbiosError);
        }
        std::optional<RebarReport> rebar;
        if (haveGpu) {
            rebar = assessRebar(probeRebar(gpu));
            std::cout << "  " << rebar->headline << "\n";
            if (!rebar->advice.empty()) std::cout << "    → " << rebar->advice << "\n";
        }

        std::optional<GpuCapabilities> caps;
        std::optional<GpuProfile> profile;
        if (haveGpu) {
            stage("lendo faixas (capabilities)");
            caps = backend->capabilities(gpu.adapterIndex);
            std::cout << "\nFaixas permitidas pelo driver:\n";
            if (caps) {
                std::cout << "  Clock do núcleo: " << rangeText(caps->coreClockMHz, " MHz") << "\n"
                          << "  Clock da VRAM:   " << rangeText(caps->memClockMHz, " MHz") << "\n"
                          << "  Tensão:          " << rangeText(caps->voltageMv, " mV") << "\n"
                          << "  Power limit:     " << rangeText(caps->powerLimitPct, " %") << "\n"
                          << "  Temp. máxima:    " << rangeText(caps->maxOperatingTempC, " °C") << "\n"
                          << "  Timing da VRAM:  " << (caps->memoryTimingSupported ? "ajustável" : "não suportado") << "\n";
            } else {
                std::cout << "  (não disponível para esta GPU)\n";
            }

            stage("lendo ajuste aplicado");
            profile = backend->appliedProfile(gpu.adapterIndex);
            std::cout << "\nAjuste aplicado agora:\n";
            if (profile) {
                printLevels("Núcleo", profile->coreLevels);
                printLevels("VRAM", profile->memLevels);
                std::cout << "  Power limit: " << fmt(profile->powerLimitPct, " %") << "\n"
                          << "  Timing da VRAM: " << fmt(profile->memoryTimingLevel, "") << "\n";
            } else {
                std::cout << "  (não disponível)\n";
            }
        }

        std::optional<TelemetryCsv> csv;
        if (supported && !opts->csvPath.empty()) {
            csv.emplace(opts->csvPath);
            if (!csv->isOpen()) std::cerr << "Aviso: não foi possível abrir " << utf8(opts->csvPath) << "\n";
        }

        nlohmann::json samplesJson = nlohmann::json::array();
        nlohmann::json systemJson = nlohmann::json::array();
        std::vector<GpuTelemetry> gpuSamples;
        std::vector<SystemTelemetry> sysSamples;

        if (haveGpu && !supported) std::cout << "\n(Sensores da GPU pulados: nenhum disponível nesta placa.)\n";
        std::cout << "\n";
        if (supported) std::cout << "  Núcleo    VRAM      Uso   Temp   Hotspot VDDC     Potência ErrVRAM";
        if (sysOk) std::cout << (supported ? " | " : "  ") << "CPU   Núcleo+     Clock     RAM   Disco";
        std::cout << "\n";

        stage("lendo sensores");
        const bool sampling = supported || sysOk;
        for (int n = 0; sampling && !g_stop && (opts->samples == 0 || n < opts->samples); ++n) {
            std::optional<HwinfoSnapshot> snap;
            if (hwinfoOk) {
                std::string err;
                snap = hwinfo.read(err);
            }

            std::string line = "  ";
            if (supported) {
                auto t = backend->readTelemetry(gpu.adapterIndex);
                if (snap) enrichTelemetry(*snap, t, 0);
                char buf[160];
                std::snprintf(buf, sizeof(buf), "%-9s %-9s %-5s %-6s %-7s %-8s %-8s %-7s",
                              fmt(t.coreClockMHz, " MHz").c_str(), fmt(t.memClockMHz, " MHz").c_str(),
                              fmt(t.gpuLoadPct, "%").c_str(), fmt(t.temperatureC, "°C").c_str(),
                              fmt(t.hotspotC, "°C").c_str(), fmt(t.coreVoltageMv, " mV").c_str(),
                              fmt(t.powerW, " W", 1).c_str(), fmt(t.memoryErrors, "").c_str());
                line += buf;
                if (csv) csv->write(t);
                if (!opts->reportPath.empty() && samplesJson.size() < 20) samplesJson.push_back(toJson(t));
                gpuSamples.push_back(t);
            }
            if (sysOk) {
                auto s = sysmon.read();
                if (snap) enrichSystem(*snap, s);
                const int core = s.busiestCore();
                const std::string busiest = core < 0 ? std::string("--")
                                                     : fmt(s.busiestCorePct(), "%") + " (#" + std::to_string(core) + ")";
                char buf[96];
                std::snprintf(buf, sizeof(buf), "%s%-5s %-11s %-9s %-5s %-5s", supported ? " | " : "",
                              fmt(s.cpuTotalPct, "%").c_str(), busiest.c_str(), fmt(s.cpuClockMHz, " MHz").c_str(),
                              fmt(s.ramUsedPct, "%").c_str(), fmt(s.diskActivePct, "%").c_str());
                line += buf;
                sysSamples.push_back(s);
                if (!opts->reportPath.empty() && systemJson.size() < 20)
                    systemJson.push_back({{"cpu_pct", opt(s.cpuTotalPct)}, {"busiest_core", core},
                                          {"busiest_core_pct", opt(s.busiestCorePct())}, {"cores_pct", s.corePct},
                                          {"cpu_mhz", opt(s.cpuClockMHz)}, {"cpu_temp_c", opt(s.cpuTemperatureC)},
                                          {"ram_used_pct", opt(s.ramUsedPct)}, {"ram_avail_mb", opt(s.ramAvailableMB)},
                                          {"commit_pct", opt(s.commitUsedPct)}, {"hard_faults_s", opt(s.hardFaultsPerSec)},
                                          {"disk_active_pct", opt(s.diskActivePct)}, {"disk_queue", opt(s.diskQueueLength)}});
            }
            std::cout << line << "\n";
            std::cout.flush();
            std::this_thread::sleep_for(std::chrono::milliseconds(opts->intervalMs));
        }

        // --- Detector de gargalo (v1) ------------------------------------------
        BottleneckInput bin{gpuSamples, sysSamples, std::nullopt};
        if (haveGpu && gpu.memoryBytes > 0) bin.vramTotalMB = static_cast<double>(gpu.memoryBytes) / (1024.0 * 1024.0);
        const auto bottleneck = analyzeBottleneck(bin);
        if (sampling) {
            std::cout << "\n== Detector de gargalo (v1, por utilização) ==\n"
                      << "  " << bottleneck.headline << "\n";
            for (const auto& e : bottleneck.evidence) std::cout << "    - " << e << "\n";
            for (const auto& a : bottleneck.alerts) std::cout << "  [!] " << a << "\n";
            std::cout << "  → " << bottleneck.advice << "\n"
                      << "  Dica: rode com o jogo aberto em janela para o resultado valer para ele.\n";
            logLine("gargalo: " + bottleneck.headline);
        }

        if (!opts->reportPath.empty()) {
            nlohmann::json report = {{"app", "KTN Krypto ktn_monitor 0.2.0"}, {"supported", supported}};
            if (haveGpu) report["gpu"] = toJson(gpu);
            if (caps) {
                report["capabilities"] = {{"core_mhz", toJson(caps->coreClockMHz)}, {"mem_mhz", toJson(caps->memClockMHz)},
                                          {"voltage_mv", toJson(caps->voltageMv)}, {"power_limit_pct", toJson(caps->powerLimitPct)},
                                          {"fan_speed", toJson(caps->fanSpeed)}, {"max_temp_c", toJson(caps->maxOperatingTempC)},
                                          {"memory_timing_supported", caps->memoryTimingSupported}};
            }
            if (profile) {
                report["applied_profile"] = {{"core_levels", levelsJson(profile->coreLevels)},
                                             {"mem_levels", levelsJson(profile->memLevels)},
                                             {"power_limit_pct", opt(profile->powerLimitPct)},
                                             {"memory_timing_level", opt(profile->memoryTimingLevel)}};
            }
            report["samples"] = samplesJson;
            if (sysOk) {
                const auto cpu = sysmon.cpuInfo();
                report["cpu"] = {{"name", cpu.name}, {"physical_cores", cpu.physicalCores},
                                 {"logical_cores", cpu.logicalCores}, {"base_mhz", opt(cpu.baseClockMHz)}};
                report["system_samples"] = systemJson;
            } else {
                report["system"] = sysError;
            }
            report["bottleneck"] = {{"verdict", toString(bottleneck.kind)}, {"headline", bottleneck.headline},
                                    {"evidence", bottleneck.evidence}, {"alerts", bottleneck.alerts},
                                    {"advice", bottleneck.advice}};
            nlohmann::json platform = nlohmann::json::object();
            if (smbios) {
                nlohmann::json mods = nlohmann::json::array();
                for (const auto& m : smbios->modules)
                    mods.push_back({{"locator", m.locator}, {"size_mb", m.sizeMB}, {"type", m.type},
                                    {"manufacturer", m.manufacturer}, {"part_number", m.partNumber},
                                    {"speed_mts", m.speedMTs}, {"configured_mts", m.configuredMTs}});
                platform["board"] = smbios->boardManufacturer + " " + smbios->boardProduct;
                platform["memory_modules"] = mods;
                platform["memory"] = {{"headline", memReport->headline}, {"advice", memReport->advice},
                                      {"rated_mts", opt(memReport->ratedMTs)}, {"rated_source", memReport->ratedSource}};
            } else {
                platform["smbios_error"] = smbiosError;
            }
            if (rebar) platform["rebar"] = {{"headline", rebar->headline}, {"advice", rebar->advice}};
            report["platform"] = platform;
            report["hwinfo"] = hwinfoOk ? nlohmann::json("conectado") : nlohmann::json(hwinfoError);
            report["crash_events_7d"] = eventsError.empty() ? eventsJson(recentCrashes) : nlohmann::json(eventsError);
            std::ofstream(opts->reportPath) << report.dump(2);
            std::cout << "\nRelatório salvo em " << utf8(opts->reportPath) << "\n";
            logLine("relatório salvo: " + utf8(opts->reportPath));
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "\nErro: " << e.what() << "\n";
        logLine(std::string("erro: ") + e.what());
        return 3;
    }
}

int main(int argc, char** argv) {
#if defined(_WIN32)
    SetConsoleOutputCP(CP_UTF8);
    SetUnhandledExceptionFilter(onCrash);
#endif
    std::error_code ec;
    std::filesystem::create_directories(Watchdog::defaultDataDir(), ec);
    g_logPath = Watchdog::defaultDataDir() / "monitor.log";

    auto opts = parseArgs(argc, argv);
    if (!opts) return 1;

    // Aberto com dois cliques: roda 20 amostras, salva o relatório ao lado do
    // .exe e espera o Enter, para a janela não sumir.
    if (argc == 1 && launchedByDoubleClick()) {
        g_waitOnExit = true;
        opts->samples = 20;
        opts->reportPath = exeDir() / "gpu-report.json";
    }

    std::signal(SIGINT, onSignal);
    logLine("---- ktn_monitor 0.2.0 iniciado ----");

    const int code = run(*opts);
    logLine("encerrado com código " + std::to_string(code));
    if (code != 0) std::cout << "\nLog de diagnóstico: " << utf8(g_logPath) << "\n";
    waitOnExitIfNeeded();
    return code;
}

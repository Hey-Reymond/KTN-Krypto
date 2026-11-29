#include "backends/adl/AdlBackend.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <vector>

#include <adl_sdk.h>

#include "core/PciIds.hpp"

namespace ktn {

namespace {

// Callback de alocação exigido pela ADL. Memória devolvida pela ADL
// (ex.: lista de níveis de timing) é liberada com std::free.
void* __stdcall adlAlloc(int size) { return std::malloc(static_cast<size_t>(size)); }

// --- Assinaturas das funções usadas (todas de leitura) ----------------------
using FnMainControlCreate = int (*)(ADL_MAIN_MALLOC_CALLBACK, int, ADL_CONTEXT_HANDLE*);
using FnMainControlDestroy = int (*)(ADL_CONTEXT_HANDLE);
using FnNumberOfAdapters = int (*)(ADL_CONTEXT_HANDLE, int*);
using FnAdapterInfo = int (*)(ADL_CONTEXT_HANDLE, LPAdapterInfo, int);
using FnOverdriveCaps = int (*)(ADL_CONTEXT_HANDLE, int, int*, int*, int*);
using FnOdnCapabilitiesX2 = int (*)(ADL_CONTEXT_HANDLE, int, ADLODNCapabilitiesX2*);
using FnOdnClocksX2 = int (*)(ADL_CONTEXT_HANDLE, int, ADLODNPerformanceLevelsX2*);
using FnOdnPerformanceStatus = int (*)(ADL_CONTEXT_HANDLE, int, ADLODNPerformanceStatus*);
using FnOdnTemperature = int (*)(ADL_CONTEXT_HANDLE, int, int, int*);
using FnOdnFanControl = int (*)(ADL_CONTEXT_HANDLE, int, ADLODNFanControl*);
using FnOdnPowerLimit = int (*)(ADL_CONTEXT_HANDLE, int, ADLODNPowerLimitSetting*);
using FnOdnMemoryTimingLevel = int (*)(ADL_CONTEXT_HANDLE, int, int*, int*, int*, int*, int**);
using FnOd6CurrentPower = int (*)(ADL_CONTEXT_HANDLE, int, int, int*);
using FnVramUsage = int (*)(ADL_CONTEXT_HANDLE, int, int*);
using FnMemoryInfo2 = int (*)(ADL_CONTEXT_HANDLE, int, ADLMemoryInfo2*);
using FnGraphicCoreInfo = int (*)(ADL_CONTEXT_HANDLE, int, ADLGraphicCoreInfo*);

constexpr int kOverdriveN = 7;
constexpr int kOdnTemperatureCore = 1;   // mesmo tipo usado no exemplo oficial da AMD
constexpr int kOd6PowerAsicTotal = 0;    // "ASIC Total Power"

Range toRange(const ADLODNParameterRange& r) { return Range{r.iMin, r.iMax, r.iStep}; }

Range toClockRange(const ADLODNParameterRange& r) {
    return Range{static_cast<int>(adlClockToMHz(r.iMin)),
                 static_cast<int>(adlClockToMHz(r.iMax)),
                 std::max(1, static_cast<int>(adlClockToMHz(r.iStep)))};
}

}  // namespace

struct AdlBackend::Impl {
    HMODULE dll = nullptr;
    ADL_CONTEXT_HANDLE ctx = nullptr;
    std::mutex mutex;
    std::vector<GpuInfo> gpus;

    FnMainControlCreate mainControlCreate = nullptr;
    FnMainControlDestroy mainControlDestroy = nullptr;
    FnNumberOfAdapters numberOfAdapters = nullptr;
    FnAdapterInfo adapterInfo = nullptr;
    FnOverdriveCaps overdriveCaps = nullptr;
    FnOdnCapabilitiesX2 odnCapabilities = nullptr;
    FnOdnClocksX2 odnSystemClocks = nullptr;
    FnOdnClocksX2 odnMemoryClocks = nullptr;
    FnOdnPerformanceStatus odnPerformanceStatus = nullptr;
    FnOdnTemperature odnTemperature = nullptr;
    FnOdnFanControl odnFanControl = nullptr;
    FnOdnPowerLimit odnPowerLimit = nullptr;
    FnOdnMemoryTimingLevel odnMemoryTimingLevel = nullptr;
    FnOd6CurrentPower od6CurrentPower = nullptr;
    FnVramUsage vramUsage = nullptr;
    FnMemoryInfo2 memoryInfo2 = nullptr;
    FnGraphicCoreInfo graphicCoreInfo = nullptr;

    template <typename Fn>
    void load(Fn& fn, const char* symbol) {
        fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(dll, symbol)));
    }

    ~Impl() {
        if (ctx && mainControlDestroy) mainControlDestroy(ctx);
        if (dll) FreeLibrary(dll);
    }

    bool odnCaps(int idx, ADLODNCapabilitiesX2& caps) {
        if (!odnCapabilities) return false;
        std::memset(&caps, 0, sizeof(caps));
        return odnCapabilities(ctx, idx, &caps) == ADL_OK;
    }

    // Lê P-States (núcleo ou memória) no modo "Current" (valor aplicado agora).
    std::vector<PerfLevel> readLevels(FnOdnClocksX2 fn, int idx, int count) {
        std::vector<PerfLevel> out;
        if (!fn || count <= 0) return out;

        const size_t size = sizeof(ADLODNPerformanceLevelsX2) +
                            sizeof(ADLODNPerformanceLevelX2) * static_cast<size_t>(count - 1);
        std::vector<char> buffer(size, 0);
        auto* levels = reinterpret_cast<ADLODNPerformanceLevelsX2*>(buffer.data());
        levels->iSize = static_cast<int>(size);
        levels->iMode = ODNControlType_Current;
        levels->iNumberOfPerformanceLevels = count;

        if (fn(ctx, idx, levels) != ADL_OK) return out;

        const int n = std::min(count, levels->iNumberOfPerformanceLevels);
        for (int i = 0; i < n; ++i) {
            const auto& l = levels->aLevels[i];
            if (l.iClock == 0) continue;
            out.push_back(PerfLevel{i, static_cast<int>(adlClockToMHz(l.iClock)), l.iVddc, l.iEnabled != 0});
        }
        return out;
    }
};

AdlBackend::AdlBackend() : impl_(std::make_unique<Impl>()) {}
AdlBackend::~AdlBackend() = default;

bool AdlBackend::initialize(std::string& error) {
    auto& d = *impl_;
    std::lock_guard lock(d.mutex);

    d.dll = LoadLibraryW(L"atiadlxx.dll");
    if (!d.dll) {
        error = "atiadlxx.dll não encontrada (driver AMD não instalado?)";
        return false;
    }

    d.load(d.mainControlCreate, "ADL2_Main_Control_Create");
    d.load(d.mainControlDestroy, "ADL2_Main_Control_Destroy");
    d.load(d.numberOfAdapters, "ADL2_Adapter_NumberOfAdapters_Get");
    d.load(d.adapterInfo, "ADL2_Adapter_AdapterInfo_Get");
    d.load(d.overdriveCaps, "ADL2_Overdrive_Caps");
    d.load(d.odnCapabilities, "ADL2_OverdriveN_CapabilitiesX2_Get");
    d.load(d.odnSystemClocks, "ADL2_OverdriveN_SystemClocksX2_Get");
    d.load(d.odnMemoryClocks, "ADL2_OverdriveN_MemoryClocksX2_Get");
    d.load(d.odnPerformanceStatus, "ADL2_OverdriveN_PerformanceStatus_Get");
    d.load(d.odnTemperature, "ADL2_OverdriveN_Temperature_Get");
    d.load(d.odnFanControl, "ADL2_OverdriveN_FanControl_Get");
    d.load(d.odnPowerLimit, "ADL2_OverdriveN_PowerLimit_Get");
    d.load(d.odnMemoryTimingLevel, "ADL2_OverdriveN_MemoryTimingLevel_Get");
    d.load(d.od6CurrentPower, "ADL2_Overdrive6_CurrentPower_Get");
    d.load(d.vramUsage, "ADL2_Adapter_VRAMUsage_Get");
    d.load(d.memoryInfo2, "ADL2_Adapter_MemoryInfo2_Get");
    d.load(d.graphicCoreInfo, "ADL2_Adapter_Graphic_Core_Info_Get");

    if (!d.mainControlCreate || !d.numberOfAdapters || !d.adapterInfo) {
        error = "funções básicas da ADL ausentes na DLL";
        return false;
    }
    if (d.mainControlCreate(adlAlloc, 1, &d.ctx) != ADL_OK) {
        error = "ADL2_Main_Control_Create falhou";
        return false;
    }

    int count = 0;
    if (d.numberOfAdapters(d.ctx, &count) != ADL_OK || count <= 0) {
        error = "nenhum adaptador AMD encontrado";
        return false;
    }

    std::vector<AdapterInfo> infos(static_cast<size_t>(count));
    std::memset(infos.data(), 0, sizeof(AdapterInfo) * infos.size());
    for (auto& i : infos) i.iSize = sizeof(AdapterInfo);
    if (d.adapterInfo(d.ctx, infos.data(), static_cast<int>(sizeof(AdapterInfo) * infos.size())) != ADL_OK) {
        error = "ADL2_Adapter_AdapterInfo_Get falhou";
        return false;
    }

    // A ADL lista um adaptador lógico por saída de vídeo; agrupamos pela
    // posição no barramento PCI para ter uma entrada por GPU física.
    std::set<int> seenBuses;
    std::string seen;   // descrição dos adaptadores, para diagnóstico se nenhum servir
    for (const auto& a : infos) {
        seen += "\n      [" + std::to_string(a.iAdapterIndex) + "] bus=" + std::to_string(a.iBusNumber) +
                " vendor=" + std::to_string(a.iVendorID) + " \"" + a.strAdapterName + "\" " + a.strPNPString;

        // A ADL informa o vendor da AMD como o número DECIMAL 1002 (não 0x1002).
        // Preferimos o ID lido da string PNP, que é hexadecimal de verdade.
        const auto pnp = parsePnpString(a.strPNPString);
        const bool isAmd = pnp ? pnp->vendorId == 0x1002 : (a.iVendorID == 1002 || a.iVendorID == 0x1002);
        if (a.iBusNumber < 0 || !isAmd) continue;
        if (!seenBuses.insert(a.iBusNumber).second) continue;

        GpuInfo g;
        g.adapterIndex = a.iAdapterIndex;
        g.name = a.strAdapterName;
        g.busNumber = a.iBusNumber;
        g.backendName = name();

        if (auto pci = parsePnpString(a.strPNPString)) {
            g.pciVendorId = pci->vendorId;
            g.pciDeviceId = pci->deviceId;
            g.pciSubsystemId = pci->subsystemId;
            g.pciRevision = pci->revision;
        } else if (auto pciUdid = parsePnpString(a.strUDID)) {
            g.pciVendorId = pciUdid->vendorId;
            g.pciDeviceId = pciUdid->deviceId;
            g.pciSubsystemId = pciUdid->subsystemId;
            g.pciRevision = pciUdid->revision;
        }
        g.vendor = vendorFromPciId(g.pciVendorId ? g.pciVendorId : 0x1002);
        g.family = familyFromDeviceId(0x1002, g.pciDeviceId);

        if (d.overdriveCaps) {
            int supported = 0, enabled = 0, version = 0;
            if (d.overdriveCaps(d.ctx, a.iAdapterIndex, &supported, &enabled, &version) == ADL_OK)
                g.overdriveVersion = supported ? version : 0;
        }
        if (d.memoryInfo2) {
            ADLMemoryInfo2 mem{};
            if (d.memoryInfo2(d.ctx, a.iAdapterIndex, &mem) == ADL_OK) {
                g.memoryType = mem.strMemoryType;
                g.memoryBytes = static_cast<uint64_t>(mem.iMemorySize);
            }
        }
        if (d.graphicCoreInfo) {
            ADLGraphicCoreInfo core{};
            if (d.graphicCoreInfo(d.ctx, a.iAdapterIndex, &core) == ADL_OK && core.iNumCUs > 0) {
                g.computeUnits = core.iNumCUs;
                if (core.iNumPEsPerCU > 0) g.shaders = core.iNumCUs * core.iNumPEsPerCU;
            }
        }
        d.gpus.push_back(std::move(g));
    }

    if (d.gpus.empty()) {
        error = "nenhuma GPU AMD física encontrada. Adaptadores vistos pela ADL:" + seen;
        return false;
    }
    return true;
}

std::vector<GpuInfo> AdlBackend::adapters() const { return impl_->gpus; }

std::optional<GpuCapabilities> AdlBackend::capabilities(int idx) {
    auto& d = *impl_;
    std::lock_guard lock(d.mutex);

    ADLODNCapabilitiesX2 caps;
    if (!d.odnCaps(idx, caps)) return std::nullopt;

    GpuCapabilities c;
    c.coreClockMHz = toClockRange(caps.sEngineClockRange);
    c.memClockMHz = toClockRange(caps.sMemoryClockRange);
    c.voltageMv = toRange(caps.svddcRange);
    c.powerLimitPct = toRange(caps.power);
    c.fanSpeed = toRange(caps.fanSpeed);
    c.maxOperatingTempC = toRange(caps.powerTuneTemperature);
    c.coreLevelCount = caps.iMaximumNumberOfPerformanceLevels;
    c.memLevelCount = caps.iMaximumNumberOfPerformanceLevels;

    if (d.odnMemoryTimingLevel) {
        int support = 0, current = 0, def = 0, levels = 0;
        int* list = nullptr;
        if (d.odnMemoryTimingLevel(d.ctx, idx, &support, &current, &def, &levels, &list) == ADL_OK)
            c.memoryTimingSupported = support != 0;
        std::free(list);
    }
    return c;
}

std::optional<GpuProfile> AdlBackend::appliedProfile(int idx) {
    auto& d = *impl_;
    std::lock_guard lock(d.mutex);

    ADLODNCapabilitiesX2 caps;
    if (!d.odnCaps(idx, caps)) return std::nullopt;

    GpuProfile p;
    p.name = "Atual (lido do driver)";
    p.coreLevels = d.readLevels(d.odnSystemClocks, idx, caps.iMaximumNumberOfPerformanceLevels);
    p.memLevels = d.readLevels(d.odnMemoryClocks, idx, caps.iMaximumNumberOfPerformanceLevels);

    if (d.odnPowerLimit) {
        ADLODNPowerLimitSetting pl{};
        if (d.odnPowerLimit(d.ctx, idx, &pl) == ADL_OK) {
            p.powerLimitPct = pl.iTDPLimit;
            p.maxOperatingTempC = pl.iMaxOperatingTemperature;
        }
    }
    if (d.odnMemoryTimingLevel) {
        int support = 0, current = 0, def = 0, levels = 0;
        int* list = nullptr;
        if (d.odnMemoryTimingLevel(d.ctx, idx, &support, &current, &def, &levels, &list) == ADL_OK && support)
            p.memoryTimingLevel = current;
        std::free(list);
    }
    return p;
}

GpuTelemetry AdlBackend::readTelemetry(int idx) {
    auto& d = *impl_;
    std::lock_guard lock(d.mutex);

    GpuTelemetry t;
    t.timestamp = std::chrono::system_clock::now();

    if (d.odnPerformanceStatus) {
        ADLODNPerformanceStatus s{};
        if (d.odnPerformanceStatus(d.ctx, idx, &s) == ADL_OK) {
            const int core = s.iCoreClock > 0 ? s.iCoreClock : s.iGFXClock;
            if (core > 0) t.coreClockMHz = adlClockToMHz(core);
            if (s.iMemoryClock > 0) t.memClockMHz = adlClockToMHz(s.iMemoryClock);
            t.gpuLoadPct = s.iGPUActivityPercent;
            if (s.iVDDC > 0) t.coreVoltageMv = s.iVDDC;
            t.currentCoreLevel = s.iCurrentCorePerformanceLevel;
            t.currentMemLevel = s.iCurrentMemoryPerformanceLevel;
            if (s.iCurrentBusLanes > 0) t.pcieLanes = s.iCurrentBusLanes;
            if (s.iMaximumBusLanes > 0) t.pcieMaxLanes = s.iMaximumBusLanes;
        }
    }
    if (d.odnTemperature) {
        int raw = 0;
        if (d.odnTemperature(d.ctx, idx, kOdnTemperatureCore, &raw) == ADL_OK && raw > 0)
            t.temperatureC = adlTemperatureToC(raw);
    }
    if (d.od6CurrentPower) {
        int raw = 0;
        if (d.od6CurrentPower(d.ctx, idx, kOd6PowerAsicTotal, &raw) == ADL_OK && raw > 0)
            t.powerW = adlPowerToWatts(raw);
    }
    if (d.odnFanControl) {
        ADLODNFanControl f{};
        if (d.odnFanControl(d.ctx, idx, &f) == ADL_OK) {
            if (f.iCurrentFanSpeedMode == ADL_OD6_FANSPEED_TYPE_RPM) t.fanRpm = f.iCurrentFanSpeed;
            else t.fanPct = f.iCurrentFanSpeed;
        }
    }
    if (d.vramUsage) {
        int mb = 0;
        if (d.vramUsage(d.ctx, idx, &mb) == ADL_OK && mb >= 0) t.vramUsedMB = mb;
    }
    // Hotspot, VRAM, VRM e contador de erros de VRAM não são expostos pela
    // OverdriveN no Polaris; virão do HWiNFO (ISensorSource, M1+).
    return t;
}

}  // namespace ktn

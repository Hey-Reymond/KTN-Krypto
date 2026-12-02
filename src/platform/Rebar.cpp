#include "platform/Rebar.hpp"

#include <cstdio>

namespace ktn {

namespace {

// Sem ReBAR a janela é de 256 MB; usamos 1 GB de margem para decidir.
constexpr uint64_t kActiveThreshold = 1024ull * 1024 * 1024;

std::string gib(uint64_t bytes) {
    char b[32];
    if (bytes >= kActiveThreshold) std::snprintf(b, sizeof(b), "%.1f GB", static_cast<double>(bytes) / (1024.0 * 1024 * 1024));
    else std::snprintf(b, sizeof(b), "%llu MB", static_cast<unsigned long long>(bytes / (1024 * 1024)));
    return b;
}

const char* kBiosSteps =
    "Na BIOS: ative \"Above 4G Decoding\" e \"Re-Size BAR Support\", desative o CSM (boot UEFI) e reinicie.";

}  // namespace

bool rebarNeedsForcing(GpuFamily family) {
    return family == GpuFamily::Polaris || family == GpuFamily::Vega;
}

RebarReport assessRebar(const RebarProbe& p) {
    RebarReport r;

    if (p.family == GpuFamily::TeraScale || p.family == GpuFamily::GcnLegacy) {
        r.status = RebarStatus::NotSupported;
        r.headline = "ReBAR: não suportado por esta geração de GPU";
        return r;
    }
    if (!p.vulkanAvailable || !p.cpuVisibleVramBytes) {
        r.status = RebarStatus::Unknown;
        r.headline = "ReBAR: não foi possível verificar" + (p.error.empty() ? std::string() : " (" + p.error + ")");
        return r;
    }

    const bool active = *p.cpuVisibleVramBytes >= kActiveThreshold;
    const std::string window = "CPU enxerga " + gib(*p.cpuVisibleVramBytes) +
                               (p.vramBytes ? " de " + gib(*p.vramBytes) + " de VRAM" : std::string(" da VRAM"));
    const bool legacy = rebarNeedsForcing(p.family);
    const bool forced = p.legacyForced.value_or(false);

    if (active) {
        r.status = legacy ? RebarStatus::ActiveForced : RebarStatus::Active;
        r.headline = std::string("ReBAR: ATIVO") + (legacy ? " (forçado no driver)" : "") + " — " + window;
        r.advice = legacy ? "Esta GPU não tem suporte oficial: o ganho varia por jogo e alguns perdem FPS. "
                            "O detector de ganho real vai comparar com e sem."
                          : "Tudo certo.";
    } else if (legacy && forced) {
        r.status = RebarStatus::ForcedButInactive;
        r.headline = "ReBAR: forçado no driver, mas INATIVO — " + window;
        r.advice = std::string("O driver está pronto, falta a plataforma. ") + kBiosSteps;
    } else if (legacy) {
        r.status = RebarStatus::InactiveLegacy;
        r.headline = "ReBAR: desativado — " + window;
        r.advice = std::string("Esta GPU não tem suporte oficial a ReBAR/SAM. Dá para forçar no driver AMD com o valor "
                               "KMD_EnableReBarForLegacyASIC=1 no registro, por sua conta: o ganho varia e pode haver "
                               "instabilidade. Também exige: ") + kBiosSteps;
    } else {
        r.status = RebarStatus::Inactive;
        r.headline = "ReBAR: desativado — " + window;
        r.advice = std::string("A GPU suporta ReBAR/SAM. ") + kBiosSteps;
    }
    return r;
}

#if !defined(_WIN32)
RebarProbe probeRebar(const GpuInfo& gpu) {
    RebarProbe p;
    p.family = gpu.family;
    p.error = "disponível apenas no Windows";
    return p;
}
#endif

}  // namespace ktn

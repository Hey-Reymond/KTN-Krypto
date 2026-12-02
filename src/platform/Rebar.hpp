#pragma once

// Detector de Resizable BAR (ReBAR / Smart Access Memory).
//
// Como detecta, sem driver próprio:
//  - Vulkan: com ReBAR, o driver expõe a VRAM inteira como memória que a CPU
//    acessa direto (DEVICE_LOCAL + HOST_VISIBLE). Sem ReBAR, esse pedaço tem
//    só 256 MB. É o resultado final, depois de BIOS + driver.
//  - Registro (somente leitura): em GPUs sem suporte oficial (Polaris/Vega),
//    o ReBAR pode ser forçado no driver AMD com KMD_EnableReBarForLegacyASIC=1.
//
// O app nunca altera o registro nem a BIOS: só informa e explica.

#include <cstdint>
#include <optional>
#include <string>

#include "core/Types.hpp"

namespace ktn {

struct RebarProbe {
    bool vulkanAvailable = false;
    std::optional<uint64_t> cpuVisibleVramBytes;   // maior heap DEVICE_LOCAL+HOST_VISIBLE
    std::optional<uint64_t> vramBytes;             // VRAM total
    std::optional<bool> legacyForced;              // KMD_EnableReBarForLegacyASIC == 1 (nullopt = não deu para ler)
    GpuFamily family = GpuFamily::Unknown;
    std::string error;
};

enum class RebarStatus {
    Active,               // suporte oficial e ativo
    ActiveForced,         // GPU antiga, forçado no registro e ativo
    ForcedButInactive,    // forçado no registro, mas a BIOS/plataforma não liberou
    Inactive,             // GPU com suporte oficial, mas desligado
    InactiveLegacy,       // GPU antiga sem suporte oficial, não forçado
    NotSupported,         // geração que não tem como usar
    Unknown
};

struct RebarReport {
    RebarStatus status = RebarStatus::Unknown;
    std::string headline;
    std::string advice;
};

// GPUs AMD sem suporte oficial a SAM, mas que aceitam o ReBAR forçado.
bool rebarNeedsForcing(GpuFamily family);

RebarReport assessRebar(const RebarProbe& probe);

// Coleta os dados (somente Windows): Vulkan + registro do driver da GPU indicada.
RebarProbe probeRebar(const GpuInfo& gpu);

}  // namespace ktn

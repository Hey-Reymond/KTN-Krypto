#include "core/Types.hpp"

namespace ktn {

const char* toString(GpuVendor v) {
    switch (v) {
        case GpuVendor::Amd: return "AMD";
        case GpuVendor::Nvidia: return "NVIDIA";
        default: return "Desconhecido";
    }
}

const char* toString(GpuFamily f) {
    switch (f) {
        case GpuFamily::TeraScale: return "TeraScale (HD 5000/6000)";
        case GpuFamily::GcnLegacy: return "GCN 1-3 (HD 7000 / R7 / R9)";
        case GpuFamily::Polaris: return "Polaris";
        case GpuFamily::Vega: return "Vega";
        case GpuFamily::Rdna1: return "RDNA 1";
        case GpuFamily::Rdna2: return "RDNA 2";
        case GpuFamily::Rdna3: return "RDNA 3";
        case GpuFamily::Rdna4: return "RDNA 4";
        default: return "Desconhecida";
    }
}

const char* toString(Verdict v) {
    switch (v) {
        case Verdict::Stable: return "Estável";
        case Verdict::Unstable: return "Instável";
        case Verdict::NoRealGain: return "Sem ganho real";
        default: return "Inconclusivo";
    }
}

const char* toString(LossCause c) {
    switch (c) {
        case LossCause::None: return "Nenhuma";
        case LossCause::PowerLimit: return "Limite de energia";
        case LossCause::Thermal: return "Limite térmico";
        case LossCause::HiddenInstability: return "Instabilidade disfarçada";
        case LossCause::CpuBottleneck: return "Gargalo de CPU";
        case LossCause::MemoryErrors: return "Erros de VRAM";
        case LossCause::Crash: return "Crash/TDR";
    }
    return "Desconhecida";
}

}  // namespace ktn

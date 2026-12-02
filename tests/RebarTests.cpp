#include <string>

#include "MiniTest.hpp"
#include "platform/Rebar.hpp"

using namespace ktn;

namespace {
constexpr uint64_t MB = 1024ull * 1024;
constexpr uint64_t GB = 1024 * MB;

RebarProbe probe(GpuFamily family, uint64_t cpuVisible, std::optional<bool> forced = std::nullopt) {
    RebarProbe p;
    p.family = family;
    p.vulkanAvailable = true;
    p.cpuVisibleVramBytes = cpuVisible;
    p.vramBytes = 8 * GB;
    p.legacyForced = forced;
    return p;
}
}  // namespace

TEST(rebar_forcado_e_ativo_na_rx580) {
    const auto r = assessRebar(probe(GpuFamily::Polaris, 8 * GB, true));
    CHECK(r.status == RebarStatus::ActiveForced);
    CHECK(r.headline.find("forçado") != std::string::npos);
    CHECK(r.headline.find("8.0 GB") != std::string::npos);
}

TEST(rebar_forcado_mas_bios_nao_liberou) {
    const auto r = assessRebar(probe(GpuFamily::Polaris, 256 * MB, true));
    CHECK(r.status == RebarStatus::ForcedButInactive);
    CHECK(r.advice.find("Above 4G") != std::string::npos);
    CHECK(r.headline.find("256 MB") != std::string::npos);
}

TEST(rebar_desligado_em_gpu_antiga_explica_como_forcar) {
    const auto r = assessRebar(probe(GpuFamily::Polaris, 256 * MB, false));
    CHECK(r.status == RebarStatus::InactiveLegacy);
    CHECK(r.advice.find("KMD_EnableReBarForLegacyASIC") != std::string::npos);
}

TEST(rebar_em_gpu_moderna) {
    CHECK(assessRebar(probe(GpuFamily::Rdna3, 16 * GB)).status == RebarStatus::Active);
    CHECK(assessRebar(probe(GpuFamily::Rdna3, 256 * MB)).status == RebarStatus::Inactive);
}

TEST(rebar_geracao_sem_suporte_e_sem_vulkan) {
    CHECK(assessRebar(probe(GpuFamily::TeraScale, 256 * MB)).status == RebarStatus::NotSupported);
    RebarProbe noVk;
    noVk.family = GpuFamily::Polaris;
    noVk.error = "Vulkan não instalado";
    const auto r = assessRebar(noVk);
    CHECK(r.status == RebarStatus::Unknown);
    CHECK(r.headline.find("Vulkan") != std::string::npos);
}

TEST(quem_precisa_forcar) {
    CHECK(rebarNeedsForcing(GpuFamily::Polaris));
    CHECK(rebarNeedsForcing(GpuFamily::Vega));
    CHECK(!rebarNeedsForcing(GpuFamily::Rdna2));
}

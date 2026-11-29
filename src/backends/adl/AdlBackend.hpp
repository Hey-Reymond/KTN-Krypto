#pragma once

// Backend de leitura via AMD ADL (Display Library).
// Alvo: Polaris (OverdriveN, versão 7). GPUs RDNA usarão o AdlxBackend.
// A DLL atiadlxx.dll é carregada em tempo de execução: o app não depende
// dela para abrir, e roda 100% em user-mode.

#include <memory>
#include <string>
#include <vector>

#include "backends/IGpuBackend.hpp"

namespace ktn {

class AdlBackend final : public IGpuBackend {
public:
    AdlBackend();
    ~AdlBackend() override;

    AdlBackend(const AdlBackend&) = delete;
    AdlBackend& operator=(const AdlBackend&) = delete;

    std::string name() const override { return "ADL (OverdriveN)"; }
    bool initialize(std::string& error) override;
    std::vector<GpuInfo> adapters() const override;
    std::optional<GpuCapabilities> capabilities(int adapterIndex) override;
    std::optional<GpuProfile> appliedProfile(int adapterIndex) override;
    GpuTelemetry readTelemetry(int adapterIndex) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ktn

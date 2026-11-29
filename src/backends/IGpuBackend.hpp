#pragma once

// Camada de leitura de hardware. É SOMENTE LEITURA por design:
// quem aplica ajustes é o Adrenalin ou o MSI Afterburner (ver ITuningTool).
// Nenhum método aqui escreve na GPU.

#include <optional>
#include <string>
#include <vector>

#include "core/Types.hpp"

namespace ktn {

class IGpuBackend {
public:
    virtual ~IGpuBackend() = default;

    virtual std::string name() const = 0;

    // Carrega a biblioteca do driver. Retorna false (com motivo em `error`)
    // se o backend não puder ser usado nesta máquina.
    virtual bool initialize(std::string& error) = 0;

    // GPUs físicas que este backend consegue ler.
    virtual std::vector<GpuInfo> adapters() const = 0;

    // Faixas e passos que o driver permite ajustar.
    virtual std::optional<GpuCapabilities> capabilities(int adapterIndex) = 0;

    // Ajuste atualmente aplicado (clocks, tensões, power limit...).
    virtual std::optional<GpuProfile> appliedProfile(int adapterIndex) = 0;

    // Uma amostra de sensores. Campos não suportados ficam vazios.
    virtual GpuTelemetry readTelemetry(int adapterIndex) = 0;
};

}  // namespace ktn

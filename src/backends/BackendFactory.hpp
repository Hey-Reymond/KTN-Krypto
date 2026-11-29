#pragma once

#include <memory>
#include <string>
#include <vector>

#include "backends/IGpuBackend.hpp"

namespace ktn {

struct BackendSelection {
    std::unique_ptr<IGpuBackend> backend;   // nulo se nenhum funcionou
    std::vector<std::string> attempts;      // "ADL: motivo da falha", para diagnóstico
};

// Tenta os backends disponíveis nesta plataforma, na ordem de preferência,
// e devolve o primeiro que inicializar.
// Ordem planejada: ADLX (RDNA) -> ADL (Polaris) -> NVAPI.
BackendSelection selectBackend();

}  // namespace ktn

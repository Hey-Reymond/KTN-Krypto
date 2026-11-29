#pragma once

// Grava amostras de telemetria em CSV (abre no Excel/Sheets para comparar
// antes e depois). Campo indisponível = célula vazia, nunca zero.

#include <filesystem>
#include <fstream>
#include <string>

#include "core/Types.hpp"

namespace ktn {

class TelemetryCsv {
public:
    explicit TelemetryCsv(const std::filesystem::path& file);

    bool isOpen() const { return out_.is_open(); }
    void write(const GpuTelemetry& t);

    static std::string header();
    static std::string row(const GpuTelemetry& t);

private:
    std::ofstream out_;
};

}  // namespace ktn

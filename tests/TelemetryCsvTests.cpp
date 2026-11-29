#include <string>

#include "MiniTest.hpp"
#include "core/TelemetryCsv.hpp"

using namespace ktn;

namespace {
size_t countCommas(const std::string& s) {
    size_t n = 0;
    for (char c : s) n += (c == ',');
    return n;
}
}  // namespace

TEST(csv_linha_tem_mesmo_numero_de_colunas_do_cabecalho) {
    GpuTelemetry t;
    t.coreClockMHz = 1340.0;
    CHECK(countCommas(TelemetryCsv::row(t)) == countCommas(TelemetryCsv::header()));
}

TEST(csv_sensor_ausente_vira_celula_vazia_e_nao_zero) {
    GpuTelemetry t;
    t.coreClockMHz = 1340.0;
    t.powerW = 98.5;
    const auto row = TelemetryCsv::row(t);
    CHECK(row.find(",1340,") != std::string::npos);
    CHECK(row.find(",98.5,") != std::string::npos);   // ponto decimal, nunca vírgula
    CHECK(row.find(",0,") == std::string::npos);
}

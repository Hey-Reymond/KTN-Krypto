#pragma once

// Leitura da tabela SMBIOS (a mesma que o CPU-Z e o Windows usam para listar
// pentes de memória e placa-mãe). No Windows vem de GetSystemFirmwareTable,
// em user-mode. O parser é portável e testável.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ktn {

struct MemoryModule {
    std::string locator;        // ex.: "DIMM1", "ChannelA-DIMM0"
    std::string bankLocator;
    std::string manufacturer;
    std::string partNumber;     // ex.: "TF3D416G3600HC18J"
    uint64_t sizeMB = 0;
    std::string type;           // "DDR4", "DDR5"...
    int speedMTs = 0;           // velocidade máxima informada pelo pente (normalmente JEDEC, sem XMP)
    int configuredMTs = 0;      // velocidade em que está rodando agora
};

struct SmbiosInfo {
    std::string boardManufacturer;
    std::string boardProduct;   // ex.: "H410MH"
    std::string cpuVersion;
    std::vector<MemoryModule> modules;   // só slots ocupados
};

// `data` = área de estruturas (sem o cabeçalho RawSMBIOSData de 8 bytes).
std::optional<SmbiosInfo> parseSmbiosTable(const uint8_t* data, size_t size);

// `data` = buffer completo do GetSystemFirmwareTable('RSMB'), com o cabeçalho.
std::optional<SmbiosInfo> parseRawSmbiosData(const uint8_t* data, size_t size);

// Velocidade nominal (XMP/EXPO) deduzida do part number. Cobre os padrões de
// G.Skill, Corsair, Kingston, TeamGroup/T-Force, Crucial e, por último, uma
// busca por velocidades conhecidas. nullopt se não reconhecer.
std::optional<int> speedFromPartNumber(std::string_view partNumber);

// Placas Intel cujo chipset trava a RAM na velocidade oficial da CPU.
bool boardLocksMemoryOc(std::string_view boardProduct);

enum class MemoryStatus { AtRated, BelowRated, BelowRatedChipsetLocked, Unknown };

struct MemoryReport {
    MemoryStatus status = MemoryStatus::Unknown;
    int configuredMTs = 0;
    std::optional<int> ratedMTs;
    std::string ratedSource;    // "part number" ou "SMBIOS"
    uint64_t totalMB = 0;
    int modules = 0;
    std::string headline;
    std::string advice;
};

MemoryReport assessMemory(const SmbiosInfo& info);

// Lê do firmware (somente Windows).
std::optional<SmbiosInfo> readSmbios(std::string& error);

}  // namespace ktn

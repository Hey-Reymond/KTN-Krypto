#include <cstring>
#include <string>
#include <vector>

#include "MiniTest.hpp"
#include "platform/Smbios.hpp"

using namespace ktn;

namespace {

// Monta estruturas SMBIOS reais em bytes: área formatada + strings + nulo duplo.
struct SmbiosBuilder {
    std::vector<uint8_t> data;

    void add(uint8_t type, std::vector<uint8_t> formatted, const std::vector<std::string>& strings) {
        formatted[0] = type;
        formatted[1] = static_cast<uint8_t>(formatted.size());
        data.insert(data.end(), formatted.begin(), formatted.end());
        if (strings.empty()) {
            data.push_back(0);
        } else {
            for (const auto& s : strings) {
                data.insert(data.end(), s.begin(), s.end());
                data.push_back(0);
            }
        }
        data.push_back(0);
    }

    static void w16(std::vector<uint8_t>& f, size_t off, uint16_t v) { std::memcpy(f.data() + off, &v, 2); }

    void board(const std::string& maker, const std::string& product) {
        std::vector<uint8_t> f(8, 0);
        f[4] = 1;
        f[5] = 2;
        add(2, f, {maker, product});
    }

    // Pente de memória (formato SMBIOS 2.8: 0x28 bytes).
    void dimm(uint16_t sizeMB, uint16_t speed, uint16_t configured, const std::string& locator,
              const std::string& maker, const std::string& part, uint8_t type = 0x1A) {
        std::vector<uint8_t> f(0x28, 0);
        w16(f, 0x0C, sizeMB);
        f[0x10] = 1;   // locator
        f[0x11] = 2;   // bank
        f[0x12] = type;
        w16(f, 0x15, speed);
        f[0x17] = 3;   // fabricante
        f[0x1A] = 4;   // part number
        w16(f, 0x20, configured);
        add(17, f, {locator, "BANK 0", maker, part + "   "});   // part numbers vêm com espaços
    }

    void emptySlot() {
        std::vector<uint8_t> f(0x28, 0);
        add(17, f, {});
    }

    void end() { add(127, std::vector<uint8_t>(4, 0), {}); }

    std::vector<uint8_t> raw() const {   // com o cabeçalho RawSMBIOSData
        std::vector<uint8_t> r(8, 0);
        const uint32_t len = static_cast<uint32_t>(data.size());
        std::memcpy(r.data() + 4, &len, 4);
        r.insert(r.end(), data.begin(), data.end());
        return r;
    }
};

}  // namespace

TEST(smbios_le_placa_e_pentes) {
    SmbiosBuilder b;
    b.board("BIOSTAR Group", "H410MH");
    b.dimm(8192, 2666, 2666, "DIMM1", "Team Group Inc.", "TF3D48G3600HC18J");
    b.emptySlot();
    b.dimm(8192, 2666, 2666, "DIMM2", "Team Group Inc.", "TF3D48G3600HC18J");
    b.end();
    const auto raw = b.raw();
    const auto info = parseRawSmbiosData(raw.data(), raw.size());
    CHECK(info.has_value());
    CHECK(info->boardProduct == "H410MH");
    CHECK(info->modules.size() == 2);   // slot vazio ignorado
    CHECK(info->modules[0].type == "DDR4");
    CHECK(info->modules[0].partNumber == "TF3D48G3600HC18J");
    CHECK(info->modules[0].sizeMB == 8192);
    CHECK(info->modules[1].configuredMTs == 2666);
}

TEST(smbios_rejeita_buffer_invalido) {
    CHECK(!parseRawSmbiosData(nullptr, 0).has_value());
    const std::vector<uint8_t> tiny = {0, 3, 0, 0, 0xFF, 0, 0, 0};   // tamanho declarado maior que o buffer
    CHECK(!parseRawSmbiosData(tiny.data(), tiny.size()).has_value());
}

TEST(velocidade_pelo_part_number) {
    CHECK(speedFromPartNumber("F4-3600C16-8GVKB") == 3600);        // G.Skill DDR4
    CHECK(speedFromPartNumber("F5-6000J3038F16G") == 6000);        // G.Skill DDR5
    CHECK(speedFromPartNumber("CMK16GX4M2B3200C16") == 3200);      // Corsair DDR4
    CHECK(speedFromPartNumber("CMH32GX5M2B6000C30") == 6000);      // Corsair DDR5
    CHECK(speedFromPartNumber("KF436C17BB/8") == 3600);            // Kingston Fury
    CHECK(speedFromPartNumber("KF560C40BBK2-32") == 6000);
    CHECK(speedFromPartNumber("KVR32N22S8/8") == 3200);            // Kingston ValueRAM
    CHECK(speedFromPartNumber("TF3D416G3600HC18J") == 3600);       // T-Force
    CHECK(speedFromPartNumber("BL8G32C16U4B.M8FE1") == 3200);      // Crucial Ballistix
    CHECK(speedFromPartNumber("XYZ-3200-ABC") == 3200);            // genérico
    CHECK(!speedFromPartNumber("M378A1K43CB2-CTD").has_value());   // Samsung OEM: sem velocidade no nome
    CHECK(!speedFromPartNumber("").has_value());
}

TEST(chipset_que_trava_a_ram) {
    CHECK(boardLocksMemoryOc("H410MH"));
    CHECK(boardLocksMemoryOc("PRIME B460M-A"));
    CHECK(boardLocksMemoryOc("H510M-E"));
    CHECK(!boardLocksMemoryOc("B560M DS3H"));
    CHECK(!boardLocksMemoryOc("Z490 AORUS"));
    CHECK(!boardLocksMemoryOc("MAG B850 TOMAHAWK MAX WIFI"));
}

TEST(ram_abaixo_da_nominal_por_limite_da_placa) {
    SmbiosInfo info;
    info.boardProduct = "H410MH";
    info.modules = {{"DIMM1", "", "Team", "TF3D48G3600HC18J", 8192, "DDR4", 2666, 2666},
                    {"DIMM2", "", "Team", "TF3D48G3600HC18J", 8192, "DDR4", 2666, 2666}};
    const auto r = assessMemory(info);
    CHECK(r.status == MemoryStatus::BelowRatedChipsetLocked);
    CHECK(r.ratedMTs == 3600 && r.ratedSource == "part number");
    CHECK(r.totalMB == 16384);
    CHECK(r.advice.find("H410MH") != std::string::npos);
}

TEST(ram_com_xmp_desligado) {
    SmbiosInfo info;
    info.boardProduct = "B550M AORUS ELITE";
    info.modules = {{"A2", "", "G.Skill", "F4-3600C16-8GVKB", 8192, "DDR4", 2133, 2133}};
    CHECK(assessMemory(info).status == MemoryStatus::BelowRated);
}

TEST(ram_na_velocidade_nominal) {
    SmbiosInfo info;
    info.boardProduct = "B650M";
    info.modules = {{"A2", "", "Kingston", "KF560C40BBK2-32", 16384, "DDR5", 4800, 6000}};
    CHECK(assessMemory(info).status == MemoryStatus::AtRated);
}

TEST(ram_sem_velocidade_reconhecivel_usa_smbios_ou_fica_desconhecida) {
    SmbiosInfo info;
    info.modules = {{"A1", "", "Samsung", "M378A1K43CB2-CTD", 8192, "DDR4", 2666, 2666}};
    CHECK(assessMemory(info).status == MemoryStatus::AtRated);   // SMBIOS informa 2666
    info.modules[0].speedMTs = 0;
    CHECK(assessMemory(info).status == MemoryStatus::Unknown);
}

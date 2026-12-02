#include "platform/Smbios.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <regex>

namespace ktn {

namespace {

constexpr uint8_t kTypeBaseboard = 2;
constexpr uint8_t kTypeProcessor = 4;
constexpr uint8_t kTypeMemoryDevice = 17;
constexpr uint8_t kTypeEnd = 127;

uint16_t u16(const uint8_t* p) { uint16_t v; std::memcpy(&v, p, 2); return v; }
uint32_t u32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }

std::string trim(std::string s) {
    const auto notSpace = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), notSpace));
    s.erase(std::find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
    return s;
}

// Uma estrutura SMBIOS: área formatada + strings numeradas a partir de 1.
struct Structure {
    uint8_t type = 0;
    const uint8_t* formatted = nullptr;
    uint8_t length = 0;
    std::vector<std::string> strings;

    // Byte no deslocamento `off`, ou nullopt se a estrutura for menor (versão antiga).
    std::optional<uint8_t> byte(size_t off) const { return off < length ? std::optional<uint8_t>(formatted[off]) : std::nullopt; }
    std::optional<uint16_t> word(size_t off) const { return off + 2 <= length ? std::optional<uint16_t>(u16(formatted + off)) : std::nullopt; }
    std::optional<uint32_t> dword(size_t off) const { return off + 4 <= length ? std::optional<uint32_t>(u32(formatted + off)) : std::nullopt; }
    std::string str(size_t off) const {
        const auto idx = byte(off);
        if (!idx || *idx == 0 || *idx > strings.size()) return {};
        return trim(strings[*idx - 1]);
    }
};

std::vector<Structure> splitStructures(const uint8_t* data, size_t size) {
    std::vector<Structure> out;
    size_t pos = 0;
    while (pos + 4 <= size) {
        Structure s;
        s.type = data[pos];
        s.length = data[pos + 1];
        if (s.length < 4 || pos + s.length > size) break;
        s.formatted = data + pos;

        // Strings: sequência de C-strings terminada por um nulo extra.
        size_t p = pos + s.length;
        if (p + 1 < size && data[p] == 0 && data[p + 1] == 0) {
            p += 2;   // estrutura sem strings
        } else {
            while (p < size && data[p] != 0) {
                const size_t start = p;
                while (p < size && data[p] != 0) ++p;
                s.strings.emplace_back(reinterpret_cast<const char*>(data + start), p - start);
                ++p;   // nulo da string
            }
            ++p;       // nulo final
        }
        if (p > size) break;
        out.push_back(std::move(s));
        if (out.back().type == kTypeEnd) break;
        pos = p;
    }
    return out;
}

std::string memoryTypeName(uint8_t t) {
    switch (t) {
        case 0x18: return "DDR3";
        case 0x1A: return "DDR4";
        case 0x1B: return "LPDDR";
        case 0x1D: return "LPDDR3";
        case 0x1E: return "LPDDR4";
        case 0x22: return "DDR5";
        case 0x23: return "LPDDR5";
        default: return "tipo " + std::to_string(t);
    }
}

std::string upper(std::string_view s) {
    std::string u(s);
    for (char& c : u) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return u;
}

bool plausible(int mts) { return mts >= 1600 && mts <= 10000; }

}  // namespace

std::optional<SmbiosInfo> parseSmbiosTable(const uint8_t* data, size_t size) {
    if (!data || size < 4) return std::nullopt;
    const auto structures = splitStructures(data, size);
    if (structures.empty()) return std::nullopt;

    SmbiosInfo info;
    for (const auto& s : structures) {
        if (s.type == kTypeBaseboard && info.boardProduct.empty()) {
            info.boardManufacturer = s.str(0x04);
            info.boardProduct = s.str(0x05);
        } else if (s.type == kTypeProcessor && info.cpuVersion.empty()) {
            info.cpuVersion = s.str(0x10);
        } else if (s.type == kTypeMemoryDevice) {
            const auto size16 = s.word(0x0C);
            if (!size16 || *size16 == 0 || *size16 == 0xFFFF) continue;   // slot vazio ou desconhecido

            MemoryModule m;
            if (*size16 == 0x7FFF) {
                const auto ext = s.dword(0x1C);
                if (!ext) continue;
                m.sizeMB = *ext & 0x7FFFFFFF;
            } else {
                m.sizeMB = (*size16 & 0x8000) ? (*size16 & 0x7FFF) / 1024 : *size16;   // bit 15: unidade em KB
            }
            m.locator = s.str(0x10);
            m.bankLocator = s.str(0x11);
            m.type = memoryTypeName(s.byte(0x12).value_or(0));
            m.speedMTs = s.word(0x15).value_or(0);
            m.manufacturer = s.str(0x17);
            m.partNumber = s.str(0x1A);
            m.configuredMTs = s.word(0x20).value_or(0);
            // SMBIOS 3.3+: velocidades acima de 65534 vão nos campos estendidos.
            if (m.speedMTs == 0xFFFF) m.speedMTs = static_cast<int>(s.dword(0x54).value_or(0));
            if (m.configuredMTs == 0xFFFF) m.configuredMTs = static_cast<int>(s.dword(0x58).value_or(0));
            info.modules.push_back(std::move(m));
        }
    }
    return info;
}

std::optional<SmbiosInfo> parseRawSmbiosData(const uint8_t* data, size_t size) {
    // RawSMBIOSData: Used20CallingMethod, Major, Minor, DmiRevision (1 byte cada) + Length (4 bytes).
    if (!data || size < 8) return std::nullopt;
    const uint32_t len = u32(data + 4);
    if (8 + static_cast<size_t>(len) > size) return std::nullopt;
    return parseSmbiosTable(data + 8, len);
}

std::optional<int> speedFromPartNumber(std::string_view partNumber) {
    const std::string pn = upper(partNumber);
    if (pn.empty()) return std::nullopt;
    std::smatch m;

    struct Pattern { const char* regex; int multiplier; };
    static const Pattern patterns[] = {
        {R"(^F[45]-(\d{4,5}))", 1},             // G.Skill: F4-3600C16-8GVKB, F5-6000J3038F16G
        {R"(M\d[A-Z](\d{4,5})C\d)", 1},         // Corsair: CMK16GX4M2B3200C16, CMH32GX5M2B6000C30
        {R"(^KF[45](\d{2})C)", 100},            // Kingston Fury: KF436C17BB/8, KF560C40BBK2
        {R"(^KVR(\d{2}))", 100},                // Kingston ValueRAM: KVR32N22S8/8 (JEDEC)
        {R"((\d{4})HC\d{2})", 1},               // TeamGroup/T-Force: TF3D416G3600HC18J
        {R"(^BL\d+G(\d{2})C)", 100},            // Crucial Ballistix: BL8G32C16U4B
    };
    for (const auto& p : patterns) {
        if (std::regex_search(pn, m, std::regex(p.regex))) {
            const int v = std::stoi(m[1].str()) * p.multiplier;
            if (plausible(v)) return v;
        }
    }

    // Último recurso: uma velocidade conhecida isolada no part number.
    static const int known[] = {8400, 8000, 7600, 7200, 6800, 6600, 6400, 6200, 6000, 5600, 5200, 4800,
                                4400, 4266, 4133, 4000, 3866, 3733, 3600, 3466, 3200, 3000, 2933, 2666, 2400, 2133};
    for (int k : known) {
        const std::string ks = std::to_string(k);
        for (size_t pos = pn.find(ks); pos != std::string::npos; pos = pn.find(ks, pos + 1)) {
            const bool leftOk = pos == 0 || !std::isdigit(static_cast<unsigned char>(pn[pos - 1]));
            const size_t r = pos + ks.size();
            const bool rightOk = r >= pn.size() || !std::isdigit(static_cast<unsigned char>(pn[r]));
            if (leftOk && rightOk) return k;
        }
    }
    return std::nullopt;
}

bool boardLocksMemoryOc(std::string_view boardProduct) {
    // Chipsets Intel sem "Z" até a série 400 (e o H510) travam a RAM na
    // velocidade oficial da CPU. B560/H570 em diante liberam OC de memória.
    static const char* locked[] = {"H110", "B150", "H170", "B250", "H270", "H310", "B360", "H370", "B365",
                                   "H410", "B460", "H470", "H510"};
    const std::string p = upper(boardProduct);
    return std::any_of(std::begin(locked), std::end(locked),
                       [&](const char* chip) { return p.find(chip) != std::string::npos; });
}

MemoryReport assessMemory(const SmbiosInfo& info) {
    MemoryReport r;
    r.modules = static_cast<int>(info.modules.size());
    if (info.modules.empty()) {
        r.headline = "RAM: nenhum pente informado pelo SMBIOS";
        return r;
    }

    for (const auto& m : info.modules) {
        r.totalMB += m.sizeMB;
        if (m.configuredMTs > 0) r.configuredMTs = r.configuredMTs == 0 ? m.configuredMTs : std::min(r.configuredMTs, m.configuredMTs);
        if (const auto fromPn = speedFromPartNumber(m.partNumber); fromPn && (!r.ratedMTs || *fromPn > *r.ratedMTs)) {
            r.ratedMTs = fromPn;
            r.ratedSource = "part number";
        }
    }
    if (!r.ratedMTs) {
        int smbiosMax = 0;
        for (const auto& m : info.modules) smbiosMax = std::max(smbiosMax, m.speedMTs);
        if (plausible(smbiosMax)) { r.ratedMTs = smbiosMax; r.ratedSource = "SMBIOS"; }
    }

    const std::string speedText = std::to_string(r.configuredMTs) + " MT/s";
    if (!r.ratedMTs || r.configuredMTs == 0) {
        r.status = MemoryStatus::Unknown;
        r.headline = "RAM rodando a " + speedText + " (velocidade nominal não identificada)";
        return r;
    }

    const std::string rated = std::to_string(*r.ratedMTs) + " MT/s";
    if (r.configuredMTs + 50 >= *r.ratedMTs) {
        r.status = MemoryStatus::AtRated;
        r.headline = "RAM a " + speedText + ": na velocidade nominal (" + rated + ")";
        r.advice = "XMP/EXPO ativo. Ajuste fino de timings fica para o assistente de RAM (M8).";
    } else if (boardLocksMemoryOc(info.boardProduct)) {
        r.status = MemoryStatus::BelowRatedChipsetLocked;
        r.headline = "RAM a " + speedText + ", abaixo da nominal (" + rated + ")";
        r.advice = "A placa-mãe (" + info.boardProduct + ") não libera OC de memória: a RAM fica limitada à velocidade "
                   "oficial do processador. Não é erro de configuração; só muda trocando placa (Z) ou CPU.";
    } else {
        r.status = MemoryStatus::BelowRated;
        r.headline = "RAM a " + speedText + ", abaixo da nominal (" + rated + ")";
        r.advice = "Provavelmente o XMP/EXPO está desligado. Ative o perfil na BIOS e rode o teste de RAM depois.";
    }
    return r;
}

#if !defined(_WIN32)
std::optional<SmbiosInfo> readSmbios(std::string& error) {
    error = "SMBIOS disponível apenas no Windows";
    return std::nullopt;
}
#endif

}  // namespace ktn

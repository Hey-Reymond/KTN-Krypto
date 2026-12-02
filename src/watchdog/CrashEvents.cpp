#include "watchdog/CrashEvents.hpp"

#include <cstdio>

namespace ktn {

namespace {

struct KnownEvent {
    std::string_view provider;
    int id;
    CrashEventKind kind;
};

constexpr KnownEvent kKnown[] = {
    {"Display", 4101, CrashEventKind::DriverTimeout},
    {"Microsoft-Windows-WER-SystemErrorReporting", 1001, CrashEventKind::BlueScreen},
    {"Microsoft-Windows-Kernel-Power", 41, CrashEventKind::UnexpectedShutdown},
    {"EventLog", 6008, CrashEventKind::UnexpectedShutdown},
    {"Microsoft-Windows-WHEA-Logger", 17, CrashEventKind::HardwareCorrected},   // PCIe
    {"Microsoft-Windows-WHEA-Logger", 19, CrashEventKind::HardwareCorrected},   // CPU (machine check)
    {"Microsoft-Windows-WHEA-Logger", 47, CrashEventKind::HardwareCorrected},   // memória
    {"Microsoft-Windows-WHEA-Logger", 18, CrashEventKind::HardwareFatal},
};

// Dias desde 1970-01-01 para uma data civil (algoritmo de Howard Hinnant).
int64_t daysFromCivil(int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

void civilFromDays(int64_t z, int64_t& y, unsigned& m, unsigned& d) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y = static_cast<int64_t>(yoe) + era * 400 + (m <= 2);
}

bool readInt(std::string_view s, size_t pos, size_t len, int& out) {
    if (pos + len > s.size()) return false;
    int v = 0;
    for (size_t i = 0; i < len; ++i) {
        const char c = s[pos + i];
        if (c < '0' || c > '9') return false;
        v = v * 10 + (c - '0');
    }
    out = v;
    return true;
}

// Valor do atributo `attr` na primeira tag `<tag ...>`. Aceita aspas simples ou duplas.
std::optional<std::string> attribute(std::string_view xml, std::string_view tag, std::string_view attr) {
    const std::string open = "<" + std::string(tag);
    size_t pos = 0;
    while ((pos = xml.find(open, pos)) != std::string_view::npos) {
        const size_t after = pos + open.size();
        if (after < xml.size() && (xml[after] == ' ' || xml[after] == '/' || xml[after] == '>')) break;
        pos = after;
    }
    if (pos == std::string_view::npos) return std::nullopt;
    const size_t end = xml.find('>', pos);
    if (end == std::string_view::npos) return std::nullopt;
    const std::string_view tagText = xml.substr(pos, end - pos);

    const std::string key = " " + std::string(attr) + "=";
    const size_t k = tagText.find(key);
    if (k == std::string_view::npos) return std::nullopt;
    const size_t q = k + key.size();
    if (q >= tagText.size()) return std::nullopt;
    const char quote = tagText[q];
    if (quote != '\'' && quote != '"') return std::nullopt;
    const size_t close = tagText.find(quote, q + 1);
    if (close == std::string_view::npos) return std::nullopt;
    return std::string(tagText.substr(q + 1, close - q - 1));
}

// Texto da primeira `<tag ...>texto</tag>`.
std::optional<std::string> elementText(std::string_view xml, std::string_view tag) {
    const std::string open = "<" + std::string(tag);
    size_t pos = 0;
    while ((pos = xml.find(open, pos)) != std::string_view::npos) {
        const size_t after = pos + open.size();
        if (after < xml.size() && (xml[after] == ' ' || xml[after] == '>')) break;
        pos = after;
    }
    if (pos == std::string_view::npos) return std::nullopt;
    const size_t start = xml.find('>', pos);
    if (start == std::string_view::npos || xml[start - 1] == '/') return std::nullopt;
    const size_t end = xml.find("</" + std::string(tag) + ">", start);
    if (end == std::string_view::npos) return std::nullopt;
    return std::string(xml.substr(start + 1, end - start - 1));
}

}  // namespace

const char* describe(CrashEventKind kind) {
    switch (kind) {
        case CrashEventKind::DriverTimeout: return "Driver de vídeo parou de responder (TDR)";
        case CrashEventKind::BlueScreen: return "Tela azul (BugCheck)";
        case CrashEventKind::UnexpectedShutdown: return "Desligamento/reinício inesperado";
        case CrashEventKind::HardwareCorrected: return "Erro de hardware corrigido (WHEA): CPU/RAM/PCIe no limite";
        case CrashEventKind::HardwareFatal: return "Erro de hardware fatal (WHEA)";
    }
    return "Evento desconhecido";
}

std::optional<CrashEventKind> classifyEvent(std::string_view provider, int eventId) {
    for (const auto& k : kKnown)
        if (k.provider == provider && k.id == eventId) return k.kind;
    return std::nullopt;
}

std::string buildCrashQuery(int64_t sinceUnix) {
    std::string filter;
    for (const auto& k : kKnown) {
        if (!filter.empty()) filter += " or ";
        filter += "(Provider[@Name='" + std::string(k.provider) + "'] and EventID=" + std::to_string(k.id) + ")";
    }
    return "*[System[(" + filter + ") and TimeCreated[@SystemTime>='" + toIsoUtc(sinceUnix) + "']]]";
}

std::optional<int64_t> parseIsoUtc(std::string_view s) {
    // AAAA-MM-DDTHH:MM:SS[.fração]Z
    int y, mo, d, h, mi, se;
    if (!readInt(s, 0, 4, y) || s.size() < 19 || s[4] != '-' || !readInt(s, 5, 2, mo) || s[7] != '-' ||
        !readInt(s, 8, 2, d) || s[10] != 'T' || !readInt(s, 11, 2, h) || s[13] != ':' ||
        !readInt(s, 14, 2, mi) || s[16] != ':' || !readInt(s, 17, 2, se))
        return std::nullopt;
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || se > 60) return std::nullopt;
    return daysFromCivil(y, static_cast<unsigned>(mo), static_cast<unsigned>(d)) * 86400 + h * 3600 + mi * 60 + se;
}

std::string toIsoUtc(int64_t t) {
    int64_t days = t / 86400;
    int64_t rem = t % 86400;
    if (rem < 0) { rem += 86400; --days; }
    int64_t y;
    unsigned m, d;
    civilFromDays(days, y, m, d);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04lld-%02u-%02uT%02d:%02d:%02d.000Z", static_cast<long long>(y), m, d,
                  static_cast<int>(rem / 3600), static_cast<int>(rem % 3600 / 60), static_cast<int>(rem % 60));
    return buf;
}

std::optional<CrashEvent> parseEventXml(std::string_view xml) {
    const auto provider = attribute(xml, "Provider", "Name");
    const auto idText = elementText(xml, "EventID");
    const auto time = attribute(xml, "TimeCreated", "SystemTime");
    if (!provider || !idText || !time) return std::nullopt;

    int id = 0;
    try { id = std::stoi(*idText); } catch (...) { return std::nullopt; }

    const auto kind = classifyEvent(*provider, id);
    const auto when = parseIsoUtc(*time);
    if (!kind || !when) return std::nullopt;

    CrashEvent e;
    e.kind = *kind;
    e.timeUnix = *when;
    e.provider = *provider;
    e.eventId = id;
    if (const auto data = elementText(xml, "Data")) e.detail = *data;   // primeiro <Data>
    return e;
}

#if !defined(_WIN32)
std::vector<CrashEvent> queryCrashEvents(int64_t, std::string& error) {
    error = "Log de Eventos disponível apenas no Windows";
    return {};
}
#endif

}  // namespace ktn

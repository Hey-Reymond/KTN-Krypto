#pragma once

// Leitura de eventos de crash no Log de Eventos do Windows (log "System").
// User-mode puro: só consulta o log, como o Visualizador de Eventos.
//
//   TDR ........ Display / 4101          "o driver de vídeo parou de responder e se recuperou"
//   Tela azul .. WER-SystemErrorReporting / 1001   (BugCheck)
//   Queda ...... Kernel-Power / 41 e EventLog / 6008  (reinício sem desligamento normal)
//   WHEA ....... WHEA-Logger / 17, 19, 47 (corrigido) e 18 (fatal): erro de hardware na
//                CPU, RAM ou PCIe. Aparece com CPU/RAM no limite, muitas vezes ANTES de travar.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ktn {

enum class CrashEventKind {
    DriverTimeout,       // TDR: driver de vídeo travou e foi reiniciado pelo Windows
    BlueScreen,          // BugCheck (tela azul)
    UnexpectedShutdown,  // travou e foi reiniciado/desligado na força, ou queda de energia
    HardwareCorrected,   // WHEA corrigido: instabilidade silenciosa (CPU/RAM/PCIe)
    HardwareFatal        // WHEA fatal: o sistema caiu por erro de hardware
};

struct CrashEvent {
    CrashEventKind kind = CrashEventKind::DriverTimeout;
    int64_t timeUnix = 0;    // UTC
    std::string provider;
    int eventId = 0;
    std::string detail;      // ex.: "amdkmdag" no TDR, código no BugCheck
};

const char* describe(CrashEventKind kind);

// Classifica (provider, id). nullopt = evento que não nos interessa.
std::optional<CrashEventKind> classifyEvent(std::string_view provider, int eventId);

// XPath para o log "System" com os eventos acima a partir de `sinceUnix`.
std::string buildCrashQuery(int64_t sinceUnix);

// Interpreta o XML de um evento (formato do EvtRender).
std::optional<CrashEvent> parseEventXml(std::string_view xml);

// "2026-11-29T14:03:41.1234567Z" <-> segundos Unix (UTC).
std::optional<int64_t> parseIsoUtc(std::string_view iso);
std::string toIsoUtc(int64_t unixSeconds);

// Consulta o Log de Eventos (somente Windows). Em outros sistemas devolve
// vazio e preenche `error`.
std::vector<CrashEvent> queryCrashEvents(int64_t sinceUnix, std::string& error);

}  // namespace ktn

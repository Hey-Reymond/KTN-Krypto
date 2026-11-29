#pragma once

// Watchdog anti-travamento.
//
// Regra: ANTES de o usuário aplicar qualquer degrau experimental na ferramenta
// (Adrenalin/Afterburner), gravamos em disco `testing = true`. Se o app fechar
// de forma abrupta, o Windows travar ou o PC reiniciar no meio do teste, na
// próxima abertura o estado ainda diz `testing = true`: o degrau é marcado como
// instável e o usuário é guiado a voltar ao último perfil estável (ou stock).
//
// A gravação é atômica (arquivo temporário + rename), para que uma queda de
// energia no meio da escrita não deixe um state.json pela metade.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace ktn {

struct WatchdogState {
    int schemaVersion = 1;
    bool testing = false;
    std::string stepId;                  // ex.: "uv-1100mV"
    std::string tool;                    // "adrenalin" | "afterburner" | "manual"
    nlohmann::json candidateProfile;     // perfil sendo testado
    nlohmann::json lastStableProfile;    // último perfil validado; nulo = stock
    int64_t startedAtUnix = 0;
    std::vector<std::string> unstableSteps;
};

enum class StartupAction {
    CleanStart,         // nada pendente
    RecoverAfterCrash,  // havia um teste em andamento: tratar como instável
    StateCorrupted      // arquivo ilegível: por segurança, tratar como crash e voltar ao stock
};

struct StartupReport {
    StartupAction action = StartupAction::CleanStart;
    WatchdogState previous;
    std::string message;   // texto para mostrar ao usuário
};

class Watchdog {
public:
    explicit Watchdog(std::filesystem::path stateFile);

    // Deve ser a primeira chamada ao abrir o app.
    StartupReport checkOnStartup();

    // Chamar ANTES de pedir ao usuário que aplique o degrau.
    void beginStep(const std::string& stepId, const std::string& tool,
                   const nlohmann::json& candidateProfile);

    // Degrau passou nos testes: vira o novo último perfil estável.
    void markStepStable();

    // Degrau reprovado sem crash (erros, sem ganho real, etc.).
    void markStepUnstable(const std::string& reason);

    // Usuário confirmou que restaurou o perfil estável após um crash.
    void acknowledgeRecovery();

    const WatchdogState& state() const { return state_; }
    const std::filesystem::path& stateFile() const { return path_; }

    // %LOCALAPPDATA%\KTN Krypto no Windows; ~/.local/state/ktn-krypto nos demais.
    static std::filesystem::path defaultDataDir();

private:
    void save() const;
    void recordUnstable(const std::string& entry);

    std::filesystem::path path_;
    WatchdogState state_;
};

// Serialização (exposta para testes).
nlohmann::json toJson(const WatchdogState& s);
WatchdogState watchdogStateFromJson(const nlohmann::json& j);

}  // namespace ktn

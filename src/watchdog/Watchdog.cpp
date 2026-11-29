#include "watchdog/Watchdog.hpp"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <system_error>

namespace ktn {

namespace {

constexpr size_t kMaxUnstableHistory = 100;

// Texto UTF-8 do caminho (path::string() pode falhar no Windows com acentos).
std::string pathText(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(u8.begin(), u8.end());
}

int64_t nowUnix() {
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

}  // namespace

nlohmann::json toJson(const WatchdogState& s) {
    return nlohmann::json{
        {"schema_version", s.schemaVersion},
        {"testing", s.testing},
        {"step_id", s.stepId},
        {"tool", s.tool},
        {"candidate_profile", s.candidateProfile},
        {"last_stable_profile", s.lastStableProfile},
        {"started_at_unix", s.startedAtUnix},
        {"unstable_steps", s.unstableSteps},
    };
}

WatchdogState watchdogStateFromJson(const nlohmann::json& j) {
    WatchdogState s;
    s.schemaVersion = j.value("schema_version", 1);
    s.testing = j.at("testing").get<bool>();   // campo obrigatório
    s.stepId = j.value("step_id", std::string{});
    s.tool = j.value("tool", std::string{});
    s.candidateProfile = j.value("candidate_profile", nlohmann::json{});
    s.lastStableProfile = j.value("last_stable_profile", nlohmann::json{});
    s.startedAtUnix = j.value("started_at_unix", int64_t{0});
    s.unstableSteps = j.value("unstable_steps", std::vector<std::string>{});
    return s;
}

Watchdog::Watchdog(std::filesystem::path stateFile) : path_(std::move(stateFile)) {}

std::filesystem::path Watchdog::defaultDataDir() {
#if defined(_WIN32)
    // Versão wide: nomes de usuário com acento quebrariam a versão char.
    if (const wchar_t* local = _wgetenv(L"LOCALAPPDATA")) return std::filesystem::path(local) / L"KTN Krypto";
#else
    if (const char* xdg = std::getenv("XDG_STATE_HOME")) return std::filesystem::path(xdg) / "ktn-krypto";
    if (const char* home = std::getenv("HOME"))
        return std::filesystem::path(home) / ".local" / "state" / "ktn-krypto";
#endif
    return std::filesystem::current_path() / "ktn-data";
}

StartupReport Watchdog::checkOnStartup() {
    StartupReport report;

    std::error_code ec;
    if (!std::filesystem::exists(path_, ec)) {
        state_ = WatchdogState{};
        save();
        report.message = "Primeira execução: estado do watchdog criado.";
        return report;
    }

    try {
        std::ifstream in(path_, std::ios::binary);
        state_ = watchdogStateFromJson(nlohmann::json::parse(in));
    } catch (const std::exception&) {
        // Não sabemos se havia teste em andamento: assumimos o pior.
        report.action = StartupAction::StateCorrupted;
        report.message =
            "O arquivo de estado do watchdog está ilegível. Por segurança, restaure o perfil "
            "padrão (stock) no Adrenalin/Afterburner antes de continuar.";
        state_ = WatchdogState{};
        save();
        return report;
    }

    report.previous = state_;
    if (state_.testing) {
        report.action = StartupAction::RecoverAfterCrash;
        report.message =
            "O app foi encerrado durante o teste do degrau \"" + state_.stepId +
            "\". Ele foi marcado como instável. Restaure o último perfil estável " +
            (state_.lastStableProfile.is_null() ? std::string("(stock)") : std::string("salvo")) +
            " na ferramenta (" + (state_.tool.empty() ? std::string("manual") : state_.tool) +
            ") antes de continuar.";
        // `testing` continua true até acknowledgeRecovery(): se o app cair de novo
        // antes de o usuário confirmar, o aviso reaparece.
    } else {
        report.message = "Nenhum teste pendente.";
    }
    return report;
}

void Watchdog::beginStep(const std::string& stepId, const std::string& tool,
                         const nlohmann::json& candidateProfile) {
    if (state_.testing)
        throw std::logic_error("Watchdog: já existe um degrau em teste (" + state_.stepId + ")");

    state_.testing = true;
    state_.stepId = stepId;
    state_.tool = tool;
    state_.candidateProfile = candidateProfile;
    state_.startedAtUnix = nowUnix();
    save();   // precisa estar no disco ANTES de o usuário aplicar o ajuste
}

void Watchdog::markStepStable() {
    if (!state_.testing) return;
    state_.lastStableProfile = state_.candidateProfile;
    state_.testing = false;
    state_.candidateProfile = nullptr;
    save();
}

void Watchdog::markStepUnstable(const std::string& reason) {
    if (!state_.testing) return;
    recordUnstable(state_.stepId + ": " + reason);
    state_.testing = false;
    state_.candidateProfile = nullptr;
    save();
}

void Watchdog::acknowledgeRecovery() {
    if (!state_.testing) return;
    recordUnstable(state_.stepId + ": crash/encerramento durante o teste");
    state_.testing = false;
    state_.candidateProfile = nullptr;
    save();
}

void Watchdog::recordUnstable(const std::string& entry) {
    state_.unstableSteps.push_back(entry);
    if (state_.unstableSteps.size() > kMaxUnstableHistory)
        state_.unstableSteps.erase(state_.unstableSteps.begin());
}

void Watchdog::save() const {
    std::filesystem::create_directories(path_.parent_path());

    auto tmp = path_;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("Watchdog: não foi possível gravar " + pathText(tmp));
        out << toJson(state_).dump(2);
        out.flush();
        if (!out) throw std::runtime_error("Watchdog: falha ao gravar " + pathText(tmp));
    }

    std::error_code ec;
    std::filesystem::rename(tmp, path_, ec);
    if (ec) {
        // Algumas implementações no Windows não substituem o destino existente.
        std::filesystem::remove(path_, ec);
        std::filesystem::rename(tmp, path_, ec);
        if (ec) throw std::runtime_error("Watchdog: falha ao substituir " + pathText(path_) + ": " + ec.message());
    }
}

}  // namespace ktn

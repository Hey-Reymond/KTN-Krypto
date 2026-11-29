#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>

#include "MiniTest.hpp"
#include "watchdog/Watchdog.hpp"

using namespace ktn;
namespace fs = std::filesystem;

namespace {

// Diretório temporário exclusivo, apagado ao sair do escopo.
struct TempDir {
    fs::path path;
    TempDir() {
        std::random_device rd;
        path = fs::temp_directory_path() / ("ktn-test-" + std::to_string(rd()));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    fs::path state() const { return path / "state.json"; }
};

const nlohmann::json kProfileA = {{"core_mhz", 1340}, {"vddc_mv", 1100}};
const nlohmann::json kProfileB = {{"core_mhz", 1340}, {"vddc_mv", 1085}};

}  // namespace

TEST(primeira_execucao_cria_estado_limpo) {
    TempDir dir;
    Watchdog wd(dir.state());
    const auto r = wd.checkOnStartup();
    CHECK(r.action == StartupAction::CleanStart);
    CHECK(fs::exists(dir.state()));
    CHECK(!wd.state().testing);
}

TEST(crash_durante_teste_e_detectado_na_proxima_abertura) {
    TempDir dir;
    {
        Watchdog wd(dir.state());
        wd.checkOnStartup();
        wd.beginStep("uv-1085mV", "adrenalin", kProfileB);
        // Simula o app morrendo aqui: o objeto some sem markStepStable().
    }
    Watchdog reopened(dir.state());
    const auto r = reopened.checkOnStartup();
    CHECK(r.action == StartupAction::RecoverAfterCrash);
    CHECK(r.previous.stepId == "uv-1085mV");
    CHECK(r.previous.tool == "adrenalin");
    CHECK(r.message.find("uv-1085mV") != std::string::npos);
}

TEST(aviso_reaparece_se_cair_de_novo_antes_de_confirmar) {
    TempDir dir;
    {
        Watchdog wd(dir.state());
        wd.checkOnStartup();
        wd.beginStep("oc-1400", "adrenalin", kProfileA);
    }
    { Watchdog wd(dir.state()); wd.checkOnStartup(); }   // abre e cai sem confirmar
    Watchdog wd(dir.state());
    CHECK(wd.checkOnStartup().action == StartupAction::RecoverAfterCrash);
}

TEST(confirmar_recuperacao_registra_degrau_instavel) {
    TempDir dir;
    {
        Watchdog wd(dir.state());
        wd.checkOnStartup();
        wd.beginStep("uv-1085mV", "adrenalin", kProfileB);
    }
    {
        Watchdog wd(dir.state());
        wd.checkOnStartup();
        wd.acknowledgeRecovery();
        CHECK(!wd.state().testing);
        CHECK(wd.state().unstableSteps.size() == 1);
    }
    Watchdog wd(dir.state());
    CHECK(wd.checkOnStartup().action == StartupAction::CleanStart);
}

TEST(degrau_estavel_vira_ultimo_perfil_estavel) {
    TempDir dir;
    {
        Watchdog wd(dir.state());
        wd.checkOnStartup();
        wd.beginStep("uv-1100mV", "adrenalin", kProfileA);
        wd.markStepStable();
    }
    Watchdog wd(dir.state());
    const auto r = wd.checkOnStartup();
    CHECK(r.action == StartupAction::CleanStart);
    CHECK(wd.state().lastStableProfile == kProfileA);
}

TEST(degrau_instavel_mantem_perfil_estavel_anterior) {
    TempDir dir;
    Watchdog wd(dir.state());
    wd.checkOnStartup();
    wd.beginStep("uv-1100mV", "adrenalin", kProfileA);
    wd.markStepStable();
    wd.beginStep("uv-1085mV", "adrenalin", kProfileB);
    wd.markStepUnstable("1% low caiu 4%");
    CHECK(wd.state().lastStableProfile == kProfileA);
    CHECK(!wd.state().testing);
    CHECK(wd.state().unstableSteps.back().find("1% low") != std::string::npos);
}

TEST(nao_permite_dois_degraus_ao_mesmo_tempo) {
    TempDir dir;
    Watchdog wd(dir.state());
    wd.checkOnStartup();
    wd.beginStep("a", "manual", kProfileA);
    bool threw = false;
    try { wd.beginStep("b", "manual", kProfileB); } catch (const std::logic_error&) { threw = true; }
    CHECK(threw);
}

TEST(arquivo_corrompido_e_tratado_como_crash) {
    TempDir dir;
    { std::ofstream(dir.state()) << "{ \"testing\": tr"; }   // escrita interrompida
    Watchdog wd(dir.state());
    const auto r = wd.checkOnStartup();
    CHECK(r.action == StartupAction::StateCorrupted);
    CHECK(fs::exists(dir.state()));
    Watchdog again(dir.state());
    CHECK(again.checkOnStartup().action == StartupAction::CleanStart);   // estado regravado
}

TEST(arquivo_sem_campo_testing_e_tratado_como_corrompido) {
    TempDir dir;
    { std::ofstream(dir.state()) << "{\"step_id\": \"x\"}"; }
    Watchdog wd(dir.state());
    CHECK(wd.checkOnStartup().action == StartupAction::StateCorrupted);
}

TEST(gravacao_nao_deixa_arquivo_temporario) {
    TempDir dir;
    Watchdog wd(dir.state());
    wd.checkOnStartup();
    wd.beginStep("a", "manual", kProfileA);
    auto tmp = dir.state();
    tmp += ".tmp";
    CHECK(!fs::exists(tmp));
}

TEST(serializacao_ida_e_volta) {
    WatchdogState s;
    s.testing = true;
    s.stepId = "vram-2050";
    s.tool = "afterburner";
    s.candidateProfile = kProfileB;
    s.lastStableProfile = kProfileA;
    s.startedAtUnix = 1764417600;
    s.unstableSteps = {"vram-2150: banda caiu"};
    const auto back = watchdogStateFromJson(toJson(s));
    CHECK(back.testing && back.stepId == s.stepId && back.tool == s.tool);
    CHECK(back.candidateProfile == kProfileB && back.lastStableProfile == kProfileA);
    CHECK(back.startedAtUnix == s.startedAtUnix && back.unstableSteps == s.unstableSteps);
}

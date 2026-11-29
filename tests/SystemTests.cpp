#include "MiniTest.hpp"
#include "sensors/System.hpp"

using namespace ktn;

TEST(nucleos_processor_information_ordenados_por_grupo_e_indice) {
    // O PDH devolve as instâncias fora de ordem e com totais por grupo.
    const auto u = parseCoreInstances({{"0,10", 10}, {"0,2", 2}, {"_Total", 40}, {"0,_Total", 41},
                                       {"0,0", 0}, {"1,0", 100}, {"0,1", 1}});
    CHECK(u.total && *u.total == 40);
    CHECK(u.cores.size() == 5);
    CHECK(u.cores[0] == 0 && u.cores[1] == 1 && u.cores[2] == 2 && u.cores[3] == 10 && u.cores[4] == 100);
}

TEST(nucleos_contador_processor_antigo_sem_grupo) {
    const auto u = parseCoreInstances({{"1", 80}, {"0", 20}, {"_Total", 50}});
    CHECK(u.cores.size() == 2 && u.cores[0] == 20 && u.cores[1] == 80);
}

TEST(nucleos_utility_acima_de_100_e_limitado) {
    const auto u = parseCoreInstances({{"0,0", 130}, {"0,1", -2}});
    CHECK(u.cores[0] == 100 && u.cores[1] == 0);
    CHECK(u.total && *u.total == 50);   // sem _Total: média dos núcleos
}

TEST(nucleos_ignora_instancia_invalida) {
    const auto u = parseCoreInstances({{"abc", 5}, {"0,x", 7}, {"", 9}, {"0,3", 30}});
    CHECK(u.cores.size() == 1 && u.cores[0] == 30);
}

TEST(nucleo_mais_ocupado) {
    SystemTelemetry s;
    CHECK(s.busiestCore() == -1 && !s.busiestCorePct());
    s.corePct = {10, 97, 30};
    CHECK(s.busiestCore() == 1 && *s.busiestCorePct() == 97);
}

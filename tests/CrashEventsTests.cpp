#include <string>

#include "MiniTest.hpp"
#include "watchdog/CrashEvents.hpp"

using namespace ktn;

TEST(iso_utc_ida_e_volta) {
    const auto t = parseIsoUtc("2026-11-29T14:03:41.1234567Z");
    CHECK(t.has_value());
    CHECK(*t == 1795961021);
    CHECK(toIsoUtc(*t) == "2026-11-29T14:03:41.000Z");
    CHECK(parseIsoUtc("1970-01-01T00:00:00Z") == 0);
    CHECK(parseIsoUtc("2024-02-29T12:00:00Z").has_value());   // ano bissexto
    CHECK(!parseIsoUtc("2026-13-01T00:00:00Z").has_value());
    CHECK(!parseIsoUtc("lixo").has_value());
}

TEST(classifica_eventos_de_crash) {
    CHECK(classifyEvent("Display", 4101) == CrashEventKind::DriverTimeout);
    CHECK(classifyEvent("Microsoft-Windows-WER-SystemErrorReporting", 1001) == CrashEventKind::BlueScreen);
    CHECK(classifyEvent("Microsoft-Windows-Kernel-Power", 41) == CrashEventKind::UnexpectedShutdown);
    CHECK(classifyEvent("EventLog", 6008) == CrashEventKind::UnexpectedShutdown);
    CHECK(classifyEvent("Microsoft-Windows-WHEA-Logger", 19) == CrashEventKind::HardwareCorrected);
    CHECK(classifyEvent("Microsoft-Windows-WHEA-Logger", 47) == CrashEventKind::HardwareCorrected);
    CHECK(classifyEvent("Microsoft-Windows-WHEA-Logger", 18) == CrashEventKind::HardwareFatal);
    CHECK(!classifyEvent("Microsoft-Windows-WHEA-Logger", 1).has_value());
    CHECK(!classifyEvent("Display", 4102).has_value());
    CHECK(!classifyEvent("Outro", 4101).has_value());
}

TEST(consulta_xpath_contem_filtros_e_data) {
    const auto q = buildCrashQuery(1795961021);
    CHECK(q.find("Provider[@Name='Display'] and EventID=4101") != std::string::npos);
    CHECK(q.find("EventID=41)") != std::string::npos);
    CHECK(q.find("Microsoft-Windows-WHEA-Logger'] and EventID=19") != std::string::npos);
    CHECK(q.find("@SystemTime>='2026-11-29T14:03:41.000Z'") != std::string::npos);
}

TEST(interpreta_xml_de_tdr) {
    // Formato do EvtRender (aspas simples, atributos extras).
    const std::string xml =
        "<Event xmlns='http://schemas.microsoft.com/win/2004/08/events/event'><System>"
        "<Provider Name='Display' /><EventID Qualifiers='0'>4101</EventID><Level>3</Level>"
        "<TimeCreated SystemTime='2026-11-29T14:03:41.1234567Z' /><Channel>System</Channel></System>"
        "<EventData><Data>amdkmdag</Data><Data></Data></EventData></Event>";
    const auto e = parseEventXml(xml);
    CHECK(e.has_value());
    CHECK(e->kind == CrashEventKind::DriverTimeout);
    CHECK(e->eventId == 4101);
    CHECK(e->timeUnix == 1795961021);
    CHECK(e->detail == "amdkmdag");
}

TEST(interpreta_xml_kernel_power_com_aspas_duplas_e_guid) {
    const std::string xml =
        "<Event><System><Provider Name=\"Microsoft-Windows-Kernel-Power\" Guid=\"{331c3b3a}\"/>"
        "<EventID>41</EventID><TimeCreated SystemTime=\"2026-11-28T23:10:00.5Z\"/></System>"
        "<EventData><Data Name='BugcheckCode'>0</Data></EventData></Event>";
    const auto e = parseEventXml(xml);
    CHECK(e.has_value());
    CHECK(e->kind == CrashEventKind::UnexpectedShutdown);
    CHECK(e->detail == "0");
}

TEST(ignora_xml_de_outro_evento_ou_quebrado) {
    CHECK(!parseEventXml("<Event><System><Provider Name='Display'/><EventID>1</EventID>"
                         "<TimeCreated SystemTime='2026-11-28T23:10:00Z'/></System></Event>").has_value());
    CHECK(!parseEventXml("<Event><System><Provider Name='Display'/>").has_value());
    CHECK(!parseEventXml("").has_value());
}

#include "core/TelemetryCsv.hpp"

#include <cstdio>
#include <ctime>
#include <locale>
#include <sstream>

namespace ktn {

namespace {

template <typename T>
void cell(std::ostringstream& os, const std::optional<T>& v) {
    os << ',';
    if (v) os << *v;
}

std::string isoTimestamp(std::chrono::system_clock::time_point tp) {
    using namespace std::chrono;
    const auto secs = system_clock::to_time_t(tp);
    const auto ms = duration_cast<milliseconds>(tp.time_since_epoch()).count() % 1000;
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &secs);
#else
    localtime_r(&secs, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);
    char out[40];
    std::snprintf(out, sizeof(out), "%s.%03d", buf, static_cast<int>(ms));
    return out;
}

}  // namespace

TelemetryCsv::TelemetryCsv(const std::filesystem::path& file) {
    const bool isNew = !std::filesystem::exists(file);
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path());
    out_.open(file, std::ios::app);
    if (out_ && isNew) out_ << header() << '\n';
}

std::string TelemetryCsv::header() {
    return "timestamp,core_mhz,mem_mhz,load_pct,temp_c,hotspot_c,mem_temp_c,vrm_temp_c,"
           "vddc_mv,power_w,fan_rpm,fan_pct,core_level,mem_level,pcie_lanes,pcie_max_lanes,"
           "vram_used_mb,mem_errors,effective_mhz,psu_12v";
}

std::string TelemetryCsv::row(const GpuTelemetry& t) {
    std::ostringstream os;
    os.imbue(std::locale::classic());   // ponto decimal, independente do idioma do Windows
    os << isoTimestamp(t.timestamp);
    cell(os, t.coreClockMHz);
    cell(os, t.memClockMHz);
    cell(os, t.gpuLoadPct);
    cell(os, t.temperatureC);
    cell(os, t.hotspotC);
    cell(os, t.memTemperatureC);
    cell(os, t.vrmTemperatureC);
    cell(os, t.coreVoltageMv);
    cell(os, t.powerW);
    cell(os, t.fanRpm);
    cell(os, t.fanPct);
    cell(os, t.currentCoreLevel);
    cell(os, t.currentMemLevel);
    cell(os, t.pcieLanes);
    cell(os, t.pcieMaxLanes);
    cell(os, t.vramUsedMB);
    cell(os, t.memoryErrors);
    cell(os, t.effectiveClockMHz);
    cell(os, t.psu12V);
    return os.str();
}

void TelemetryCsv::write(const GpuTelemetry& t) {
    if (!out_) return;
    out_ << row(t) << '\n';
    out_.flush();   // se o PC travar, as amostras até ali ficam salvas
}

}  // namespace ktn

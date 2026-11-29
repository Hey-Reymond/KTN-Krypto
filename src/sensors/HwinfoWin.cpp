// Acesso à memória compartilhada do HWiNFO no Windows (somente leitura).

#include <windows.h>

#include <vector>

#include "sensors/Hwinfo.hpp"

namespace ktn {

struct HwinfoSource::Impl {
    HANDLE mapping = nullptr;
    const uint8_t* view = nullptr;
    size_t size = 0;

    void close() {
        if (view) UnmapViewOfFile(view);
        if (mapping) CloseHandle(mapping);
        view = nullptr;
        mapping = nullptr;
        size = 0;
    }
    ~Impl() { close(); }
};

HwinfoSource::HwinfoSource() : impl_(std::make_unique<Impl>()) {}
HwinfoSource::~HwinfoSource() = default;

bool HwinfoSource::open(std::string& error) {
    auto& d = *impl_;
    d.close();

    d.mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Global\\HWiNFO_SENS_SM2");
    if (!d.mapping) {
        error = "HWiNFO não encontrado (abra o HWiNFO em modo \"Sensors-only\" e ative \"Shared Memory Support\")";
        return false;
    }
    d.view = static_cast<const uint8_t*>(MapViewOfFile(d.mapping, FILE_MAP_READ, 0, 0, 0));
    if (!d.view) {
        error = "não foi possível mapear a memória do HWiNFO";
        d.close();
        return false;
    }
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(d.view, &info, sizeof(info)) == 0) {
        error = "não foi possível obter o tamanho da memória do HWiNFO";
        d.close();
        return false;
    }
    d.size = info.RegionSize;
    return true;
}

std::optional<HwinfoSnapshot> HwinfoSource::read(std::string& error) {
    auto& d = *impl_;
    if (!d.view && !open(error)) return std::nullopt;

    // Copia antes de interpretar: o HWiNFO atualiza o bloco enquanto lemos.
    std::vector<uint8_t> copy(d.view, d.view + d.size);
    auto snap = parseHwinfoSharedMemory(copy.data(), copy.size(), error);
    if (!snap) d.close();   // HWiNFO fechou ou reiniciou: reabre na próxima leitura
    return snap;
}

}  // namespace ktn

#include <windows.h>

#include <vector>

#include "platform/Smbios.hpp"

namespace ktn {

std::optional<SmbiosInfo> readSmbios(std::string& error) {
    constexpr DWORD kRsmb = 0x52534D42;   // 'RSMB'
    const UINT size = GetSystemFirmwareTable(kRsmb, 0, nullptr, 0);
    if (size == 0) {
        error = "GetSystemFirmwareTable falhou (erro " + std::to_string(GetLastError()) + ")";
        return std::nullopt;
    }
    std::vector<uint8_t> buf(size);
    if (GetSystemFirmwareTable(kRsmb, 0, buf.data(), size) != size) {
        error = "falha ao ler a tabela SMBIOS";
        return std::nullopt;
    }
    auto info = parseRawSmbiosData(buf.data(), buf.size());
    if (!info) error = "tabela SMBIOS inválida";
    return info;
}

}  // namespace ktn

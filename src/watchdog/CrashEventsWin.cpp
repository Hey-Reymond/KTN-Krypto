// Consulta ao Log de Eventos do Windows (wevtapi). Somente leitura.

#include <windows.h>
#include <winevt.h>

#include <string>
#include <vector>

#include "watchdog/CrashEvents.hpp"

namespace ktn {

namespace {

std::wstring toWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string toUtf8(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

struct EvtHandle {
    EVT_HANDLE h = nullptr;
    explicit EvtHandle(EVT_HANDLE handle = nullptr) : h(handle) {}
    ~EvtHandle() { if (h) EvtClose(h); }
    EvtHandle(const EvtHandle&) = delete;
    EvtHandle& operator=(const EvtHandle&) = delete;
};

std::string renderXml(EVT_HANDLE event) {
    DWORD used = 0, props = 0;
    EvtRender(nullptr, event, EvtRenderEventXml, 0, nullptr, &used, &props);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || used == 0) return {};
    std::vector<wchar_t> buf(used / sizeof(wchar_t) + 1, L'\0');
    if (!EvtRender(nullptr, event, EvtRenderEventXml, used, buf.data(), &used, &props)) return {};
    return toUtf8(buf.data());
}

}  // namespace

std::vector<CrashEvent> queryCrashEvents(int64_t sinceUnix, std::string& error) {
    std::vector<CrashEvent> out;
    const std::wstring query = toWide(buildCrashQuery(sinceUnix));

    EvtHandle results(EvtQuery(nullptr, L"System", query.c_str(), EvtQueryChannelPath | EvtQueryForwardDirection));
    if (!results.h) {
        error = "EvtQuery falhou (erro " + std::to_string(GetLastError()) + ")";
        return out;
    }

    EVT_HANDLE batch[16];
    DWORD returned = 0;
    while (EvtNext(results.h, 16, batch, INFINITE, 0, &returned)) {
        for (DWORD i = 0; i < returned; ++i) {
            if (auto e = parseEventXml(renderXml(batch[i]))) out.push_back(std::move(*e));
            EvtClose(batch[i]);
        }
    }
    if (GetLastError() != ERROR_NO_MORE_ITEMS)
        error = "EvtNext falhou (erro " + std::to_string(GetLastError()) + ")";
    return out;
}

}  // namespace ktn

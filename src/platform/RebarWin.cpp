// Coleta para o detector de ReBAR no Windows: Vulkan (vulkan-1.dll, carregada
// em tempo de execução) + registro do driver AMD. Tudo somente leitura.

#include <windows.h>

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "platform/Rebar.hpp"

namespace ktn {

namespace {

// Lê o maior heap que é ao mesmo tempo da GPU e acessível pela CPU.
bool queryVulkan(const GpuInfo& gpu, RebarProbe& p) {
    HMODULE lib = LoadLibraryW(L"vulkan-1.dll");
    if (!lib) { p.error = "Vulkan não instalado"; return false; }

    auto getProc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(reinterpret_cast<void*>(GetProcAddress(lib, "vkGetInstanceProcAddr")));
    auto create = getProc ? reinterpret_cast<PFN_vkCreateInstance>(getProc(nullptr, "vkCreateInstance")) : nullptr;
    if (!create) { FreeLibrary(lib); p.error = "loader Vulkan inválido"; return false; }

    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "KTN Krypto";
    app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &app;
    VkInstance instance = VK_NULL_HANDLE;
    if (create(&ci, nullptr, &instance) != VK_SUCCESS) { FreeLibrary(lib); p.error = "GPU sem suporte a Vulkan"; return false; }

    auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(getProc(instance, "vkDestroyInstance"));
    auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(getProc(instance, "vkEnumeratePhysicalDevices"));
    auto props = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(getProc(instance, "vkGetPhysicalDeviceProperties"));
    auto memProps = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(getProc(instance, "vkGetPhysicalDeviceMemoryProperties"));

    bool found = false;
    if (enumerate && props && memProps) {
        uint32_t count = 0;
        enumerate(instance, &count, nullptr);
        std::vector<VkPhysicalDevice> devices(count);
        if (count) enumerate(instance, &count, devices.data());

        for (auto dev : devices) {
            VkPhysicalDeviceProperties dp{};
            props(dev, &dp);
            if (dp.vendorID != gpu.pciVendorId || (gpu.pciDeviceId && dp.deviceID != gpu.pciDeviceId)) continue;

            VkPhysicalDeviceMemoryProperties mp{};
            memProps(dev, &mp);
            uint64_t vram = 0, cpuVisible = 0;
            for (uint32_t h = 0; h < mp.memoryHeapCount; ++h)
                if (mp.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) vram = std::max<uint64_t>(vram, mp.memoryHeaps[h].size);
            const VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
            for (uint32_t t = 0; t < mp.memoryTypeCount; ++t)
                if ((mp.memoryTypes[t].propertyFlags & want) == want)
                    cpuVisible = std::max<uint64_t>(cpuVisible, mp.memoryHeaps[mp.memoryTypes[t].heapIndex].size);

            p.vramBytes = vram;
            p.cpuVisibleVramBytes = cpuVisible;
            found = true;
            break;
        }
    }
    if (destroy) destroy(instance, nullptr);
    FreeLibrary(lib);
    if (!found) p.error = "GPU não encontrada no Vulkan";
    p.vulkanAvailable = found;
    return found;
}

std::wstring lowerW(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

// Procura a chave do driver desta GPU em ...\Class\{Display} e lê o valor de ReBAR forçado.
std::optional<bool> readLegacyForced(const GpuInfo& gpu) {
    const std::wstring base = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}\\";
    wchar_t devTag[32];
    std::swprintf(devTag, 32, L"ven_%04x&dev_%04x", gpu.pciVendorId, gpu.pciDeviceId);

    bool anyReadable = false;
    for (int i = 0; i < 64; ++i) {
        wchar_t sub[8];
        std::swprintf(sub, 8, L"%04d", i);
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, (base + sub).c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS) continue;
        anyReadable = true;

        wchar_t match[256] = {};
        DWORD size = sizeof(match) - sizeof(wchar_t);
        const bool isThisGpu = RegQueryValueExW(key, L"MatchingDeviceId", nullptr, nullptr, reinterpret_cast<BYTE*>(match), &size) == ERROR_SUCCESS &&
                               lowerW(match).find(devTag) != std::wstring::npos;
        if (isThisGpu) {
            DWORD value = 0;
            size = sizeof(value);
            const bool has = RegQueryValueExW(key, L"KMD_EnableReBarForLegacyASIC", nullptr, nullptr,
                                              reinterpret_cast<BYTE*>(&value), &size) == ERROR_SUCCESS;
            RegCloseKey(key);
            return has && value == 1;
        }
        RegCloseKey(key);
    }
    return anyReadable ? std::optional<bool>(false) : std::nullopt;
}

}  // namespace

RebarProbe probeRebar(const GpuInfo& gpu) {
    RebarProbe p;
    p.family = gpu.family;
    queryVulkan(gpu, p);
    if (gpu.pciVendorId == 0x1002 && rebarNeedsForcing(gpu.family)) p.legacyForced = readLegacyForced(gpu);
    return p;
}

}  // namespace ktn

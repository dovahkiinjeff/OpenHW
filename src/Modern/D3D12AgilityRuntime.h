#pragma once

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <filesystem>

namespace hwmodern {

// Select the app-local retail runtime before any D3D12 device is created.
// Missing redistributable files or older Windows runtimes keep using inbox D3D12.
inline bool activateAgilityRuntime()
{
#if defined(__ID3D12SDKConfiguration1_INTERFACE_DEFINED__)
    static const bool activated = [] {
        wchar_t executable[32768] = {};
        const DWORD length = GetModuleFileNameW(nullptr, executable, _countof(executable));
        if (!length || length >= _countof(executable)) return false;
        const auto directory = std::filesystem::path(executable).parent_path() / L"D3D12";
        if (GetFileAttributesW((directory / L"D3D12Core.dll").c_str()) == INVALID_FILE_ATTRIBUTES)
            return false;

        using GetInterface = HRESULT (WINAPI *)(REFCLSID, REFIID, void **);
        const HMODULE d3d12 = GetModuleHandleW(L"d3d12.dll");
        if (!d3d12) return false;
        const auto getInterface = reinterpret_cast<GetInterface>(GetProcAddress(d3d12, "D3D12GetInterface"));
        Microsoft::WRL::ComPtr<ID3D12SDKConfiguration1> configuration;
        Microsoft::WRL::ComPtr<ID3D12DeviceFactory> factory;
        constexpr GUID sdkConfiguration = {0x7cda6aca, 0xa03e, 0x49c8,
            {0x94, 0x58, 0x03, 0x34, 0xd2, 0x0e, 0x07, 0xce}};
        constexpr UINT sdkVersion = 619;
        const auto path = directory.u8string() + "\\";
        return getInterface && SUCCEEDED(getInterface(sdkConfiguration, IID_PPV_ARGS(&configuration))) &&
            SUCCEEDED(configuration->CreateDeviceFactory(sdkVersion, path.c_str(), IID_PPV_ARGS(&factory))) &&
            SUCCEEDED(factory->ApplyToGlobalState());
    }();
    return activated;
#else
    return false;
#endif
}

} // namespace hwmodern

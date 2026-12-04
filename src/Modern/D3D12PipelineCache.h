#pragma once

#include <d3d12.h>
#include <wrl/client.h>
#include <chrono>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "DiagnosticPolicy.h"

namespace hwmodern
{
// The D3D12 runtime checks adapter, driver, and the full pipeline description.
// A rejected cache always falls through to normal pipeline creation.
class D3D12PipelineCache
{
    static constexpr std::size_t limit = 32u * 1024u * 1024u;
    using Key = std::array<std::uint64_t, 2>;
    struct Header { std::array<char, 8> magic; std::uint32_t count, bytes; };
    static constexpr std::array<char, 8> magic = {'O','H','P','S','O','0','0','1'};
    Microsoft::WRL::ComPtr<ID3D12PipelineLibrary> library_;
    std::filesystem::path path_;
    std::vector<unsigned char> input_; // The runtime borrows the serialized bytes.
    std::vector<Key> keys_;
    bool attempted_ = false;
    bool dirty_ = false;
    unsigned int hits_ = 0;
    unsigned int misses_ = 0;

    void open(ID3D12Device *device)
    {
        if (attempted_) return;
        attempted_ = true;
        Microsoft::WRL::ComPtr<ID3D12Device1> extended;
        if (FAILED(device->QueryInterface(IID_PPV_ARGS(&extended)))) return;
        wchar_t root[32768];
        const auto length = GetEnvironmentVariableW(L"HW_PORTABLE_ROOT", root, _countof(root));
        if (!length || length >= _countof(root)) return;
        path_ = std::filesystem::path(root) / (GetEnvironmentVariableW(L"HW_LOOSE_DATA", nullptr, 0)
            ? L"Dev/ShaderCache/raster-pipelines.bin" : L"Development/ShaderCache/raster-pipelines.bin");
        std::ifstream file(path_, std::ios::binary | std::ios::ate);
        if (file)
        {
            const auto size = file.tellg();
            if (size > 0 && size <= static_cast<std::streamoff>(limit))
            {
                input_.resize(static_cast<std::size_t>(size));
                if (!file.seekg(0).read(reinterpret_cast<char *>(input_.data()), size)) input_.clear();
            }
        }
        Header header{};
        if (input_.size() >= sizeof(header))
        {
            std::memcpy(&header, input_.data(), sizeof(header));
            const auto start = sizeof(header) + std::size_t(header.count) * sizeof(Key);
            if (header.magic == magic && header.count <= 8192 && start <= input_.size() &&
                header.bytes == input_.size() - start && SUCCEEDED(extended->CreatePipelineLibrary(
                    input_.data() + start, header.bytes, IID_PPV_ARGS(library_.ReleaseAndGetAddressOf()))))
            {
                keys_.resize(header.count);
                std::memcpy(keys_.data(), input_.data() + sizeof(header), start - sizeof(header));
                return;
            }
        }
        input_.clear();
        extended->CreatePipelineLibrary(nullptr, 0, IID_PPV_ARGS(library_.ReleaseAndGetAddressOf()));
    }

    static std::uint64_t bytecodeHash(const D3D12_GRAPHICS_PIPELINE_STATE_DESC &desc)
    {
        std::uint64_t hash = 14695981039346656037ull;
        for (const auto shader : {desc.VS, desc.PS})
        {
            const auto bytes = static_cast<const unsigned char *>(shader.pShaderBytecode);
            hash = (hash ^ shader.BytecodeLength) * 1099511628211ull;
            for (std::size_t i = 0; i < shader.BytecodeLength; ++i)
                hash = (hash ^ bytes[i]) * 1099511628211ull;
        }
        return hash;
    }

public:
    HRESULT create(ID3D12Device *device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC &desc,
        std::uint64_t stateKey, ID3D12PipelineState **pipeline)
    {
        try { open(device); } catch (...) { library_.Reset(); input_.clear(); keys_.clear(); }
        if (!library_) return device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(pipeline));
        const auto started = std::chrono::steady_clock::now();
        const Key key{stateKey, bytecodeHash(desc)};
        wchar_t name[64];
        swprintf_s(name, L"r1-%016llx-%016llx", static_cast<unsigned long long>(key[0]),
            static_cast<unsigned long long>(key[1]));
        const bool known = std::find(keys_.begin(), keys_.end(), key) != keys_.end();
        const bool hit = known && SUCCEEDED(library_->LoadGraphicsPipeline(name, &desc, IID_PPV_ARGS(pipeline)));
        HRESULT result = S_OK;
        if (hit) ++hits_;
        else
        {
            ++misses_;
            result = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(pipeline));
            if (SUCCEEDED(result) && !known && keys_.size() < 8192)
            {
                try
                {
                    keys_.push_back(key);
                    if (SUCCEEDED(library_->StorePipeline(name, *pipeline))) dirty_ = true;
                    else keys_.pop_back();
                } catch (...) {} // The fresh PSO is usable without a cache.
            }
        }
#if HW_ENABLE_DIAGNOSTICS
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        if (ms >= 5.0)
            HW_DIAG_FPRINTF(stderr, "[PipelineCache] raster %s key=%016llx %.2f ms\n",
                hit ? "hit" : "create", static_cast<unsigned long long>(stateKey), ms);
#endif
        return result;
    }

    void close() noexcept
    {
        if (hits_ || misses_)
            HW_DIAG_FPRINTF(stderr, "[PipelineCache] raster summary: %u hits, %u creations\n", hits_, misses_);
        try
        {
            if (dirty_ && library_ && !path_.empty())
            {
                const auto size = library_->GetSerializedSize();
                if (size > 0 && size <= limit - sizeof(Header) - keys_.size() * sizeof(Key))
                {
                    std::vector<unsigned char> bytes(size);
                    if (SUCCEEDED(library_->Serialize(bytes.data(), bytes.size())))
                    {
                        std::filesystem::create_directories(path_.parent_path());
                        auto temporary = path_; temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
                        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
                        const Header header{magic, static_cast<std::uint32_t>(keys_.size()), static_cast<std::uint32_t>(size)};
                        file.write(reinterpret_cast<const char *>(&header), sizeof(header));
                        file.write(reinterpret_cast<const char *>(keys_.data()), keys_.size() * sizeof(Key));
                        file.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
                        file.close();
                        if (!file || !MoveFileExW(temporary.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING))
                            DeleteFileW(temporary.c_str());
                    }
                }
            }
        } catch (...) {} // A cache failure must not interfere with shutdown.
        library_.Reset();
        input_.clear();
        keys_.clear();
        attempted_ = dirty_ = false;
        hits_ = misses_ = 0;
    }
};
}

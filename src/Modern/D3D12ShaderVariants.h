#pragma once

#include <d3d12.h>
#include <d3dcompiler.h>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

namespace hwmodern {

enum class ShaderModel { Compatibility, SM66, SM69 };

struct ShaderVariants
{
    D3D12_SHADER_BYTECODE sm69 = {};
    D3D12_SHADER_BYTECODE sm66 = {};

    constexpr ShaderVariants() = default;

    template <std::size_t N69, std::size_t N66>
    constexpr ShaderVariants(const unsigned char (&v69)[N69], const unsigned char (&v66)[N66])
        : sm69{v69, N69}, sm66{v66, N66} {}

    D3D12_SHADER_BYTECODE get(ShaderModel model) const
    {
        return model == ShaderModel::SM69 ? sm69 : sm66;
    }
};

inline ShaderModel preferredShaderModel(ID3D12Device *device)
{
    static const auto limit = [] {
        const char *requested = std::getenv("HW_D3D12_SHADER_MODEL");
        if (requested && !std::strcmp(requested, "legacy")) return ShaderModel::Compatibility;
        if (requested && !std::strcmp(requested, "6.6")) return ShaderModel::SM66;
        return ShaderModel::SM69;
    }();
    // Older SDK headers may not name 6.9. Older runtimes can return E_INVALIDARG
    // for an unknown query version, so probe the next target in that case.
    for (auto model : {ShaderModel::SM69, ShaderModel::SM66})
    {
        if (model > limit) continue;
        const auto target = static_cast<D3D_SHADER_MODEL>(model == ShaderModel::SM69 ? 0x69 : 0x66);
        D3D12_FEATURE_DATA_SHADER_MODEL support = {target};
        if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &support, sizeof(support))) &&
            support.HighestShaderModel >= target)
            return model;
    }
    return ShaderModel::Compatibility;
}

template <class Create>
HRESULT tryShaderModels(ID3D12Device *device, Create create)
{
    const ShaderModel preferred = preferredShaderModel(device);
    for (auto model : {ShaderModel::SM69, ShaderModel::SM66})
    {
        if (model <= preferred && SUCCEEDED(create(model))) return S_OK;
    }
    return create(ShaderModel::Compatibility);
}

inline D3D12_SHADER_BYTECODE shaderBytecode(ID3DBlob *blob)
{
    return blob ? D3D12_SHADER_BYTECODE{blob->GetBufferPointer(), blob->GetBufferSize()}
                : D3D12_SHADER_BYTECODE{};
}

} // namespace hwmodern

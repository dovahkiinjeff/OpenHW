struct ShipIndirectGroup
{
    float center[3], viewportWidth;
    float extent[3], viewportHeight;
    UINT firstInstance, instanceCount, fullIndexCount, reducedIndexCount;
};
static_assert(sizeof(ShipIndirectGroup) == 48, "HullBatch layout in ShipIndirect.hlsl");

struct ShipIndirectDraw
{
    UINT firstVisible;
    D3D12_DRAW_INDEXED_ARGUMENTS draw;
};
static_assert(sizeof(ShipIndirectDraw) == 24, "Indirect argument layout in ShipIndirect.hlsl");

constexpr auto shipIndirectRead = D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT |
    D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

struct PreparedShipBatches
{
    D3D12_GPU_VIRTUAL_ADDRESS instances = 0;
    ID3D12Resource *indirect = nullptr;
    UINT countsOffset = 0;
    UINT visibleOffset = 0;
};

bool initializeShipIndirect(ID3D12Device *device)
{
    if (r.shipDrawSignature) return true;
    if (r.shipIndirectUnavailable) return false;
    r.shipIndirectUnavailable = true;

    D3D12_ROOT_PARAMETER parameters[5] = {};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[1].Descriptor.ShaderRegister = 1;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[3].Constants.Num32BitValues = 4;
    parameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[4].Descriptor.ShaderRegister = 2;
    D3D12_ROOT_SIGNATURE_DESC description = {};
    description.NumParameters = _countof(parameters);
    description.pParameters = parameters;
    ComPtr<ID3DBlob> root;
    if (FAILED(D3D12SerializeRootSignature(&description, D3D_ROOT_SIGNATURE_VERSION_1, &root, nullptr)) ||
        FAILED(device->CreateRootSignature(0, root->GetBufferPointer(), root->GetBufferSize(),
            IID_PPV_ARGS(&r.shipIndirectRoot)))) return false;

    D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {};
    pipeline.pRootSignature = r.shipIndirectRoot.Get();
    if (FAILED(hwmodern::tryShaderModels(device, [&](hwmodern::ShaderModel model) {
        if (model == hwmodern::ShaderModel::Compatibility) return E_FAIL;
        pipeline.CS = hwmodern::shaders::BuildShipDrawsCS.get(model);
        return device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(r.shipCullPipeline.ReleaseAndGetAddressOf()));
    }))) return false;

    D3D12_INDIRECT_ARGUMENT_DESC arguments[2] = {};
    arguments[0].Type = D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT;
    arguments[0].Constant.RootParameterIndex = 19;
    arguments[0].Constant.Num32BitValuesToSet = 1;
    arguments[1].Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
    D3D12_COMMAND_SIGNATURE_DESC signature = {};
    signature.ByteStride = sizeof(ShipIndirectDraw);
    signature.NumArgumentDescs = _countof(arguments);
    signature.pArgumentDescs = arguments;
    if (FAILED(device->CreateCommandSignature(&signature, r.root.Get(), IID_PPV_ARGS(&r.shipDrawSignature))))
        return false;
    r.shipIndirectUnavailable = false;
    return true;
}

void dispatchShipIndirect(ID3D12Device *device, ID3D12GraphicsCommandList *list,
                         const std::vector<ShipIndirectGroup> &groups, const std::vector<UINT> &stateIndices,
                         D3D12_GPU_VIRTUAL_ADDRESS fixedStates,
                         PreparedShipBatches &prepared)
{
    if (groups.empty() || groups.size() > D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION) return;
    auto &slot = r.shipIndirectSlots[r.activeSlot];
    const size_t groupBytes = groups.size() * sizeof(groups.front());
    const size_t instances = stateIndices.size();
    if (!ensurePersistentVertexUpload(device, groupBytes + instances * sizeof(UINT), slot.groups)) return;
    const UINT countsOffset = static_cast<UINT>(instances * sizeof(ShipIndirectDraw));
    const UINT visibleOffset = (countsOffset + static_cast<UINT>(groups.size()) * 4u + 15u) & ~15u;
    const UINT64 bytes = UINT64(visibleOffset) + UINT64(instances) * sizeof(UINT);
    if (slot.capacity < bytes)
    {
        D3D12_HEAP_PROPERTIES heap = {};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC buffer = {};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = (bytes + 65535u) & ~UINT64(65535u);
        buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
        buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        buffer.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        ComPtr<ID3D12Resource> output;
        if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer,
                D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(&output)))) return;
        slot.output = std::move(output);
        slot.capacity = buffer.Width;
        slot.state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    }
    std::memcpy(slot.groups.mapped, groups.data(), groupBytes);
    std::memcpy(slot.groups.mapped + groupBytes, stateIndices.data(), instances * sizeof(UINT));
    resourceBarrier(list, slot.output.Get(), slot.state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list->SetComputeRootSignature(r.shipIndirectRoot.Get());
    list->SetPipelineState(r.shipCullPipeline.Get());
    list->SetComputeRootShaderResourceView(0, slot.groups.resource->GetGPUVirtualAddress());
    list->SetComputeRootShaderResourceView(1, fixedStates);
    list->SetComputeRootUnorderedAccessView(2, slot.output->GetGPUVirtualAddress());
    const UINT constants[] = {countsOffset, visibleOffset, fixedStateStride,
                              offsetof(GpuFixedFunctionState, mvpRows)};
    list->SetComputeRoot32BitConstants(3, _countof(constants), constants, 0);
    list->SetComputeRootShaderResourceView(4, slot.groups.resource->GetGPUVirtualAddress() + groupBytes);
    list->Dispatch(static_cast<UINT>(groups.size()), 1, 1);
    resourceBarrier(list, slot.output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, shipIndirectRead);
    slot.state = shipIndirectRead;
    prepared.indirect = slot.output.Get();
    prepared.countsOffset = countsOffset;
    prepared.visibleOffset = visibleOffset;
}

struct HullBatch
{
    float3 center;
    float viewportWidth;
    float3 extent;
    float viewportHeight;
    uint firstInstance;
    uint instanceCount;
    uint fullIndexCount;
    uint reducedIndexCount;
};

StructuredBuffer<HullBatch> Batches : register(t0);
ByteAddressBuffer ShipStates : register(t1);
StructuredBuffer<uint> StateIndices : register(t2);
RWByteAddressBuffer IndirectOutput : register(u0);

cbuffer CullLayout : register(b0)
{
    uint CountsOffset;
    uint VisibleOffset;
    uint StateStride;
    uint MvpOffset;
};

// Matching the CPU's bounded lookahead keeps each group small enough to
// preserve draw order while compacting its visible instances on the GPU.
groupshared uint VisibleLod[192];

bool outside(float4 w, float4 axis, float4 center, float3 extent)
{
    const float4 plane = w + axis;
    const float radius = dot(abs(plane.xyz), extent);
    const float distance = dot(plane, center);
    const float4 magnitude = abs(w) + abs(axis);
    const float tolerance = 0.00002 * (dot(magnitude, abs(center)) + dot(magnitude.xyz, extent) + 1.0);
    return distance + radius < -tolerance;
}

uint visibleLod(HullBatch batch, uint instance)
{
    const uint mvp = StateIndices[instance] * StateStride + MvpOffset;
    const float4 x = asfloat(ShipStates.Load4(mvp));
    const float4 y = asfloat(ShipStates.Load4(mvp + 16));
    const float4 z = asfloat(ShipStates.Load4(mvp + 32));
    const float4 w = asfloat(ShipStates.Load4(mvp + 48));
    const float4 center = float4(batch.center, 1);

    // The vertex shader applies the GL to D3D Y/Z conversion after the MVP.
    if (outside(w, x, center, batch.extent) || outside(w, -x, center, batch.extent) ||
        outside(w, y, center, batch.extent) || outside(w, -y, center, batch.extent) ||
        outside(w, z, center, batch.extent) || outside(w, -z, center, batch.extent)) return 0;

    if (batch.reducedIndexCount == 0) return 1;
    const float centerW = dot(w, center);
    const float extentW = dot(abs(w.xyz), batch.extent);
    const float nearestW = centerW - extentW;
    if (nearestW <= 0.0001 ||
        dot(w + z, center) <= dot(abs(w.xyz + z.xyz), batch.extent)) return 1;

    // Bound the projected size around the center, including variation in W.
    // Keep the full authored part while a reduction could be visible on screen.
    const float width = batch.viewportWidth *
        (dot(abs(x.xyz), batch.extent) + abs(dot(x, center) / centerW) * extentW) / nearestW;
    const float height = batch.viewportHeight *
        (dot(abs(y.xyz), batch.extent) + abs(dot(y, center) / centerW) * extentW) / nearestW;
    return width <= 24.0 && height <= 24.0 ? 2 : 1;
}

void writeDraw(HullBatch batch, uint command, uint detail, uint firstVisible, uint count)
{
    const bool reduced = detail == 2;
    const uint address = (batch.firstInstance + command) * 24;
    // Root constant followed by D3D12_DRAW_INDEXED_ARGUMENTS.
    IndirectOutput.Store4(address, uint4(batch.firstInstance + firstVisible,
        reduced ? batch.reducedIndexCount : batch.fullIndexCount, count,
        reduced ? batch.fullIndexCount : 0));
    IndirectOutput.Store2(address + 16, uint2(0, 0));
}

[numthreads(64, 1, 1)]
void BuildShipDrawsCS(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    const HullBatch batch = Batches[group.x];
    for (uint i = lane; i < batch.instanceCount; i += 64)
        VisibleLod[i] = visibleLod(batch, batch.firstInstance + i);
    GroupMemoryBarrierWithGroupSync();

    if (lane != 0) return;
    uint visible = 0;
    uint command = 0;
    uint start = 0;
    uint detail = 0;
    for (uint i = 0; i < batch.instanceCount; ++i)
    {
        const uint next = VisibleLod[i];
        if (next == 0) continue;
        if (detail != next)
        {
            if (visible != start) writeDraw(batch, command++, detail, start, visible - start);
            start = visible;
            detail = next;
        }
        IndirectOutput.Store(VisibleOffset + (batch.firstInstance + visible) * 4,
            StateIndices[batch.firstInstance + i]);
        ++visible;
    }
    if (visible != start) writeDraw(batch, command++, detail, start, visible - start);
    IndirectOutput.Store(CountsOffset + group.x * 4, command);
}

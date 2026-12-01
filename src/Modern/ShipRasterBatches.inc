namespace {
#include "ShipIndirect.inc"

struct ShipRasterBatch
{
    ID3D12PipelineState *pipeline = nullptr;
    ID3D12PipelineState *indirectPipeline = nullptr;
    UINT indirectGroup = 0;
    UINT firstInstance = 0;
    UINT instanceCount = 0;
    bool moved = false;
};

struct ShipRasterBatchStats
{
    unsigned draws = 0;
    unsigned instances = 0;
    unsigned indirectCalls = 0;
    unsigned indirectCandidates = 0;
};

struct RasterBounds
{
    double left = 0, top = 0, right = 0, bottom = 0;
    enum { Unchecked, Valid, Unknown } status = Unchecked;
};

std::vector<ShipRasterBatch> shipRasterBatches;
std::vector<UINT> shipRasterStates;
std::vector<ShipIndirectGroup> shipIndirectGroups;
std::vector<RasterBounds> shipRasterBounds;
std::vector<size_t> nextSameHull;
std::unordered_map<const ImmutableRasterGeometry *, size_t> nextHullByGeometry;
ShipRasterBatchStats lastShipRasterBatches;

bool batchableHull(const RasterCommand &command)
{
    const auto &state = command.state;
    return command.shipHull && command.immutableGeometry && state.worldScene &&
        !state.blend && state.depthTest && state.depthWrite &&
        (state.depthFunc == GL_LESS || state.depthFunc == GL_LEQUAL) &&
        state.polygonMode == GL_FILL && command.gpuFixedFunctionEnabled &&
        command.fixedStateIndex < gFrameFixedStates.size() &&
        !command.engineTrail;
}

bool sameHullMaterial(size_t a, size_t b)
{
    const auto &left = gCommands[a];
    const auto &right = gCommands[b];
    const auto &x = left.state;
    const auto &y = right.state;
    if (x.depthFunc != y.depthFunc || x.cullFace != y.cullFace || x.cullMode != y.cullMode ||
        x.texture2D != y.texture2D || x.texture != y.texture || x.texEnvMode != y.texEnvMode ||
        x.alphaTest != y.alphaTest || x.alphaFunc != y.alphaFunc || x.alphaRef != y.alphaRef ||
        x.blendSrc != y.blendSrc || x.blendDst != y.blendDst ||
        x.scissor != y.scissor || x.fog != y.fog ||
        x.engineBlend != y.engineBlend || x.engineIdleTexture != y.engineIdleTexture ||
        x.materialIdentity != y.materialIdentity || x.engineIdleMaterial != y.engineIdleMaterial ||
        x.emissionGain != y.emissionGain || x.engineIdleEmissionGain != y.engineIdleEmissionGain ||
        std::memcmp(x.viewport, y.viewport, sizeof(x.viewport)) ||
        (x.scissor && std::memcmp(x.scissorBox, y.scissorBox, sizeof(x.scissorBox))) ||
        (x.fog && std::memcmp(x.fogColor, y.fogColor, sizeof(x.fogColor))))
        return false;

    if (!missionLightingEnabled)
        return true;
    const bool leftReceiver = missionCaster(left);
    if (leftReceiver != missionCaster(right))
        return false;
    if (!leftReceiver)
        return true;

    const auto &leftFixed = gFrameFixedStates[left.fixedStateIndex];
    const auto &rightFixed = gFrameFixedStates[right.fixedStateIndex];
    if (std::memcmp(leftFixed.materialEmission, rightFixed.materialEmission,
                    sizeof(leftFixed.materialEmission)))
        return false;
    const auto &leftLights = missionSelections[a];
    const auto &rightLights = missionSelections[b];
    return leftLights[1] == rightLights[1] &&
        (leftLights[0] == rightLights[0] ||
         std::equal(missionIndices.begin() + leftLights[0],
                    missionIndices.begin() + leftLights[0] + leftLights[1],
                    missionIndices.begin() + rightLights[0]));
}

bool expandProjectedBounds(RasterBounds &bounds, const RasterCommand &command,
                           const float position[4])
{
    const auto &rows = gFrameFixedStates[command.fixedStateIndex].mvpRows;
    const auto project = [&](unsigned row) {
        const float *m = rows + row * 4;
        double value = 0, magnitude = 0;
        for (unsigned i = 0; i < 4; ++i)
        {
            const double term = double(m[i]) * position[i];
            value += term;
            magnitude += std::abs(term);
        }
        return std::pair<double, double>{value, magnitude * 0.000002};
    };
    const auto w = project(3);
    if (!std::isfinite(w.first) || w.first <= w.second + 0.00001)
        return false;
    const auto x = project(0);
    const auto y = project(1);
    const auto *viewport = command.state.viewport;
    const auto screenAxis = [&](auto axis, unsigned n) {
        const double scale = 0.5 * std::max(1, viewport[n + 2]);
        const double ndc = axis.first / w.first;
        const double tolerance = (axis.second + std::abs(ndc) * w.second) /
                                 (w.first - w.second);
        const double pixel = viewport[n] + scale * (1 + ndc);
        const double pad = 2 + scale * tolerance;
        return std::pair<double, double>{pixel - pad, pixel + pad};
    };
    // LegacyVS flips clip Y and the D3D viewport flips it back into target rows.
    const auto horizontal = screenAxis(x, 0);
    const auto vertical = screenAxis(y, 1);
    if (!std::isfinite(horizontal.first) || !std::isfinite(horizontal.second) ||
        !std::isfinite(vertical.first) || !std::isfinite(vertical.second))
        return false;
    bounds.left = std::min(bounds.left, horizontal.first);
    bounds.right = std::max(bounds.right, horizontal.second);
    bounds.top = std::min(bounds.top, vertical.first);
    bounds.bottom = std::max(bounds.bottom, vertical.second);
    return true;
}

const RasterBounds &shipDrawBounds(size_t index)
{
    auto &bounds = shipRasterBounds[index];
    if (bounds.status != RasterBounds::Unchecked)
        return bounds;
    constexpr double inf = std::numeric_limits<double>::infinity();
    bounds = {inf, inf, -inf, -inf, RasterBounds::Unknown};
    const auto &command = gCommands[index];
    if (command.type != RasterCommand::Draw || !command.gpuFixedFunctionEnabled ||
        command.fixedStateIndex >= gFrameFixedStates.size() ||
        command.topology != D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST ||
        command.state.polygonMode != GL_FILL || !command.vertexCount)
        return bounds;
    if (command.immutableGeometry)
    {
        const auto &mesh = *command.immutableGeometry;
        for (unsigned corner = 0; corner < 8; ++corner)
        {
            float position[4] = {0, 0, 0, 1};
            for (unsigned axis = 0; axis < 3; ++axis)
                position[axis] = corner & (1u << axis) ? mesh.boundsMax[axis] : mesh.boundsMin[axis];
            if (!expandProjectedBounds(bounds, command, position))
                return bounds;
        }
    }
    else
    {
        // Small badges and nearby FX can be crossed when disjoint. Keep large
        // streams, copies and unprojectable primitives in their original order.
        if (command.vertexCount > 96 ||
            command.firstVertex + command.vertexCount > gFrameVertices.size())
            return bounds;
        for (size_t i = 0; i < command.vertexCount; ++i)
            if (!expandProjectedBounds(bounds, command, gFrameVertices[command.firstVertex + i].position))
                return bounds;
    }
    bounds.status = RasterBounds::Valid;
    return bounds;
}

bool canMoveHull(size_t first, size_t candidate)
{
    for (size_t i = first + 1; i < candidate; ++i)
    {
        if (shipRasterBatches[i].moved)
            continue;
        const auto &moving = shipDrawBounds(candidate);
        const auto &crossed = shipDrawBounds(i);
        if (moving.status != RasterBounds::Valid || crossed.status != RasterBounds::Valid ||
            !(moving.right < crossed.left || crossed.right < moving.left ||
              moving.bottom < crossed.top || crossed.bottom < moving.top))
            return false;
    }
    return true;
}

void prepareShipIndirectGroups(ID3D12Device *device, size_t count)
{
    for (size_t i = 0; i < count; ++i)
    {
        auto &batch = shipRasterBatches[i];
        const auto &command = gCommands[i];
        if (batch.moved || !batchableHull(command)) continue;
        const auto &geometry = *command.immutableGeometry;
        ShipIndirectGroup group = {};
        bool validBounds = true;
        for (unsigned axis = 0; axis < 3; ++axis)
        {
            const float lo = geometry.boundsMin[axis];
            const float hi = geometry.boundsMax[axis];
            group.center[axis] = lo * 0.5f + hi * 0.5f;
            group.extent[axis] = hi * 0.5f - lo * 0.5f;
            validBounds = validBounds && std::isfinite(group.center[axis]) &&
                std::isfinite(group.extent[axis]) && lo <= hi;
        }
        if (!validBounds) continue;
        batch.indirectPipeline = pipelineFor(device, command, false, false,
            missionLightingEnabled && missionCaster(command), false, true);
        if (!batch.indirectPipeline) continue;

        if (!batch.instanceCount)
        {
            batch.firstInstance = static_cast<UINT>(shipRasterStates.size());
            shipRasterStates.push_back(static_cast<UINT>(command.fixedStateIndex));
        }
        group.firstInstance = batch.firstInstance;
        group.instanceCount = std::max(1u, batch.instanceCount);
        group.fullIndexCount = static_cast<UINT>(geometry.indexCount);
        group.reducedIndexCount = command.state.alphaTest ? 0u : static_cast<UINT>(geometry.reducedIndexCount);
        group.viewportWidth = static_cast<float>(std::max(1, command.state.viewport[2]));
        group.viewportHeight = static_cast<float>(std::max(1, command.state.viewport[3]));
        batch.indirectGroup = static_cast<UINT>(shipIndirectGroups.size());
        shipIndirectGroups.push_back(group);
    }
}

PreparedShipBatches prepareShipRasterBatches(ID3D12Device *device, ID3D12GraphicsCommandList *list,
    D3D12_GPU_VIRTUAL_ADDRESS fixedStates, size_t count, const SnapshotCopyTarget *copies, size_t copyCount)
{
    lastShipRasterBatches = {};
    const auto candidates = std::count_if(gCommands.begin(), gCommands.begin() + count, batchableHull);
    if (!candidates || gFrameFixedStates.size() > UINT_MAX / fixedStateStride ||
        candidates > UINT_MAX / fixedStateStride) return {};
    try
    {
        shipRasterBatches.assign(count, {});
        shipRasterBounds.assign(count, {});
        shipRasterStates.clear();
        shipIndirectGroups.clear();
        nextSameHull.assign(count, count);
        nextHullByGeometry.clear();
        size_t orderBoundary = count;
        for (size_t i = count; i-- > 0;)
        {
            const auto &draw = gCommands[i];
            if (draw.type != RasterCommand::Draw)
                orderBoundary = i;
            if (!batchableHull(draw))
                continue;
            const auto location = nextHullByGeometry.emplace(draw.immutableGeometry.get(), i);
            if (!location.second)
            {
                if (location.first->second < orderBoundary)
                    nextSameHull[i] = location.first->second;
                location.first->second = i;
            }
        }

        for (size_t first = 0; first < count; ++first)
        {
            auto &batch = shipRasterBatches[first];
            if (batch.moved || nextSameHull[first] == count)
                continue;
            // Limit ordering checks to nearby draws even in fleet-scale scenes.
            size_t limit = std::min(count, first + 192);
            for (size_t i = 0; i < copyCount; ++i)
                if (copies[i].target && copies[i].commandCount > first)
                    limit = std::min(limit, copies[i].commandCount);
            for (size_t j = nextSameHull[first]; j < limit; j = nextSameHull[j])
            {
                if (shipRasterBatches[j].moved ||
                    !sameHullMaterial(first, j) || !canMoveHull(first, j))
                    continue;
                if (!batch.instanceCount)
                {
                    const auto &draw = gCommands[first];
                    batch.pipeline = pipelineFor(device, draw, false, false,
                        missionLightingEnabled && missionCaster(draw), true);
                    if (!batch.pipeline)
                        return {};
                    batch.firstInstance = static_cast<UINT>(shipRasterStates.size());
                    shipRasterStates.push_back(static_cast<UINT>(draw.fixedStateIndex));
                    batch.instanceCount = 1;
                }
                shipRasterStates.push_back(static_cast<UINT>(gCommands[j].fixedStateIndex));
                shipRasterBatches[j].moved = true;
                ++batch.instanceCount;
            }
        }
        // Small views use the direct path. Fleets also cull individually bound
        // hull parts, even when their geometry/material could not be batched.
        if (fixedStates && candidates >= 16 && initializeShipIndirect(device))
            prepareShipIndirectGroups(device, count);
        PreparedShipBatches prepared;
        dispatchShipIndirect(device, list, shipIndirectGroups, shipRasterStates, fixedStates, prepared);

        // Indirect draws reuse the palette and transform buffer already needed
        // by the rest of raster replay. Only compatibility batches pack states.
        const auto needsPacked = [&](const ShipRasterBatch &batch) {
            return batch.instanceCount && (!prepared.indirect || !batch.indirectPipeline);
        };
        if (std::any_of(shipRasterBatches.begin(), shipRasterBatches.end(), needsPacked))
        {
            auto &upload = r.shipInstanceUploads[r.activeSlot];
            if (!ensurePersistentVertexUpload(device, shipRasterStates.size() * sizeof(GpuFixedFunctionState), upload))
                return {};
            for (const auto &batch : shipRasterBatches)
                if (needsPacked(batch))
                    for (UINT i = batch.firstInstance; i < batch.firstInstance + batch.instanceCount; ++i)
                        std::memcpy(upload.mapped + i * sizeof(GpuFixedFunctionState),
                            &gFrameFixedStates[shipRasterStates[i]], sizeof(GpuFixedFunctionState));
            prepared.instances = upload.resource->GetGPUVirtualAddress();
        }
        return prepared;
    }
    catch (const std::bad_alloc &)
    {
        return {};
    }
}
}

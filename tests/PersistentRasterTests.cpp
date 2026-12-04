// Actual production recorder + D3D12 replay, offscreen. No window/game/settings.
#include "../src/Modern/LegacyD3D12GL.cpp"
#include "../src/Modern/D3D12AgilityRuntime.h"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <d3d12sdklayers.h>
#include "../src/Game/ModernText.h"
#undef min
#undef max
extern "C" void hwTestSetClassicShade(const HWLegacyShadeState *);
extern "C" void hwTestEmitClassicShade(const float[3]);
extern "C" int hwTestCaptureClassicShade(HWLegacyShadeState *);
static void check(bool ok,const char *message){if(!ok)throw std::runtime_error(message);}
static void hr(HRESULT value,const char *message){check(SUCCEEDED(value),message);}
struct V {float xyz[3];int normal;};
struct N {float xyz[3],padding;};
struct P {int normal;unsigned short indices[3],material;float uv[3][2];};
struct Fixture {
    V v[4]={{{-.9f,-.9f,0},2},{{.9f,-.9f,0},3},{{.9f,.9f,0},4},{{-.9f,.9f,0},5}};
    N n[6]={{{0,0,1},0},{{.1f,.2f,.7f},0},{{0,0,1},0},{{.2f,0,.8f},0},{{0,.3f,.4f},0},{{-.5f,0,.5f},0}};
    P p[2]={{0,{0,1,2},0,{{0,0},{1,0},{1,1}}},{1,{0,2,3},0,{{0,0},{1,1},{0,1}}}};
    HWPersistentMeshSource source(){HWPersistentMeshSource s={};s.identity=p;s.vertices=v;s.normals=n;s.polygons=p;
        s.vertexCount=4;s.normalCount=6;s.polygonCount=2;s.vertexStride=sizeof(V);s.normalStride=sizeof(N);s.polygonStride=sizeof(P);
        s.normalIndexOffset=offsetof(V,normal);s.faceNormalOffset=offsetof(P,normal);s.materialOffset=offsetof(P,material);
        for(unsigned c=0;c<3;++c){s.indexOffset[c]=unsigned(offsetof(P,indices)+c*2);s.uvOffset[c]=unsigned(offsetof(P,uv)+c*8);}return s;}
};
static void checkAccounting(ID3D12Device *device) {
    size_t entries=0,staging=0;
    std::vector<const ImmutableRasterGeometry *> seen;
    auto visit=[&](const std::shared_ptr<ImmutableRasterGeometry> &entry){
        if(std::find(seen.begin(),seen.end(),entry.get())!=seen.end())return;
        seen.push_back(entry.get());entries+=entry->charge;
        if(entry->vertices)check(entry->vertexAllocationBytes==immutableAllocationBytes(device,entry->vertices.Get()),"vertex allocation charge differs from real allocation");
        if(entry->indices)check(entry->indexAllocationBytes==immutableAllocationBytes(device,entry->indices.Get()),"index allocation charge differs from real allocation");
        if(entry->vertices&&entry->indices&&entry->data.vertices.empty()&&entry->data.indices.empty())
            check(entry->charge==entry->vertexAllocationBytes+entry->indexAllocationBytes,"warm cache still charges discarded CPU/staging reservation");
    };
    for (const auto &mesh : gImmutableMeshes)
        for (const auto &run : mesh.second.runs)
            for (const auto &entry : run.geometry)
                if (entry) visit(entry);
    for(const auto &command:gCommands)if(command.immutableGeometry)visit(command.immutableGeometry);
    for(unsigned slot=0;slot<kFrameSlots;++slot) {
        for(const auto &entry:r.geometryFlight[slot])visit(entry);
        for(const auto &ticket:r.geometryStagingFlight[slot]){
            check(ticket->charge==immutableAllocationBytes(device,ticket->resource.Get()),"staging ticket charge differs from real allocation");
            staging+=ticket->charge;
        }
    }
    check(staging==gPersistentGeometryStagingCharge,"staging ownership charge mismatch");
    check(entries+staging==gPersistentGeometryCharge,"live/reserved geometry accounting mismatch");
    check(gPersistentGeometryCharge<=kPersistentGeometryBudget,"geometry cache exceeded its bound");
}
static std::vector<unsigned char> draw(ID3D12Device *device,ID3D12CommandQueue *queue,
    const HWPersistentMeshSource &source,Fixture &f,const HWLegacyShadeState &shade,
    bool persistent,bool smooth,unsigned scenario,unsigned long long &uploaded,
    bool batchFleet = false, bool fastHullRecording = false, double *recordMilliseconds = nullptr) {
    // The test waits for each submission before reusing this slot, matching
    // the production presenter's existing slot-fence ownership contract.
    {
        // Isolate staging retirement from independently valid retirement of
        // unregistered geometry whose final owner was this completed slot.
        const auto retainedFlight=r.geometryFlight[0];
        const auto beforeRetirement=gPersistentGeometryCharge,stagingBefore=gPersistentGeometryStagingCharge;
        hwlegacyd3d12::beginFrame(0);
        check(gPersistentGeometryStagingCharge==0 && gPersistentGeometryCharge==beforeRetirement-stagingBefore,
            "slot retirement did not release exactly its fenced staging charge");
    }
    hwglBeginFrame(32,32,0);
    hwglMatrixMode(GL_PROJECTION);hwglLoadIdentity();hwglMatrixMode(GL_MODELVIEW);hwglLoadIdentity();
    hwglTranslatef(.03f,-.02f,0);hwglScalef(.9f,.8f,1);
    hwglDisable(GL_LIGHTING);hwglDisable(GL_CULL_FACE);hwglDisable(GL_FOG);hwglDisable(GL_CLIP_PLANE0);hwglDisable(GL_BLEND);
    hwglDisable(GL_TEXTURE_2D);g.draw.engineBlend=-1;
    if(scenario==1){const double plane[]={1,0,0,0};hwglClipPlane(GL_CLIP_PLANE0,plane);hwglEnable(GL_CLIP_PLANE0);}
    if(scenario==2){hwglEnable(GL_BLEND);hwglBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);}
    if(scenario==4){
        const unsigned idle[]={0xff5030d0u};
        hwglBindTexture(GL_TEXTURE_2D,77);hwglTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,idle);
        hwglCaptureEngineIdle(.35f);
    }
    if(scenario==4||scenario==5){
        const unsigned pixels[]={0xff604020u,0xff20a040u,0xffe03090u,0xffd09050u};
        hwglBindTexture(GL_TEXTURE_2D,78);hwglTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,2,2,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
        hwglEnable(GL_TEXTURE_2D);
    }
    size_t fleetSnapshot = 0;
    if (scenario == 28)
    {
        // One white source sample and one blue ribbon sample remapped to red.
        // The third texel contains color but has zero texture alpha.
        const unsigned pixels[] = {0xffffffffu, 0xe20000beu, 0x000000ffu};
        hwglLoadIdentity();
        hwglDisable(GL_DEPTH_TEST);
        hwglDisable(GL_ALPHA_TEST);
        hwglDisable(GL_SCISSOR_TEST);
        hwglClearColor(0, 0, .125f, 1);
        hwglClear(GL_COLOR_BUFFER_BIT);
        hwglBindTexture(GL_TEXTURE_2D, 795);
        hwglTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 3, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        hwglTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        hwglEnable(GL_TEXTURE_2D);
        hwglEnable(GL_BLEND);
        hwglColor4f(1, 1, 1, 1);
        for (unsigned sample = 0; sample < 3; ++sample)
        {
            const float left = -1.f + sample * (2.f / 3.f);
            hwglBlendFunc(GL_SRC_ALPHA, sample == 0 ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
            for (unsigned layer = 0; layer < 3; ++layer)
            {
                hwglBegin(GL_QUADS);
                hwglTexCoord2f((sample + .5f) / 3.f, .5f);
                hwglVertex2f(left, -.5f);
                hwglVertex2f(left + .6f, -.5f);
                hwglVertex2f(left + .6f, .5f);
                hwglVertex2f(left, .5f);
                hwglEnd();
            }
        }
    }
    else if (scenario >= 20)
    {
        const bool multiMaterial = scenario == 26 || scenario == 27;
        hwglLoadIdentity();
        hwglEnable(GL_DEPTH_TEST);
        hwglDepthMask(GL_TRUE);
        hwglDepthFunc(GL_LEQUAL);
        hwglClearColor(0, 0, 0, 0);
        hwglClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        hwlegacyd3d12::beginScene(nullptr);
        if (multiMaterial)
        {
            const unsigned pixels[][4] = {
                {0xff2452dcu, 0xff2886c2u, 0xff24bce2u, 0xff108063u},
                {0xc078aa2du, 0xc043a266u, 0xc0cab124u, 0xc0baea45u},
            };
            for (unsigned i = 0; i < 2; ++i)
            {
                hwglBindTexture(GL_TEXTURE_2D, 7001 + i);
                hwglTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels[i]);
            }
            hwglEnable(GL_TEXTURE_2D);
            const double plane[] = {1, 0, 0, .65};
            hwglClipPlane(GL_CLIP_PLANE0, plane);
            hwglEnable(GL_CLIP_PLANE0);
        }
        const auto hull = [&](float x, float z, const HWLegacyShadeState &lighting) {
            hwglLoadIdentity();
            hwglTranslatef(x, 0, z);
            hwglScalef(.24f, .24f, 1);
            hwglSetShipHullDraw(batchFleet);
            HWShipHullRecording recording = {};
            if (fastHullRecording)
                check(hwglBeginShipHullRecording(&source, &recording) != 0, "begin fast hull recording");
            else if (batchFleet)
                check(hwglPrepareShipHullGeometry(&source) != 0, "generic hull geometry unavailable");
            const auto recordRun = [&](unsigned first, unsigned mode,
                                       const HWLegacyShadeState &runShade) {
                if (fastHullRecording)
                    return hwglRecordShipHullRun(&recording, first, mode, &runShade);
                hwglBegin(GL_TRIANGLES);
                const auto consumed = hwglDrawImmutableMesh(source.identity, first, mode, &runShade);
                hwglEnd();
                return consumed;
            };
            if (multiMaterial)
            {
                const size_t firstCommand = gCommands.size();
                hwglBindTexture(GL_TEXTURE_2D, 7001);
                hwglSurfaceMaterial(&f.p[0]);
                hwglCaptureEngineIdle(.35f);
                hwglBindTexture(GL_TEXTURE_2D, 7002);
                check(recordRun(0, 3, lighting) == 1, "smooth textured hull run");

                HWLegacyShadeState faded = lighting;
                faded.base[3] = .45f;
                hwglCaptureEngineIdle(-1.0f);
                hwglBindTexture(GL_TEXTURE_2D, 7001);
                hwglSurfaceMaterial(&f.p[1]);
                hwglEnable(GL_BLEND);
                hwglBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                check(recordRun(1, 1, faded) == 1, "flat faded hull run");
                hwglDisable(GL_BLEND);

                check(gCommands.size() == firstCommand + 2, "hull material runs were reordered or duplicated");
                const auto &smooth = gCommands[firstCommand].state;
                const auto &flat = gCommands[firstCommand + 1].state;
                check(smooth.materialIdentity == &f.p[0] && smooth.texture == 7002 &&
                      smooth.engineIdleTexture == 7001 && flat.materialIdentity == &f.p[1] &&
                      flat.texture == 7001 && flat.blend,
                    "hull recording did not retain per-run material state");
            }
            else
                check(recordRun(0, 3, lighting) == 2, "fleet hull draw");
            hwglSetShipHullDraw(0);
        };
        HWLegacyShadeState cool = shade;
        cool.base[0] = .05f;
        cool.base[1] = .45f;
        cool.base[2] = .68f;
        if (scenario == 25 || scenario == 27)
        {
            const auto start = std::chrono::steady_clock::now();
            for (unsigned i = 0; i < 160; ++i)
                hull(-.75f + (i % 8) * .20f, .5f - i * .002f, i & 1 ? cool : shade);
            if (recordMilliseconds)
                *recordMilliseconds = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - start).count();
        }
        else
        {
        hull(-.52f, .4f, shade);
        // An unrelated translucent draw can only be crossed by a disjoint hull.
        hwglLoadIdentity();
        hwglDisable(GL_DEPTH_TEST);
        hwglEnable(GL_BLEND);
        hwglBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        hwglColor4f(.85f, .30f, .15f, .75f);
        hwglBegin(GL_TRIANGLES);
        hwglVertex3f(-.65f, -.22f, 0);
        hwglVertex3f(-.38f, -.22f, 0);
        hwglVertex3f(-.52f, .2f, 0);
        hwglEnd();
        hwglEnable(GL_DEPTH_TEST);
        hwglDisable(GL_BLEND);
        if (scenario == 22) fleetSnapshot = gCommands.size();
        if (scenario == 23)
        {
            hwglEnable(GL_TEXTURE_2D);
            hwglBindTexture(GL_TEXTURE_2D, 0);
        }
        hull(scenario == 21 ? -.52f : .52f, 0, cool);
        if (scenario == 24 || scenario == 26) fleetSnapshot = gCommands.size();
        }
        hwlegacyd3d12::endScene();
    }
    else if(scenario>=10) {
        hwglMatrixMode(GL_PROJECTION);hwglLoadIdentity();hwglMatrixMode(GL_MODELVIEW);hwglLoadIdentity();
        hwglDisable(GL_DEPTH_TEST);hwglDisable(GL_SCISSOR_TEST);
        if(scenario>10) {
            const unsigned hull[]={0xff5030d0u};
            hwglBindTexture(GL_TEXTURE_2D,991);hwglTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,hull);
            hwglCaptureEngineIdle(scenario==11?0.0f:0.6f);
        }
        check(hwModernTextDraw("regular",16,2,2,0xffd0e0ffu,"AB",2)!=0,"production UI text draw failed");
    } else {
    hwTestSetClassicShade(&shade);HWLegacyShadeState captured{};check(hwTestCaptureClassicShade(&captured)!=0,"shade getter");
    hwglBegin(GL_TRIANGLES);
    if(persistent){
        check(hwglDrawImmutableMesh(source.identity,0,smooth?3u:1u,&captured)==2,"persistent draw admission");
        check(gFrameVertices.empty()&&gFrameIndices.empty(),"persistent draw decoded/copied transient vertices");
    }else for(unsigned pi=0;pi<2;++pi)for(unsigned c=0;c<3;++c){
        const auto vi=f.p[pi].indices[c];const auto ni=smooth?f.v[vi].normal:f.p[pi].normal;
        hwTestEmitClassicShade(f.n[ni].xyz);hwglTexCoord2f(f.p[pi].uv[c][0],f.p[pi].uv[c][1]);
        hwglVertex3fv(f.v[vi].xyz);
    }
    hwglEnd();
    }
    ComPtr<ID3D12CommandAllocator> allocator;hr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)),"allocator");
    ComPtr<ID3D12GraphicsCommandList> list;hr(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"list");
    D3D12_HEAP_PROPERTIES heap={};heap.Type=D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc={};desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;desc.Width=32;desc.Height=32;desc.DepthOrArraySize=1;desc.MipLevels=1;
    desc.Format=kRasterTargetFormat;desc.SampleDesc.Count=1;desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ComPtr<ID3D12Resource> target;hr(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&target)),"target");
    ComPtr<ID3D12Resource> snapshot;
    hwlegacyd3d12::SnapshotCopyTarget copy = {};
    if (fleetSnapshot)
    {
        hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&snapshot)), "fleet snapshot");
        copy = {snapshot.Get(), D3D12_RESOURCE_STATE_COMMON,
                D3D12_RESOURCE_STATE_COPY_SOURCE, fleetSnapshot};
    }
    check(hwlegacyd3d12::renderFrameSnapshots(device,list.Get(),target.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE,32,32,gCommands.size(),fleetSnapshot ? &copy : nullptr,fleetSnapshot ? 1 : 0),"production replay");
    checkAccounting(device);
    uploaded=gPersistentUploadBytes;
    if(persistent && scenario < 20 && uploaded && r.geometryAllocator.active()) {
        const auto &entry=gCommands.back().immutableGeometry;
        check(entry->charge==128u*1024u && gPersistentGeometryStagingCharge==128u*1024u,
            "tiny entry must charge 128 KiB live GPU plus 128 KiB pending staging, not 384 KiB forever");
    }
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout;UINT64 bytes=0;
    device->GetCopyableFootprints(&desc,0,1,0,&layout,nullptr,nullptr,&bytes);
    heap.Type=D3D12_HEAP_TYPE_READBACK;desc={};desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;desc.Width=bytes;desc.Height=1;desc.DepthOrArraySize=1;desc.MipLevels=1;desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> output;hr(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&output)),"readback");
    D3D12_TEXTURE_COPY_LOCATION dst={},src={};dst.pResource=output.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=layout;
    src.pResource=snapshot ? snapshot.Get() : target.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);hr(list->Close(),"close");ID3D12CommandList *lists[]={list.Get()};queue->ExecuteCommandLists(1,lists);
    ComPtr<ID3D12Fence> fence;hr(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence");
    HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);hr(queue->Signal(fence.Get(),1),"signal");hr(fence->SetEventOnCompletion(1,event),"event");check(WaitForSingleObject(event,10000)==WAIT_OBJECT_0,"headless completion");CloseHandle(event);
    void *mapped=nullptr;hr(output->Map(0,nullptr,&mapped),"read map");
    std::vector<unsigned char> pixels(32*32*8);
    for(unsigned y=0;y<32;++y)std::memcpy(pixels.data()+y*32*8,static_cast<unsigned char *>(mapped)+layout.Offset+y*layout.Footprint.RowPitch,32*8);
    output->Unmap(0,nullptr);hwglEndFrame();return pixels;
}

static void testReducedHullMesh()
{
    hwmodern::PersistentRasterData mesh;
    constexpr unsigned side = 16;
    mesh.vertices.resize(side * side);
    for (unsigned y = 0; y < side; ++y)
        for (unsigned x = 0; x < side; ++x)
        {
            auto &vertex = mesh.vertices[y * side + x];
            vertex.position[0] = static_cast<float>(x);
            vertex.position[1] = static_cast<float>(y);
            vertex.position[3] = vertex.normal[2] = 1;
            vertex.uv[0] = vertex.position[0] / (side - 1);
            vertex.uv[1] = vertex.position[1] / (side - 1);
            if (x + 1 < side && y + 1 < side)
            {
                const unsigned start = y * side + x;
                mesh.indices.insert(mesh.indices.end(), {start, start + 1, start + side + 1,
                    start, start + side + 1, start + side});
            }
        }
    const auto reduced = hwmodern::buildReducedHullIndices(mesh);
    check(!reduced.empty() && reduced.size() <= mesh.indices.size() / 2 && reduced.size() % 3 == 0,
        "smooth mesh did not produce a useful reduced hull LOD");
    const unsigned sourceCount = static_cast<unsigned>(mesh.vertices.size());
    check(std::all_of(reduced.begin(), reduced.end(), [sourceCount](unsigned index) { return index < sourceCount; }),
        "coarse LOD references a vertex outside the original material part");
    for (unsigned i = 0; i < side; ++i)
        for (unsigned edge : {i, i * side, side * side - 1 - i, (i + 1) * side - 1})
            check(std::find(reduced.begin(), reduced.end(), edge) != reduced.end(), "LOD removed a material edge");
}

static void testShipIndirectStream(ID3D12Device *device, ID3D12CommandQueue *queue)
{
    using namespace hwlegacyd3d12;
    check(initializeShipIndirect(device), "initialize fleet compute/indirect pipelines");
    GpuFixedFunctionState inputs[10] = {};
    for (auto &input : inputs)
        input.mvpRows[0] = input.mvpRows[5] = input.mvpRows[10] = input.mvpRows[15] = 1;
    inputs[1].mvpRows[3] = 5;
    inputs[2].mvpRows[0] = inputs[2].mvpRows[5] = .15f;
    inputs[3].mvpRows[11] = 5;
    inputs[4] = inputs[2];
    inputs[5].mvpRows[11] = -1.25f; // Near-plane intersection must survive at full LOD.
    inputs[6].mvpRows[11] = -5;
    inputs[7].mvpRows[3] = 1.25f; // Side-plane intersection must survive.
    inputs[8].mvpRows[3] = 5;
    inputs[9].mvpRows[7] = -5;

    const std::vector<ShipIndirectGroup> groups = {
        {{0, 0, 0}, 128, {.5f, .5f, .5f}, 128, 0, 8, 240, 120},
        {{0, 0, 0}, 128, {.5f, .5f, .5f}, 128, 8, 2, 240, 120}
    };
    auto &fixedUpload = r.fixedStateUploads[r.activeSlot];
    check(ensurePersistentVertexUpload(device, _countof(inputs) * fixedStateStride, fixedUpload),
        "prepare existing raster fixed-state upload");
    const std::vector<UINT> stateIndices = {9, 8, 7, 6, 5, 4, 3, 2, 1, 0};
    for (size_t i = 0; i < stateIndices.size(); ++i)
        std::memcpy(fixedUpload.mapped + stateIndices[i] * fixedStateStride, &inputs[i], sizeof(inputs[i]));
    PreparedShipBatches result;

    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    hr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "fleet compute allocator");
    hr(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)),
        "fleet compute list");
    dispatchShipIndirect(device, list.Get(), groups, stateIndices, fixedUpload.resource->GetGPUVirtualAddress(), result);
    check(result.indirect != nullptr, "fleet compute did not emit a buffer");
    const UINT bytes = result.visibleOffset + _countof(inputs) * sizeof(UINT);
    D3D12_HEAP_PROPERTIES heap = {};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    auto buffer = result.indirect->GetDesc();
    buffer.Width = bytes;
    buffer.Flags = D3D12_RESOURCE_FLAG_NONE;
    ComPtr<ID3D12Resource> readback;
    hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST,
        nullptr, IID_PPV_ARGS(&readback)), "fleet command readback");
    resourceBarrier(list.Get(), result.indirect, shipIndirectRead, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(readback.Get(), 0, result.indirect, 0, bytes);
    resourceBarrier(list.Get(), result.indirect, D3D12_RESOURCE_STATE_COPY_SOURCE, shipIndirectRead);
    hr(list->Close(), "close fleet compute list");
    ID3D12CommandList *lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    ComPtr<ID3D12Fence> fence;
    hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "fleet compute fence");
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    hr(queue->Signal(fence.Get(), 1), "fleet compute signal");
    hr(fence->SetEventOnCompletion(1, event), "fleet compute event");
    check(WaitForSingleObject(event, 10000) == WAIT_OBJECT_0, "fleet compute timeout");
    CloseHandle(event);

    void *mapped = nullptr;
    hr(readback->Map(0, nullptr, &mapped), "fleet command map");
    const auto *data = static_cast<const unsigned char *>(mapped);
    UINT counts[2], visible[5];
    ShipIndirectDraw draws[3];
    std::memcpy(counts, data + result.countsOffset, sizeof(counts));
    std::memcpy(visible, data + result.visibleOffset, sizeof(visible));
    std::memcpy(draws, data, sizeof(draws));
    readback->Unmap(0, nullptr);
    const UINT expected[] = {9, 7, 5, 4, 2};
    check(counts[0] == 3 && counts[1] == 0, "GPU did not compact LOD draws or omit the off-screen batch");
    check(std::equal(std::begin(expected), std::end(expected), visible), "GPU visibility changed surviving order");
    check(draws[0].firstVisible == 0 && draws[0].draw.InstanceCount == 1 &&
          draws[0].draw.IndexCountPerInstance == 240 && draws[0].draw.StartIndexLocation == 0,
          "GPU did not keep the large hull at the full LOD");
    check(draws[1].firstVisible == 1 && draws[1].draw.InstanceCount == 2 &&
          draws[1].draw.IndexCountPerInstance == 120 && draws[1].draw.StartIndexLocation == 240,
          "GPU did not select and merge reduced LOD hulls");
    check(draws[2].firstVisible == 3 && draws[2].draw.InstanceCount == 2 &&
          draws[2].draw.IndexCountPerInstance == 240 && draws[2].draw.StartIndexLocation == 0,
          "GPU culled or reduced a hull intersecting a clip plane");
    std::cout << "PASS: GPU culls all-offscreen batches, retains clip-plane intersections, and emits ordered full/reduced LOD draw runs.\n";
}
struct EffectGuideResult { std::vector<unsigned char> color, snapshot, glow; std::vector<float> depth; };
static EffectGuideResult drawEffectGuides(ID3D12Device *device, ID3D12CommandQueue *queue,
                                         bool guides, unsigned size=64, bool cores=false, float background=.1f,
                                         bool bindingStress=false, unsigned inheritedDepth=0,
                                         unsigned glowFrame=0) {
    hwlegacyd3d12::setFrameGenerationGuidesEnabled(guides, glowFrame != 0);
    hwlegacyd3d12::beginFrame(0);hwglBeginFrame(size,size,0);
    check(!hwlegacyd3d12::frameGenerationEffectDepthResource(),"stale FX guide before current replay");
    auto perspective=[](){hwglMatrixMode(GL_PROJECTION);hwglLoadIdentity();hwglFrustum(-1,1,-1,1,1,1000);hwglMatrixMode(GL_MODELVIEW);hwglLoadIdentity();};
    perspective();hwglViewport(0,0,size,size);hwglDisable(GL_CULL_FACE);hwglDisable(GL_FOG);hwglDisable(GL_LIGHTING);
    hwglDisable(GL_TEXTURE_2D);hwglDisable(GL_ALPHA_TEST);hwglDisable(GL_CLIP_PLANE0);hwglDisable(GL_SCISSOR_TEST);
    hwglEngineGlow(0,0,0,0,0);g.draw.engineBlend=-1;
    hwglEnable(GL_DEPTH_TEST);hwglDepthFunc(GL_LESS);hwglDepthMask(GL_TRUE);hwglDisable(GL_BLEND);
    float red=.6f, green=.4f, blue=.2f;
    auto rect=[&](float u,float v,float z,float alpha,bool isPerspective=true){
        const float scale=isPerspective?z:1;hwglColor4f(red,green,blue,alpha);hwglBegin(GL_QUADS);
        for(const auto xy:std::array<std::array<float,2>,4>{{{{u-.09f,v-.09f}},{{u+.09f,v-.09f}},{{u+.09f,v+.09f}},{{u-.09f,v+.09f}}}})
            hwglVertex3f((xy[0]*2-1)*scale,(xy[1]*2-1)*scale,-z);
        hwglEnd();
    };
    auto trailDepthState=[&](bool poison){
        if (poison && inheritedDepth==1) hwglDisable(GL_DEPTH_TEST);
        else hwglEnable(GL_DEPTH_TEST);
        hwglDepthFunc(poison && inheritedDepth==2 ? GL_ALWAYS :
                      poison && inheritedDepth==3 ? GL_GREATER : GL_LESS);
        hwglDepthMask(poison && inheritedDepth ? GL_TRUE : GL_FALSE);
    };
    if (cores) {
        red=background; green=1-background; blue=.8f;
        for(float u:{.125f,.375f,.625f}) rect(u,.25f,8,1);
        rect(.875f,.25f,2,1);
        rect(.125f,.75f,8,1);rect(.625f,.75f,8,1);rect(.875f,.75f,8,1);
        red=.6f; green=.4f; blue=.2f;
        hwglEnable(GL_BLEND);hwglDepthMask(GL_FALSE);
        hwglBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        trailDepthState(true);
        hwglEngineTrail(TRUE);
        rect(.125f,.25f,4,1);rect(.375f,.25f,4,.96f);
        rect(.625f,.25f,6,1);rect(.625f,.25f,4,1);rect(.625f,.25f,7,1);
        rect(.875f,.25f,5,1); // Dense core still obeys real scene depth.
        rect(.125f,.75f,4,.5f); // Tail must still reveal background smoothly.
        // Glows keep the original additive/angular appearance; only trails
        // use the covering-core tag and source-over blend.
        hwglEngineTrail(FALSE);trailDepthState(false);hwglBlendFunc(GL_SRC_ALPHA,GL_ONE);
        hwglNormal3f(0,0,1);hwglEngineGlow(.7f,.3f,.1f,160.f/255.f,1);
        if (glowFrame)
        {
            hwglTranslatef(glowFrame == 1 ? 0.0f : 1.0f, 0, -4);
            hwglTrackEngineGlow(1, 0);
            hwglLoadIdentity(); // Keep the fixture's color geometry fixed.
        }
        rect(.875f,.75f,4,1); // Real production capital glow fragment shader.
        hwglTrackEngineGlow(0, 0);
        hwglEngineGlow(0,0,0,0,0);
        trailDepthState(true);hwglEngineTrail(TRUE);hwglBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        // Missiles use the native line PSO, rather than the ship-ribbon triangle
        // PSO. Check its sampled coverage, color and signed view-depth as well.
        auto missileLine=[&](float row,float alpha){
            hwglColor4f(.6f,.4f,.2f,alpha);hwglBegin(GL_LINES);
            hwglVertex3f((.54f*2-1)*4,(row*2-1)*4,-4);
            hwglVertex3f((.71f*2-1)*4,(row*2-1)*4,-4);hwglEnd();
        };
        missileLine(48.5f/64,1);missileLine(51.5f/64,.5f);
        missileLine(15.5f/64,1); // In front of the opaque hull at z=8.
        hwglColor4f(.6f,.4f,.2f,1);hwglBegin(GL_LINES);
        hwglVertex3f((.80f*2-1)*5,(15.5f/64*2-1)*5,-5);
        hwglVertex3f((.94f*2-1)*5,(15.5f/64*2-1)*5,-5);hwglEnd(); // Behind z=2.
        hwglEngineTrail(FALSE);
        trailDepthState(false);
        rect(.375f,.75f,4,1); // Scope ends: generic FX never gets core metadata.
        hwglMarkSnapshot(HW_LEGACY_RASTER_WORLD);
    } else {
    rect(.875f,.25f,2,1); // An opaque occluder must reject the hidden FX at z=5.
    hwglEnable(GL_BLEND);hwglDepthMask(GL_FALSE);hwglBlendFunc(GL_SRC_ALPHA,GL_ONE);
    rect(.125f,.25f,5,.5f);rect(.375f,.25f,4,0);
    rect(.625f,.25f,3,.5f);rect(.625f,.25f,8,.5f);rect(.875f,.25f,5,.5f);
    hwglBlendFunc(GL_ONE,GL_ONE);rect(.125f,.75f,6,0); // Emission ignores source alpha.
    hwglBlendFunc(GL_SRC_ALPHA,GL_ONE);
    hwglMatrixMode(GL_PROJECTION);hwglLoadIdentity();hwglOrtho(-1,1,-1,1,1,1000);hwglMatrixMode(GL_MODELVIEW);
    rect(.625f,.75f,4,.5f,false); // Ortho is not finite 3D FX, even before world end.
    perspective();hwglMarkSnapshot(HW_LEGACY_RASTER_WORLD);
    rect(.375f,.75f,1,.8f); // Deliberately perspective UI: only the world boundary excludes it.
    }
    if(bindingStress) {
        // Exercise consecutive identical bindings, state changes, custom sky
        // root constants, clears and an actual snapshot boundary in one list.
        // The reference reissues every binding; both paths keep every draw.
        const unsigned pixels[]={0xff705030u};
        const unsigned char skyBlocks[32]={};
        hwglBindTexture(GL_TEXTURE_2D,793);hwglCompressedTexImage2D(GL_TEXTURE_2D,0,0x8E8Fu,8,4,0,sizeof(skyBlocks),skyBlocks);
        hwglBindTexture(GL_TEXTURE_2D,792);hwglTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
        for(unsigned i=0;i<96;++i) {
            if(i==32)check(hwglRecordMissionSky(793,.4f)!=0,"binding stress sky record");
            if(i==64)hwglClear(GL_DEPTH_BUFFER_BIT);
            if(i%16==0)hwglViewport(0,0,i%32?size/2:size,size);
            if(i%12==0){hwglEnable(GL_SCISSOR_TEST);hwglScissor(i%24?0:size/4,0,size*3/4,size);}
            if(i%12==6)hwglDisable(GL_SCISSOR_TEST);
            if(i%8==0)hwglEnable(GL_TEXTURE_2D);
            if(i%8==4)hwglDisable(GL_TEXTURE_2D);
            rect(.125f+(i%4)*.2f,.25f+(i%3)*.2f,4,.15f);
        }
    }
    hwglMarkSnapshot(HW_LEGACY_RASTER_FINAL);
    ComPtr<ID3D12CommandAllocator> allocator;hr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)),"FX allocator");
    ComPtr<ID3D12GraphicsCommandList> list;hr(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"FX list");
    D3D12_HEAP_PROPERTIES heap={};heap.Type=D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc={};desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;desc.Width=size;desc.Height=size;
    desc.DepthOrArraySize=desc.MipLevels=1;desc.Format=kRasterTargetFormat;desc.SampleDesc.Count=1;desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ComPtr<ID3D12Resource> target;hr(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&target)),"FX target");
    ComPtr<ID3D12Resource> snapshot;
    if(bindingStress)hr(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&snapshot)),"binding snapshot target");
    const hwlegacyd3d12::SnapshotCopyTarget copyTarget={snapshot.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE,gSnapshots[HW_LEGACY_RASTER_WORLD]};
    check(hwlegacyd3d12::renderFrameSnapshots(device,list.Get(),target.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE,size,size,gCommands.size(),bindingStress?&copyTarget:nullptr,bindingStress?1:0),"FX replay");
    auto *effect=hwlegacyd3d12::frameGenerationEffectDepthResource();check(bool(effect)==guides,"FX guide presence");
    struct Readback { ComPtr<ID3D12Resource> buffer; D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout; unsigned bytesPerPixel; };
    auto copy=[&](ID3D12Resource *input,unsigned bpp){
        Readback output;output.bytesPerPixel=bpp;const auto d=input->GetDesc();UINT64 bytes=0;
        device->GetCopyableFootprints(&d,0,1,0,&output.layout,nullptr,nullptr,&bytes);
        D3D12_HEAP_PROPERTIES readHeap={};readHeap.Type=D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC read={};read.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;read.Width=bytes;read.Height=1;
        read.DepthOrArraySize=read.MipLevels=1;read.SampleDesc.Count=1;read.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        hr(device->CreateCommittedResource(&readHeap,D3D12_HEAP_FLAG_NONE,&read,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&output.buffer)),"FX readback");
        D3D12_TEXTURE_COPY_LOCATION src={},dst={};src.pResource=input;src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource=output.buffer.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=output.layout;
        list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);return output;
    };
    auto *glow = hwlegacyd3d12::frameGenerationGlowMotionResource();
    check(bool(glow) == (glowFrame == 2), "nozzle history must be continuous");
    auto color=copy(target.Get(),8);Readback depth,snapshotPixels,glowPixels;
    if (glow)
    {
        resourceBarrier(list.Get(), glow, effectGuideReadState, D3D12_RESOURCE_STATE_COPY_SOURCE);
        glowPixels = copy(glow, 8);
        resourceBarrier(list.Get(), glow, D3D12_RESOURCE_STATE_COPY_SOURCE, effectGuideReadState);
    }
    if(snapshot)snapshotPixels=copy(snapshot.Get(),8);
    if(effect){resourceBarrier(list.Get(),effect,effectGuideReadState,D3D12_RESOURCE_STATE_COPY_SOURCE);
        depth=copy(effect,4);resourceBarrier(list.Get(),effect,D3D12_RESOURCE_STATE_COPY_SOURCE,effectGuideReadState);}
    hr(list->Close(),"FX close");ID3D12CommandList *lists[]={list.Get()};queue->ExecuteCommandLists(1,lists);
    ComPtr<ID3D12Fence> fence;hr(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"FX fence");
    HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);hr(queue->Signal(fence.Get(),1),"FX signal");hr(fence->SetEventOnCompletion(1,event),"FX event");
    check(WaitForSingleObject(event,10000)==WAIT_OBJECT_0,"FX completion");CloseHandle(event);
    auto unpack=[&](Readback &input){std::vector<unsigned char> bytes(size*size*input.bytesPerPixel);void *mapped=nullptr;
        hr(input.buffer->Map(0,nullptr,&mapped),"FX map");for(unsigned y=0;y<size;++y)
            std::memcpy(bytes.data()+size*y*input.bytesPerPixel,static_cast<unsigned char*>(mapped)+input.layout.Offset+y*input.layout.Footprint.RowPitch,size*input.bytesPerPixel);
        input.buffer->Unmap(0,nullptr);return bytes;};
    EffectGuideResult result;result.color=unpack(color);
    if(snapshot)result.snapshot=unpack(snapshotPixels);
    if(glow)result.glow=unpack(glowPixels);
    if(effect){const auto bytes=unpack(depth);result.depth.resize(size*size);std::memcpy(result.depth.data(),bytes.data(),bytes.size());}
    hwglEndFrame();return result;
}
static void checkEffectGuides(ID3D12Device *device,ID3D12CommandQueue *queue) {
    for (bool enabled:{false,true}) for (bool write:{false,true})
        for (GLenum function:{GL_LESS,GL_LEQUAL,GL_ALWAYS,GL_GREATER}) {
            if(enabled)hwglEnable(GL_DEPTH_TEST);else hwglDisable(GL_DEPTH_TEST);
            hwglDepthMask(write?GL_TRUE:GL_FALSE);hwglDepthFunc(function);
            const GLboolean savedEnabled=hwglIsEnabled(GL_DEPTH_TEST);
            GLboolean savedWrite=GL_FALSE;GLint savedFunction=0;
            hwglGetBooleanv(GL_DEPTH_WRITEMASK,&savedWrite);hwglGetIntegerv(GL_DEPTH_FUNC,&savedFunction);
            check(bool(savedEnabled)==enabled && bool(savedWrite)==write && GLenum(savedFunction)==function,
                "depth scope did not capture the real inherited state");
            hwglEnable(GL_DEPTH_TEST);hwglDepthMask(GL_FALSE);hwglDepthFunc(GL_LEQUAL);
            hwglDepthMask(savedWrite);hwglDepthFunc(GLenum(savedFunction));
            if(savedEnabled)hwglEnable(GL_DEPTH_TEST);else hwglDisable(GL_DEPTH_TEST);
            check(g.draw.depthTest==enabled && g.draw.depthWrite==write && g.draw.depthFunc==function,
                "depth scope failed to restore the caller's exact state");
        }
    std::cout<<"PASS: native depth getter/scope roundtrip for enabled/disabled, write/no-write and LESS/LEQUAL/ALWAYS/GREATER.\n";
    for(bool guides:{false,true}) {
        _putenv_s("HW_RASTER_STATE_CACHE","0");
        const auto reference=drawEffectGuides(device,queue,guides,64,false,.1f,true);
        const auto referenceBindings=rasterReplayLastBindings;
        _putenv_s("HW_RASTER_STATE_CACHE","1");
        const auto cached=drawEffectGuides(device,queue,guides,64,false,.1f,true);
        const auto cachedBindings=rasterReplayLastBindings;
        check(reference.color==cached.color && reference.snapshot==cached.snapshot && reference.depth==cached.depth,
            "binding cache changed final color, intermediate snapshot or FX guides");
        check(referenceBindings.suppressed==0 && cachedBindings.suppressed>500 && cachedBindings.issued<referenceBindings.issued,
            "binding stress did not suppress redundant calls against forced baseline");
        std::cout<<"PASS: exact GPU binding-cache parity (FX "<<guides<<"): "<<cachedBindings.issued<<" calls vs "<<referenceBindings.issued<<", "<<cachedBindings.suppressed<<" redundant calls suppressed.\n";
    }
    _putenv_s("HW_RASTER_STATE_CACHE","");
    const auto off=drawEffectGuides(device,queue,false),on=drawEffectGuides(device,queue,true);
    check(!hwlegacyd3d12::frameGenerationEffectDepthFailed(),"healthy FX guide latched failure");
    check(off.color==on.color,"FX guidance changed original color pixels");
    auto depth=[&](float u,float v){return on.depth[unsigned(v*64)*64+unsigned(u*64)];};
    if (std::fabs(depth(.125f,.25f)-5)>=.0001f) {
        for(float v:{.25f,.75f}){for(float u:{.125f,.375f,.625f,.875f})std::cerr<<"FX depth("<<u<<","<<v<<")="<<depth(u,v)<<" ";std::cerr<<'\n';}
        for(unsigned y=0;y<64;++y)for(unsigned x=0;x<64;++x)if(on.depth[y*64+x]<FLT_MAX){std::cerr<<"first finite FX="<<x<<","<<y<<":"<<on.depth[y*64+x]<<'\n';y=64;break;}
    }
    check(std::fabs(depth(.125f,.25f)-5)<.0001f,"FX linear depth/orientation mismatch");
    check(depth(.375f,.25f)==FLT_MAX,"zero-alpha billboard wrote rectangular guide");
    check(std::fabs(depth(.625f,.25f)-3)<.0001f,"FX MIN blend did not keep nearest visible fragment");
    check(depth(.875f,.25f)==FLT_MAX,"opaque depth test did not occlude FX guide");
    check(std::fabs(depth(.125f,.75f)-6)<.0001f,"GL_ONE emission without alpha lost its guide");
    check(depth(.375f,.75f)==FLT_MAX,"UI after world boundary contaminated FX guide");
    check(depth(.625f,.75f)==FLT_MAX,"orthographic content contaminated FX guide");
    const auto coreA=drawEffectGuides(device,queue,true,64,true,.1f);
    const auto coreB=drawEffectGuides(device,queue,true,64,true,.9f);
    const auto coreNoGuide=drawEffectGuides(device,queue,false,64,true,.1f);
    check(coreA.color==coreNoGuide.color,"core color depends on optional guide capture");
    for (bool guides:{false,true}) for (unsigned inherited=1;inherited<=3;++inherited) {
        const auto poisoned=drawEffectGuides(device,queue,guides,64,true,.1f,false,inherited);
        const auto &reference=guides?coreA:coreNoGuide;
        check(poisoned.color==reference.color && poisoned.depth==reference.depth,
            "ship/missile trail inherited disabled/ALWAYS/GREATER depth or wrote scene depth");
    }
    std::cout<<"PASS: ship ribbons and missile lines preserve exact foreground occlusion, visible front cores, tail fade and glow pixels with inherited disabled/ALWAYS/GREATER depth and writes enabled (FG guides on/off).\n";
    auto index=[](float u,float v){return unsigned(v*64)*64+unsigned(u*64);};
    auto sameColor=[&](float u,float v){unsigned i=index(u,v)*8;
        return std::memcmp(coreA.color.data()+i,coreB.color.data()+i,8)==0;};
    check(sameColor(.125f,.25f),"dense ribbon core inherited background hull color");
    check(!sameColor(.875f,.75f),"original additive engine glow was changed into a covering core");
    check(!sameColor(.125f,.75f),"transparent tail no longer blends with background");
    check(std::fabs(coreA.depth[index(.125f,.25f)]+250000.f)<.1f,
        "covering ribbon core not encoded at actual view depth");
    check(std::fabs(coreA.depth[index(.375f,.25f)]+250000.f)<.1f,
        "95-percent coverage threshold rejected dense core");
    check(std::fabs(coreA.depth[index(.625f,.25f)]+250000.f)<.1f,
        "signed inverse MIN blending did not retain nearest core");
    check(coreA.depth[index(.875f,.25f)]==FLT_MAX,"covering core rendered through foreground hull");
    check(std::fabs(coreA.depth[index(.125f,.75f)]-4)<.0001f,
        "transparent tail incorrectly owns foreground depth");
    check(std::fabs(coreA.depth[index(.375f,.75f)]-4)<.0001f,
        "engine tag leaked into generic transparent effects");
    check(std::fabs(coreA.depth[index(.875f,.75f)]-4)<.0001f,
        "original engine glow incorrectly marked as a covering trail core");
    check(sameColor(.625f,48.5f/64),"missile line core inherited background hull color");
    check(!sameColor(.625f,51.5f/64),"missile line tail lost its transparent fade");
    check(std::fabs(coreA.depth[index(.625f,48.5f/64)]+250000.f)<.1f,
        "native missile line core missing finite foreground guide");
    check(coreA.depth[index(.875f,15.5f/64)]==FLT_MAX,"missile line drew through nearer hull");
    check(std::fabs(coreA.depth[index(.625f,51.5f/64)]-4)<.0001f,
        "missile line tail incorrectly marked as covering foreground");
    std::cout<<"PASS: native missile line core color/guide, transparent tail and foreground occlusion.\n";
    std::cout<<"PASS: engine core background-color independence, tail fade, foreground occlusion, nearest core encoding, original additive glow and scoped tag.\n";
    drawEffectGuides(device, queue, true, 64, true, .1f, false, 0, 1);
    const auto moving = drawEffectGuides(device, queue, true, 64, true, .1f, false, 0, 2);
    check(moving.color == coreA.color && moving.depth == coreA.depth,
        "engine-motion target changed original glow color/depth");
    auto glowChannel = [&](float u, float v, unsigned channel) {
        uint16_t bits = 0;
        std::memcpy(&bits, moving.glow.data() + index(u,v)*8 + channel*2, 2);
        return bits;
    };
    check((glowChannel(.875f,.75f,0) & 0x8000u) && glowChannel(.875f,.75f,2) != 0 &&
        glowChannel(.125f,.75f,2) == 0, "native motion was missing or leaked to a trail tail");
    const auto resized=drawEffectGuides(device,queue,true,32);check(resized.depth.size()==32*32,"FX resize failed");
    drawEffectGuides(device,queue,false);check(!r.effectDepth&&!hwlegacyd3d12::frameGenerationEffectDepthResource(),"FX disable did not retire optional storage");
    for(unsigned slot=0;slot<kFrameSlots;++slot)hwlegacyd3d12::releaseFrameResources(slot);
    r.effectDepthFailed=true;hwlegacyd3d12::setFrameGenerationGuidesEnabled(true);
    check(!hwlegacyd3d12::frameGenerationEffectDepthFailed(),"explicit enable did not clear FX failure latch");
    hwlegacyd3d12::setFrameGenerationGuidesEnabled(false);
    std::cout<<"PASS: frame-generation FX MRT byte-identical base color, finite depth/orientation, alpha rejection, MIN selection, occlusion, GL_ONE emission, UI/ortho exclusion, stale validity and fenced resize/disable.\n";
}
int main()try{
    hwmodern::activateAgilityRuntime();
    ComPtr<ID3D12Debug> debug;if(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))debug->EnableDebugLayer();
    hwglResetAll();Fixture f;auto source=f.source();hwglRegisterImmutableMesh(&source);
    check(gImmutableMeshes.count(source.identity)==1,"immutable registration");
    const auto compact=hwmodern::buildPersistentRaster(source,0,2,true);
    check(compact.vertices.size()==4&&compact.indices.size()==6,"binary remap shared vertices");
    const unsigned expected[]={0,1,2,0,2,3};
    for(unsigned i=0;i<6;++i)check(compact.indices[i]==expected[i],"triangle/corner order changed");
    ComPtr<IDXGIFactory6> factory;hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),"DXGI factory");
    ComPtr<IDXGIAdapter1> adapter;ComPtr<ID3D12Device> device;
    for(unsigned i=0;!device;++i){
        adapter.Reset();
        if(factory->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,IID_PPV_ARGS(&adapter))==DXGI_ERROR_NOT_FOUND)break;
        DXGI_ADAPTER_DESC1 description={};hr(adapter->GetDesc1(&description),"adapter description");
        if(description.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)continue;
        if(SUCCEEDED(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)))){
            std::wcout<<L"GPU: "<<description.Description<<L" (vendor "<<std::hex<<description.VendorId<<L", device "<<description.DeviceId<<std::dec<<L")\n";
        }
    }
    check(device!=nullptr,"D3D12 high-performance hardware device");
    const auto shaderModel = hwmodern::preferredShaderModel(device.Get());
    std::cout << "D3D12 shader target: " << (shaderModel == hwmodern::ShaderModel::SM69 ? "6.9" :
        shaderModel == hwmodern::ShaderModel::SM66 ? "6.6" : "compatibility") << '\n';
    D3D12_COMMAND_QUEUE_DESC qd={};ComPtr<ID3D12CommandQueue> queue;hr(device->CreateCommandQueue(&qd,IID_PPV_ARGS(&queue)),"queue");
    check(hwlegacyd3d12::initialize(device.Get(),32,32),"renderer initialize");
    unsigned long long firstUpload=0;
    for(unsigned smooth=0;smooth<2;++smooth)for(unsigned scenario=0;scenario<10;++scenario){
        HWLegacyShadeState shade={};shade.base[0]=.03f;shade.base[1]=.12f;shade.base[2]=.24f;shade.base[3]=scenario==2?.27f:.83f;
        shade.direction[0][0]=.25f;shade.direction[0][2]=.93f;shade.direction[1][1]=-.4f;shade.direction[1][2]=.73f;
        shade.diffuse[0][0]=.57f;shade.diffuse[0][1]=.21f;shade.diffuse[0][2]=.39f;
        shade.diffuse[1][0]=.18f;shade.diffuse[1][1]=.62f;shade.diffuse[1][2]=.31f;
        shade.parameters[0]=1;shade.parameters[1]=scenario==0?1.0f:2.0f;
        if(scenario==3){shade.dock[0]=.8f;shade.dock[1]=.2f;shade.dock[2]=.1f;shade.dock[3]=.75f;}
        if(scenario==6)shade.parameters[1]=0;
        if(scenario==7){shade.base[0]=-.1f;shade.base[1]=.99f;shade.diffuse[1][1]=2.0f;}
        if(scenario==8){shade.direction[0][2]=-.93f;shade.direction[1][2]=-.73f;}
        if(scenario==9){shade.dock[0]=.3f;shade.dock[1]=.7f;shade.dock[2]=1.0f;shade.dock[3]=1.0f;}
        unsigned long long ignored=0,uploaded=0;
        const auto oldPixels=draw(device.Get(),queue.Get(),source,f,shade,false,smooth!=0,scenario,ignored);
        const auto newPixels=draw(device.Get(),queue.Get(),source,f,shade,true,smooth!=0,scenario,uploaded);
        check(oldPixels==newPixels,"GPU rendered pixels differ from actual unchanged classic CPU shading");
        check(std::any_of(newPixels.begin(),newPixels.end(),[](unsigned char x){return x!=0;}),"test rendered nothing");
        if(scenario==0){check(uploaded>0,"first GPU geometry was not uploaded");firstUpload+=uploaded;}
        else check(uploaded==0,"repeat frame uploaded immutable vertex/index geometry");
    }
    {
        HWLegacyShadeState textShade={};unsigned long long uploaded=0;
        const auto clean=draw(device.Get(),queue.Get(),source,f,textShade,false,false,10,uploaded);
        check(std::any_of(clean.begin(),clean.end(),[](unsigned char x){return x!=0;}),"GDI text test drew nothing");
        const auto idleHull=draw(device.Get(),queue.Get(),source,f,textShade,false,false,11,uploaded);
        check(clean==idleHull,"sensor text inherited the last visible wreck's idle hull texture");
        const auto fadingHull=draw(device.Get(),queue.Get(),source,f,textShade,false,false,12,uploaded);
        check(clean==fadingHull,"sensor text inherited a fading engine material");
        check(g.draw.engineBlend<0,"text left ship engine blending active");
        hwModernTextReset();
        std::cout<<"PASS: actual Windows text rasterization and D3D12 pixels independent of inherited idle/fading hull material.\n";
    }
    check(r.pipelines.size() > 1 && r.legacyShaderCompilations ==
        (shaderModel == hwmodern::ShaderModel::Compatibility ? 2u : 0u),
        "raster pipelines did not use the selected shader path");
    const auto warmCharge=gPersistentGeometryCharge;
    check(gPersistentGeometryStagingCharge==0,"completed old staging was not retired with its slot");
    // Force the existing exact UPLOAD-heap fallback without exhausting memory
    // or requesting an invalid GPU allocation. Resource leases keep old MA
    // allocations alive while this wrapper is temporarily unavailable.
    Fixture fallbackFixture;auto fallbackSource=fallbackFixture.source();hwglRegisterImmutableMesh(&fallbackSource);
    r.geometryAllocator.reset();
    HWLegacyShadeState fallbackShade={};fallbackShade.parameters[0]=1;
    fallbackShade.base[0]=fallbackShade.base[1]=fallbackShade.base[2]=fallbackShade.base[3]=1;
    unsigned long long ignored=0,fallbackUpload=0;
    const auto fallbackCpu=draw(device.Get(),queue.Get(),fallbackSource,fallbackFixture,fallbackShade,false,true,0,ignored);
    const auto fallbackGpu=draw(device.Get(),queue.Get(),fallbackSource,fallbackFixture,fallbackShade,true,true,0,fallbackUpload);
    check(fallbackCpu==fallbackGpu && fallbackUpload>0,"persistent upload-heap fallback pixels changed");
    const auto &fallbackEntry=gImmutableMeshes.at(fallbackSource.identity).runs.front().geometry[1];
    D3D12_HEAP_PROPERTIES fallbackHeap={};D3D12_HEAP_FLAGS fallbackFlags={};
    hr(fallbackEntry->vertices->GetHeapProperties(&fallbackHeap,&fallbackFlags),"fallback heap query");
    check(fallbackHeap.Type==D3D12_HEAP_TYPE_UPLOAD && gPersistentGeometryStagingCharge==0,
        "upload fallback was double charged as separate staging");
    hwglForgetImmutableMesh(fallbackSource.identity);
    hr(r.geometryAllocator.initialize(device.Get()),"restore allocator after fallback test");
    draw(device.Get(),queue.Get(),source,f,fallbackShade,true,true,0,ignored);
    check(gPersistentGeometryCharge==warmCharge,"fallback generation retained released charges");
    auto oldEntry=gImmutableMeshes.at(source.identity).runs.front().geometry[1];
    const auto evictionsBefore=gPersistentGeometryEvictions;
    check(reserveImmutableGeometry(kPersistentGeometryBudget-oldEntry->charge),"safe inactive cache eviction failed");
    check(gPersistentGeometryCharge==oldEntry->charge && gPersistentGeometryEvictions>evictionsBefore,
        "cache did not release only inactive resource charges");
    check(!reserveImmutableGeometry(kPersistentGeometryBudget),"cache evicted GPU/command-pinned geometry");
    check(hwlegacyd3d12::cacheStats().cacheChargeBytes==gPersistentGeometryCharge,
        "diagnostic getter does not report live charge");
    // Unregister/reuse the same address: new source generation must rebuild.
    hwglForgetImmutableMesh(source.identity);f.v[0].xyz[0]=-.4f;hwglRegisterImmutableMesh(&source);
    const auto &freshRun = gImmutableMeshes.at(source.identity).runs.front();
    check(!freshRun.geometry[0] && !freshRun.geometry[1], "pointer reuse retained old geometry");
    check(oldEntry->vertices&&oldEntry->data.vertices.empty(),"GPU lifetime lost or duplicate CPU vertices retained");
    auto invalidSource=source;invalidSource.vertices=nullptr;
    hwglRegisterImmutableMesh(&invalidSource);
    check(gImmutableMeshes.count(source.identity)==0,"invalid re-registration retained old generation");
    HWLegacyShadeState shade={};shade.parameters[0]=1;check(hwglDrawImmutableMesh(source.identity,0,3,&shade)==0,"mutable/unregistered fallback");
    hwglResetAll();
    hwlegacyd3d12::releaseFrameResources(0); // draw() completed its real fence.
    check(gPersistentGeometryCharge==oldEntry->charge,"mutation/reset prematurely released live geometry ownership");
    oldEntry.reset();
    check(gPersistentGeometryCharge==0 && gPersistentGeometryStagingCharge==0,"geometry charge leaked or underflowed after all owners retired");
    checkEffectGuides(device.Get(),queue.Get());
    {
        const auto beam = draw(device.Get(), queue.Get(), source, f, HWLegacyShadeState{},
                               false, false, 28, ignored);
        auto pixel = [&](unsigned x) {
            std::array<uint16_t, 4> result;
            std::memcpy(result.data(), beam.data() + (16 * 32 + x) * 8, 8);
            return result;
        };
        const auto additive = pixel(5);
        const auto red = pixel(15);
        const auto transparent = pixel(26);
        check(additive[0] > 0x3c00 && additive[1] > 0x3c00 && additive[2] > 0x3c00,
              "additive reference did not exceed display white");
        check(red[0] > 0x3800 && red[0] < 0x3c00 && red[1] == 0 &&
              red[2] > 0 && red[2] < 0x3000, "overlapping red ribbons clipped or lost soft alpha");
        check(transparent[0] == 0 && transparent[1] == 0 && transparent[2] == 0x3000,
              "a zero-alpha ribbon texel changed the background");
        std::cout << "PASS: overlapping red beam ribbons retain color and transparent edges in D3D12 readback.\n";
    }
    hwglRegisterImmutableMesh(&source);
    HWLegacyShadeState shipShade = {};
    shipShade.parameters[0] = 1;
    shipShade.base[0] = .55f;
    shipShade.base[1] = .2f;
    shipShade.base[2] = .1f;
    shipShade.base[3] = 1;
    const bool indirectAvailable = gpuShipIndirectEnabled() && shaderModel != hwmodern::ShaderModel::Compatibility;
    const char *fastHullSetting = std::getenv("HW_FAST_SHIP_HULL_RECORDING");
    const bool testFastHull = !fastHullSetting || std::strcmp(fastHullSetting, "0") != 0;
    for (unsigned scene = 20; scene <= 25; ++scene)
    {
        const auto individual = draw(device.Get(), queue.Get(), source, f, shipShade, true, true,
            scene, ignored);
        const auto instanced = draw(device.Get(), queue.Get(), source, f, shipShade, true, true,
            scene, ignored, true);
        check(individual == instanced, "fleet instancing changed raster pixels or snapshots");
        check(std::any_of(instanced.begin(), instanced.end(),
            [](unsigned char value) { return value != 0; }), "fleet comparison rendered nothing");
        const auto stats = hwlegacyd3d12::lastShipRasterBatches;
        const unsigned expected = scene == 25 ? 160 : scene == 20 || scene == 24 ? 2 : 0;
        check(stats.draws == (expected > 0 ? 1u : 0u) && stats.instances == expected,
            "fleet draw counts did not honor materials, overlap and snapshots");
        if (scene == 25)
            check(stats.indirectCalls == (indirectAvailable ? 1u : 0u), "fleet did not select the GPU indirect path or expected fallback");
        if (testFastHull)
        {
            const auto fast = draw(device.Get(), queue.Get(), source, f, shipShade, true, true,
                scene, ignored, true, true);
            check(instanced == fast, "direct hull recording changed pixels or snapshots");
            const auto fastStats = hwlegacyd3d12::lastShipRasterBatches;
            check(fastStats.draws == stats.draws && fastStats.instances == stats.instances &&
                  fastStats.indirectCalls == stats.indirectCalls,
                "direct hull recording changed fleet batching");
        }
    }
    std::cout << "PASS: 160 repeated opaque hull draws became one indexed instanced draw; exact pixel parity for distinct colors, FX overlap, material changes and snapshots.\n";
    if (testFastHull)
    {
        Fixture materialFixture;
        materialFixture.p[1].material = 1;
        // Overlap the material runs so their order affects the faded pixels.
        materialFixture.p[1].indices[1] = 1;
        materialFixture.p[1].indices[2] = 2;
        const auto materialSource = materialFixture.source();
        const auto legacy = draw(device.Get(), queue.Get(), materialSource, materialFixture,
            shipShade, true, true, 26, ignored, true);
        const auto fast = draw(device.Get(), queue.Get(), materialSource, materialFixture,
            shipShade, true, true, 26, ignored, true, true);
        check(legacy == fast && std::any_of(fast.begin(), fast.end(), [](unsigned char v) { return v != 0; }),
            "direct hull recording changed textured, clipped, or faded runs");
        check(ignored == 0, "direct hull recording uploaded the same material run twice");

        // Warm the command arenas before measuring. Alternate order to avoid
        // attributing slot retirement or clock ramp-up to either recorder.
        draw(device.Get(), queue.Get(), materialSource, materialFixture,
            shipShade, true, true, 27, ignored, true);
        draw(device.Get(), queue.Get(), materialSource, materialFixture,
            shipShade, true, true, 27, ignored, true, true);
        std::array<double, 7> legacyMs = {}, fastMs = {};
        for (size_t pair = 0; pair < legacyMs.size(); ++pair)
        {
            for (unsigned position = 0; position < 2; ++position)
            {
                const bool measureFast = ((pair + position) % 2) != 0;
                auto &milliseconds = measureFast ? fastMs[pair] : legacyMs[pair];
                draw(device.Get(), queue.Get(), materialSource, materialFixture,
                    shipShade, true, true, 27, ignored, true, measureFast, &milliseconds);
            }
        }
        std::sort(legacyMs.begin(), legacyMs.end());
        std::sort(fastMs.begin(), fastMs.end());
        std::cout << "PASS: direct hull recording preserves 160-hull batching and exact pixels "
            "for texture order, fading, clip planes, distinct colors, FX and snapshots.\n";
        std::cout << "Warm 160-hull recording median (two runs each, CPU only), legacy="
            << legacyMs[legacyMs.size() / 2] << " ms, direct="
            << fastMs[fastMs.size() / 2] << " ms.\n";
        hwglForgetImmutableMesh(materialSource.identity);
    }
    testReducedHullMesh();
    if (indirectAvailable) testShipIndirectStream(device.Get(), queue.Get());
    ComPtr<ID3D12InfoQueue> info;
    if(SUCCEEDED(device.As(&info)))for(UINT64 index=0;index<info->GetNumStoredMessages();++index){
        SIZE_T bytes=0;info->GetMessage(index,nullptr,&bytes);std::vector<unsigned char> storage(bytes);
        auto *message=reinterpret_cast<D3D12_MESSAGE*>(storage.data());info->GetMessage(index,message,&bytes);
        if(message->Severity==D3D12_MESSAGE_SEVERITY_ERROR||message->Severity==D3D12_MESSAGE_SEVERITY_CORRUPTION){std::cerr<<message->pDescription<<'\n';check(false,"D3D12 debug validation error");}
    }
    hwlegacyd3d12::shutdown();
    std::cout<<"PASS actual D3D12 offscreen production shader parity: 20 cases (smooth/flat, zero/one/two lights, dock tint, upper clamp, negative color/light, alpha, actual two-texture engine blend, UV, clip); first geometry upload="<<firstUpload<<" bytes, repeated uploads=0; pointer invalidation, fence ownership and CPU-copy retirement checked.\n";
    std::cout<<"PASS: real MA/committed allocation accounting, fenced staging retirement, upload-heap fallback pixel parity, pinned eviction/reset lifetime and shader pair compiled once across multiple PSOs; warm charge="<<warmCharge<<" bytes.\n";
    return 0;
}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}

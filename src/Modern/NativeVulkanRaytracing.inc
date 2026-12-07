// Native VK_KHR_acceleration_structure / VK_KHR_ray_tracing_pipeline backend.
// Included inside the Vulkan device owner's namespace, after allocation helpers.

const hwmodern::RaySceneSnapshot *rayScene=nullptr;
ReadRayMaterial readRayMaterial=nullptr;
bool rayOutputValid=false;
bool testRayReadback=false;
unsigned testRayReadbackImage=0;
Buffer rayTestReadback;
VkDescriptorSetLayout rayDescriptorLayout{};
VkPipelineLayout rayPipelineLayout{};
VkPipeline rayPipeline{};
VkPhysicalDeviceRayTracingPipelinePropertiesKHR rayProperties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR};
VkPhysicalDeviceAccelerationStructurePropertiesKHR accelerationProperties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
Buffer rayShaderTable;
VkStridedDeviceAddressRegionKHR raygenRegion{},missRegion{},hitRegion{},callableRegion{};
std::array<ImagePtr,12> rayImages;
Buffer surfaceHistory[2];
unsigned rayWidth=0,rayHeight=0,rayHistoryIndex=0;
bool rayImagesInitialized=false;

VkDeviceAddress address(const Buffer &buffer) {
    VkBufferDeviceAddressInfo info{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};info.buffer=buffer.handle;
    return vkGetBufferDeviceAddress(device,&info);
}
struct Acceleration {
    VkAccelerationStructureKHR handle{};
    VkDeviceSize handleCapacity=0;
    Buffer storage,scratch;
    ~Acceleration(){reset();}
    void reset(){if(handle&&device)vkDestroyAccelerationStructureKHR(device,handle,nullptr);handle={};handleCapacity=0;storage.reset();scratch.reset();}
    VkDeviceAddress address()const {VkAccelerationStructureDeviceAddressInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};info.accelerationStructure=handle;return vkGetAccelerationStructureDeviceAddressKHR(device,&info);}
    void allocate(VkAccelerationStructureTypeKHR type,const VkAccelerationStructureBuildSizesInfoKHR &sizes) {
        if(handle&&handleCapacity>=sizes.accelerationStructureSize&&scratch.capacity>=sizes.buildScratchSize+accelerationProperties.minAccelerationStructureScratchOffsetAlignment)return;
        reset();storage.reserve(sizes.accelerationStructureSize,VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);
        scratch.reserve(sizes.buildScratchSize+accelerationProperties.minAccelerationStructureScratchOffsetAlignment,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);
        VkAccelerationStructureCreateInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};info.buffer=storage.handle;info.size=sizes.accelerationStructureSize;info.type=type;
        check(vkCreateAccelerationStructureKHR(device,&info,nullptr,&handle),"allocate acceleration structure");handleCapacity=info.size;
    }
    VkDeviceAddress scratchAddress()const {auto alignment=VkDeviceAddress(accelerationProperties.minAccelerationStructureScratchOffsetAlignment);return (::hwvulkan::address(scratch)+alignment-1)&~(alignment-1);}
};
struct RayMesh {
    Buffer vertices,indices;
    Acceleration blas;
    unsigned vertexOffset=0,indexOffset=0,vertexCount=0,indexCount=0;
    bool built=false;
};
std::unordered_map<const void*,std::unique_ptr<RayMesh>> rayMeshes;
struct SurfaceRange{unsigned offset=0,count=0;};
std::unordered_map<const void*,SurfaceRange> raySurfaceRanges;
std::vector<float> rayPositions;
std::vector<unsigned> rayIndices;
std::vector<unsigned char> raySurfaces;
Buffer rayVertices,rayTriangles,raySurfaceBuffer;
std::unordered_map<unsigned,ImagePtr> rayMaterials;
unsigned long long rayCacheGeneration=~0ull;
struct RayFlight {
    Acceleration tlas;
    Buffer instances,offsets,motion,lights,constants;
    std::vector<VkAccelerationStructureInstanceKHR> descriptions;
    VkDescriptorSet descriptors{};
};
RayFlight rayFlights[3];

void destroyRayOutput() {
    for(auto &image:rayImages)image.reset();for(auto &history:surfaceHistory)history.reset();
    rayWidth=rayHeight=0;rayImagesInitialized=false;rayOutputValid=false;rayHistoryIndex=0;
}
void shutdownRays() {
    destroyRayOutput();rayTestReadback.reset();rayMeshes.clear();raySurfaceRanges.clear();rayPositions.clear();rayIndices.clear();raySurfaces.clear();rayMaterials.clear();
    rayVertices.reset();rayTriangles.reset();raySurfaceBuffer.reset();rayShaderTable.reset();
    for(auto &flight:rayFlights){flight.tlas.reset();flight.instances.reset();flight.offsets.reset();flight.motion.reset();flight.lights.reset();flight.constants.reset();flight.descriptions.clear();flight.descriptors={};}
    if(rayPipeline)vkDestroyPipeline(device,rayPipeline,nullptr);rayPipeline={};if(rayPipelineLayout)vkDestroyPipelineLayout(device,rayPipelineLayout,nullptr);rayPipelineLayout={};if(rayDescriptorLayout)vkDestroyDescriptorSetLayout(device,rayDescriptorLayout,nullptr);rayDescriptorLayout={};
    rayScene=nullptr;readRayMaterial=nullptr;
}
void initializeRayPipeline() {
    if(rayPipeline)return;
    VkPhysicalDeviceProperties2 query{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};query.pNext=&rayProperties;rayProperties.pNext=&accelerationProperties;vkGetPhysicalDeviceProperties2(physical,&query);
    std::vector<VkDescriptorSetLayoutBinding> bindings;
    const VkShaderStageFlags stages=VK_SHADER_STAGE_RAYGEN_BIT_KHR|VK_SHADER_STAGE_MISS_BIT_KHR|VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR|VK_SHADER_STAGE_ANY_HIT_BIT_KHR;
    auto binding=[&](unsigned index,VkDescriptorType type,unsigned count=1){bindings.push_back({index,type,count,stages,nullptr});};
    binding(0,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);binding(16,VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR);
    for(unsigned i:{17u,18u,19u,37u,38u,39u,40u})binding(i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
    binding(20,VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE);binding(21,VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,32768);
    for(unsigned i:{64u,65u,66u,67u,68u,69u,70u,71u,75u})binding(i,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
    binding(72,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);binding(73,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);binding(96,VK_DESCRIPTOR_TYPE_SAMPLER);
    std::vector<VkDescriptorBindingFlags> flags(bindings.size());for(unsigned i=0;i<bindings.size();++i)if(bindings[i].binding==21)flags[i]=VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
    VkDescriptorSetLayoutBindingFlagsCreateInfo indexing{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};indexing.bindingCount=unsigned(flags.size());indexing.pBindingFlags=flags.data();
    VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};info.pNext=&indexing;info.bindingCount=unsigned(bindings.size());info.pBindings=bindings.data();
    check(vkCreateDescriptorSetLayout(device,&info,nullptr,&rayDescriptorLayout),"ray descriptor layout");
    VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};layout.setLayoutCount=1;layout.pSetLayouts=&rayDescriptorLayout;check(vkCreatePipelineLayout(device,&layout,nullptr,&rayPipelineLayout),"ray pipeline layout");
    const unsigned char*codes[]={shaders::RayGeneration,shaders::PrimaryMiss,shaders::ShadowMiss,shaders::PrimaryClosestHit,shaders::ShadowClosestHit,shaders::SurfaceAnyHit};
    const size_t sizes[]={sizeof(shaders::RayGeneration),sizeof(shaders::PrimaryMiss),sizeof(shaders::ShadowMiss),sizeof(shaders::PrimaryClosestHit),sizeof(shaders::ShadowClosestHit),sizeof(shaders::SurfaceAnyHit)};
    const char*names[]={"RayGeneration","PrimaryMiss","ShadowMiss","PrimaryClosestHit","ShadowClosestHit","SurfaceAnyHit"};
    VkShaderStageFlagBits stageTypes[]={VK_SHADER_STAGE_RAYGEN_BIT_KHR,VK_SHADER_STAGE_MISS_BIT_KHR,VK_SHADER_STAGE_MISS_BIT_KHR,VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR,VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR,VK_SHADER_STAGE_ANY_HIT_BIT_KHR};
    std::array<VkPipelineShaderStageCreateInfo,6> stagesInfo{};std::array<VkShaderModule,6> modules{};
    for(unsigned i=0;i<6;++i){modules[i]=shader(codes[i],sizes[i]);auto &stage=stagesInfo[i];stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;stage.stage=stageTypes[i];stage.module=modules[i];stage.pName=names[i];}
    std::array<VkRayTracingShaderGroupCreateInfoKHR,5> groups{};
    for(unsigned i=0;i<5;++i){auto &group=groups[i];group.sType=VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR;group.generalShader=group.closestHitShader=group.anyHitShader=group.intersectionShader=VK_SHADER_UNUSED_KHR;group.type=i<3?VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR:VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR;if(i<3)group.generalShader=i;else{group.closestHitShader=i;group.anyHitShader=5;}}
    VkRayTracingPipelineCreateInfoKHR pipeline{VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR};pipeline.stageCount=6;pipeline.pStages=stagesInfo.data();pipeline.groupCount=5;pipeline.pGroups=groups.data();pipeline.maxPipelineRayRecursionDepth=std::min(9u,rayProperties.maxRayRecursionDepth);pipeline.layout=rayPipelineLayout;
    auto result=vkCreateRayTracingPipelinesKHR(device,VK_NULL_HANDLE,VK_NULL_HANDLE,1,&pipeline,nullptr,&rayPipeline);for(auto module:modules)vkDestroyShaderModule(device,module,nullptr);check(result,"create native ray pipeline");
    const unsigned handleSize=rayProperties.shaderGroupHandleSize,alignment=rayProperties.shaderGroupBaseAlignment,stride=(handleSize+rayProperties.shaderGroupHandleAlignment-1)&~(rayProperties.shaderGroupHandleAlignment-1);
    const unsigned raygenSize=alignment,missSize=(2*stride+alignment-1)&~(alignment-1),hitSize=missSize;
    std::vector<unsigned char> handles(5*handleSize);check(vkGetRayTracingShaderGroupHandlesKHR(device,rayPipeline,0,5,handles.size(),handles.data()),"ray shader handles");
    rayShaderTable.reserve(raygenSize+missSize+hitSize+alignment,VK_BUFFER_USAGE_SHADER_BINDING_TABLE_BIT_KHR|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);
    auto base=(address(rayShaderTable)+alignment-1)&~VkDeviceAddress(alignment-1);auto offset=size_t(base-address(rayShaderTable));auto bytes=static_cast<unsigned char*>(rayShaderTable.mapped)+offset;
    memset(bytes,0,raygenSize+missSize+hitSize);memcpy(bytes,handles.data(),handleSize);
    for(unsigned i=0;i<2;++i){memcpy(bytes+raygenSize+i*stride,handles.data()+(1+i)*handleSize,handleSize);memcpy(bytes+raygenSize+missSize+i*stride,handles.data()+(3+i)*handleSize,handleSize);}
    raygenRegion={base,raygenSize,raygenSize};missRegion={base+raygenSize,stride,2*stride};hitRegion={base+raygenSize+missSize,stride,2*stride};callableRegion={};
}

ImagePtr uploadRayMaterial(const hwmodern::RayMaterialImage &source) {
    auto result=createImage(source.width,source.height,source.levels,VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_IMAGE_ASPECT_COLOR_BIT,4);
    Buffer staging;size_t total=0;std::vector<VkBufferImageCopy> regions;
    for(const auto &mip:source.mips){total=(total+15)&~size_t(15);VkBufferImageCopy copy{};copy.bufferOffset=total;copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,mip.level,mip.layer,1};copy.imageExtent={mip.width,mip.height,1};regions.push_back(copy);total+=mip.bytes.size();}
    staging.reserve(total,VK_BUFFER_USAGE_TRANSFER_SRC_BIT);for(size_t i=0;i<source.mips.size();++i)memcpy(static_cast<char*>(staging.mapped)+regions[i].bufferOffset,source.mips[i].bytes.data(),source.mips[i].bytes.size());
    VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};allocate.commandPool=uploadPool;allocate.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;allocate.commandBufferCount=1;VkCommandBuffer commands{};check(vkAllocateCommandBuffers(device,&allocate,&commands),"material upload commands");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;check(vkBeginCommandBuffer(commands,&begin),"begin material upload");
    barrier(commands,result->handle,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,VK_ACCESS_TRANSFER_WRITE_BIT,source.levels,4);
    vkCmdCopyBufferToImage(commands,staging.handle,result->handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,unsigned(regions.size()),regions.data());
    barrier(commands,result->handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT,source.levels,4);
    check(vkEndCommandBuffer(commands),"end material upload");VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&commands;check(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE),"submit material upload");check(vkQueueWaitIdle(queue),"retire material upload");vkFreeCommandBuffers(device,uploadPool,1,&commands);return result;
}
ImagePtr sharedMaterialImage(const hwmodern::RayMaterialImage &source) {
    if(source.materialIndex!=~0u)if(auto cached=findSharedMaterialImage(source.materialIndex))return cached;
    auto image=uploadRayMaterial(source);if(source.materialIndex!=~0u)sharedMaterialImages[source.materialIndex]=image;return image;
}
void prepareRays() {
    rayOutputValid=false;
    if(!raySupported||!rayScene||rayScene->instances.empty())return;
    initializeRayPipeline();
    // CPU cache addresses can be reused after renderer/mission teardown. Never
    // interpret a new CPU record as an old BLAS or material. Compact tables when
    // missions leave substantially more cached meshes than the live scene uses.
    std::unordered_set<const void*> liveMeshes,liveVariants;
    for(const auto &instance:rayScene->instances){liveMeshes.insert(instance.identity);liveVariants.insert(instance.variantIdentity);}
    const bool generationChanged=rayCacheGeneration!=rayScene->cacheGeneration;
    if(generationChanged||rayMeshes.size()>std::max<size_t>(64,liveMeshes.size()*2)||raySurfaceRanges.size()>std::max<size_t>(128,liveVariants.size()*2)){
        check(vkDeviceWaitIdle(device),"retire native ray scene cache");rayMeshes.clear();raySurfaceRanges.clear();rayPositions.clear();rayIndices.clear();raySurfaces.clear();
        if(generationChanged)rayMaterials.clear();
        rayCacheGeneration=rayScene->cacheGeneration;
    }
    if(rayMaterials.size()>std::max<size_t>(64,rayScene->materialIndices.size()*2)){
        check(vkDeviceWaitIdle(device),"trim native ray material residency");
        std::unordered_set<unsigned> live(rayScene->materialIndices.begin(),rayScene->materialIndices.end());
        for(auto it=rayMaterials.begin();it!=rayMaterials.end();)if(!live.count(it->first))it=rayMaterials.erase(it);else ++it;
    }
    if(rayWidth!=reconstructionWidth||rayHeight!=reconstructionHeight){check(vkDeviceWaitIdle(device),"resize native ray outputs");destroyRayOutput();rayWidth=reconstructionWidth;rayHeight=reconstructionHeight;
        for(unsigned i:{0u,1u,2u,3u,4u,5u,6u,7u,11u}){VkFormat fmt=i==2?VK_FORMAT_R32_SFLOAT:i==3?VK_FORMAT_R16G16_SFLOAT:(i==1||i==4)?VK_FORMAT_R32G32B32A32_SFLOAT:VK_FORMAT_R16G16B16A16_SFLOAT;rayImages[i]=createImage(rayWidth,rayHeight,1,fmt,VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT,VK_IMAGE_ASPECT_COLOR_BIT);}
        for(auto &history:surfaceHistory)history.reserve(size_t(rayWidth)*rayHeight*16,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    }
    for(auto index:rayScene->materialIndices){if(index>=32768)throw std::runtime_error("Native ray material descriptor limit exceeded");if(rayMaterials.count(index))continue;if(auto shared=findSharedMaterialImage(index)){rayMaterials[index]=shared;continue;}hwmodern::RayMaterialImage image;if(!readRayMaterial||!readRayMaterial(index,image))throw std::runtime_error("Native ray material preparation failed");image.materialIndex=index;rayMaterials[index]=sharedMaterialImage(image);}
    bool changed=false;
    for(const auto &instance:rayScene->instances){if(!rayMeshes.count(instance.identity)){
        check(vkDeviceWaitIdle(device),"retire ray geometry cache");auto mesh=std::make_unique<RayMesh>();mesh->vertexCount=instance.vertexCount;mesh->indexCount=instance.indexCount;mesh->vertexOffset=unsigned(rayPositions.size()/3);mesh->indexOffset=unsigned(rayIndices.size()/3);
        mesh->vertices.reserve(size_t(instance.vertexCount)*12,VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);memcpy(mesh->vertices.mapped,instance.positions,size_t(instance.vertexCount)*12);
        mesh->indices.reserve(size_t(instance.indexCount)*4,VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);memcpy(mesh->indices.mapped,instance.indices,size_t(instance.indexCount)*4);
        rayPositions.insert(rayPositions.end(),instance.positions,instance.positions+size_t(instance.vertexCount)*3);rayIndices.insert(rayIndices.end(),instance.indices,instance.indices+instance.indexCount);rayMeshes[instance.identity]=std::move(mesh);changed=true;
    }
        auto &range=raySurfaceRanges[instance.variantIdentity];const size_t bytes=size_t(instance.surfaceCount)*88;
        if(!range.count){check(vkDeviceWaitIdle(device),"retire ray surface cache");range.offset=unsigned(raySurfaces.size()/88);range.count=instance.surfaceCount;auto source=static_cast<const unsigned char*>(instance.surfaces);raySurfaces.insert(raySurfaces.end(),source,source+bytes);changed=true;}
        else if(range.count!=instance.surfaceCount)throw std::runtime_error("Native ray surface identity changed size");
        else if(memcmp(raySurfaces.data()+size_t(range.offset)*88,instance.surfaces,bytes)){check(vkDeviceWaitIdle(device),"update late ray materials");memcpy(raySurfaces.data()+size_t(range.offset)*88,instance.surfaces,bytes);changed=true;}
    }
    if(changed){check(vkDeviceWaitIdle(device),"grow ray geometry tables");rayVertices.reserve(rayPositions.size()*4,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);memcpy(rayVertices.mapped,rayPositions.data(),rayPositions.size()*4);rayTriangles.reserve(rayIndices.size()*4,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);memcpy(rayTriangles.mapped,rayIndices.data(),rayIndices.size()*4);raySurfaceBuffer.reserve(raySurfaces.size(),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);memcpy(raySurfaceBuffer.mapped,raySurfaces.data(),raySurfaces.size());}
    auto &flight=rayFlights[frameIndex];const size_t count=rayScene->instances.size();flight.descriptions.resize(count);
    flight.instances.reserve(count*sizeof(VkAccelerationStructureInstanceKHR),VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);flight.offsets.reserve(count*16,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);flight.motion.reserve(count*76,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);flight.lights.reserve(std::max<size_t>(1,rayScene->lights.size())*sizeof(hwmodern::ResolvedSceneLight),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);flight.constants.reserve(224,VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    memcpy(flight.constants.mapped,rayScene->constants.data(),224);if(!rayScene->lights.empty())memcpy(flight.lights.mapped,rayScene->lights.data(),rayScene->lights.size()*sizeof(hwmodern::ResolvedSceneLight));
    for(size_t i=0;i<count;++i){const auto &instance=rayScene->instances[i];const auto &mesh=*rayMeshes.at(instance.identity);const auto range=raySurfaceRanges.at(instance.variantIdentity);const unsigned offsets[]={mesh.vertexOffset,mesh.indexOffset,range.offset,0};memcpy(static_cast<char*>(flight.offsets.mapped)+i*16,offsets,16);memcpy(static_cast<char*>(flight.motion.mapped)+i*76,instance.motion.data(),76);}
    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};allocate.descriptorPool=frames[frameIndex].descriptors;allocate.descriptorSetCount=1;allocate.pSetLayouts=&rayDescriptorLayout;check(vkAllocateDescriptorSets(device,&allocate,&flight.descriptors),"allocate ray descriptors");
}
void buildBarrier(VkCommandBuffer commands,VkPipelineStageFlags destination,VkAccessFlags access) {
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};barrier.srcAccessMask=VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;barrier.dstAccessMask=access;
    vkCmdPipelineBarrier(commands,VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,destination,0,1,&barrier,0,nullptr,0,nullptr);
}
void recordRays(VkCommandBuffer commands) {
    if(!raySupported||!rayScene||rayScene->instances.empty())return;
    auto &flight=rayFlights[frameIndex];
    for(const auto &instance:rayScene->instances){auto &mesh=*rayMeshes.at(instance.identity);if(mesh.built)continue;
        VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};geometry.geometryType=VK_GEOMETRY_TYPE_TRIANGLES_KHR;
        auto &triangles=geometry.geometry.triangles;triangles.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;triangles.vertexFormat=VK_FORMAT_R32G32B32_SFLOAT;triangles.vertexData.deviceAddress=address(mesh.vertices);triangles.vertexStride=12;triangles.maxVertex=mesh.vertexCount-1;triangles.indexType=VK_INDEX_TYPE_UINT32;triangles.indexData.deviceAddress=address(mesh.indices);
        VkAccelerationStructureBuildGeometryInfoKHR build{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};build.type=VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;build.flags=VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;build.mode=VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;build.geometryCount=1;build.pGeometries=&geometry;
        unsigned count=mesh.indexCount/3;VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};vkGetAccelerationStructureBuildSizesKHR(device,VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,&build,&count,&sizes);mesh.blas.allocate(build.type,sizes);build.dstAccelerationStructure=mesh.blas.handle;build.scratchData.deviceAddress=mesh.blas.scratchAddress();VkAccelerationStructureBuildRangeInfoKHR range{count,0,0,0};const auto*pointer=&range;vkCmdBuildAccelerationStructuresKHR(commands,1,&build,&pointer);mesh.built=true;
    }
    buildBarrier(commands,VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR);
    for(size_t i=0;i<rayScene->instances.size();++i){const auto &instance=rayScene->instances[i];auto &description=flight.descriptions[i];description={};memcpy(description.transform.matrix,instance.transform,48);description.instanceCustomIndex=unsigned(i);description.mask=instance.mask;description.flags=VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;description.accelerationStructureReference=rayMeshes.at(instance.identity)->blas.address();}
    memcpy(flight.instances.mapped,flight.descriptions.data(),flight.descriptions.size()*sizeof(flight.descriptions[0]));
    VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};geometry.geometryType=VK_GEOMETRY_TYPE_INSTANCES_KHR;geometry.geometry.instances.sType=VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;geometry.geometry.instances.data.deviceAddress=address(flight.instances);
    VkAccelerationStructureBuildGeometryInfoKHR build{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};build.type=VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;build.flags=VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;build.mode=VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;build.geometryCount=1;build.pGeometries=&geometry;
    const unsigned count=unsigned(flight.descriptions.size());VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};vkGetAccelerationStructureBuildSizesKHR(device,VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,&build,&count,&sizes);flight.tlas.allocate(build.type,sizes);build.dstAccelerationStructure=flight.tlas.handle;build.scratchData.deviceAddress=flight.tlas.scratchAddress();VkAccelerationStructureBuildRangeInfoKHR range{count,0,0,0};const auto*rangePointer=&range;vkCmdBuildAccelerationStructuresKHR(commands,1,&build,&rangePointer);
    buildBarrier(commands,VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR);
    for(auto &image:rayImages)if(image){barrier(commands,image->handle,rayImagesInitialized?VK_IMAGE_LAYOUT_GENERAL:VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,rayImagesInitialized?VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT:0,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);if(!rayImagesInitialized){VkClearColorValue clear{};VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};vkCmdClearColorImage(commands,image->handle,VK_IMAGE_LAYOUT_GENERAL,&clear,1,&all);}}
    if(!rayImagesInitialized){for(auto &history:surfaceHistory)memset(history.mapped,0,size_t(rayWidth)*rayHeight*16);VkMemoryBarrier clear{VK_STRUCTURE_TYPE_MEMORY_BARRIER};clear.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;clear.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;vkCmdPipelineBarrier(commands,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,0,1,&clear,0,nullptr,0,nullptr);}
    std::vector<VkWriteDescriptorSet> writes;std::vector<VkDescriptorBufferInfo> buffers;std::vector<VkDescriptorImageInfo> images;buffers.reserve(12);images.reserve(12+rayScene->materialIndices.size());writes.reserve(30+rayScene->materialIndices.size());
    auto buffer=[&](unsigned binding,const Buffer&source,VkDescriptorType type){buffers.push_back({source.handle,0,VK_WHOLE_SIZE});VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=flight.descriptors;w.dstBinding=binding;w.descriptorCount=1;w.descriptorType=type;w.pBufferInfo=&buffers.back();writes.push_back(w);};
    buffer(0,flight.constants,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);buffer(17,flight.lights,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);buffer(18,flight.offsets,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);buffer(19,flight.motion,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);buffer(37,rayVertices,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);buffer(38,rayTriangles,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);buffer(39,raySurfaceBuffer,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);buffer(40,flight.offsets,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);buffer(72,surfaceHistory[rayHistoryIndex],VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);buffer(73,surfaceHistory[1-rayHistoryIndex],VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
    auto image=[&](unsigned binding,VkImageView view,VkImageLayout layout,VkDescriptorType type,unsigned element=0){images.push_back({VK_NULL_HANDLE,view,layout});VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=flight.descriptors;w.dstBinding=binding;w.dstArrayElement=element;w.descriptorCount=1;w.descriptorType=type;w.pImageInfo=&images.back();writes.push_back(w);};
    image(20,reflectionSky?texture(reflectionSky)->view:white->view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE);
    for(auto index:rayScene->materialIndices)image(21,rayMaterials.at(index)->view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,index);
    for(unsigned i:{0u,1u,2u,3u,4u,5u,6u,7u,11u})image(64+i,rayImages[i]->view,VK_IMAGE_LAYOUT_GENERAL,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
    VkDescriptorImageInfo sample{sampler,VK_NULL_HANDLE,VK_IMAGE_LAYOUT_UNDEFINED};VkWriteDescriptorSet samplerWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};samplerWrite.dstSet=flight.descriptors;samplerWrite.dstBinding=96;samplerWrite.descriptorCount=1;samplerWrite.descriptorType=VK_DESCRIPTOR_TYPE_SAMPLER;samplerWrite.pImageInfo=&sample;writes.push_back(samplerWrite);
    VkWriteDescriptorSetAccelerationStructureKHR acceleration{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR};acceleration.accelerationStructureCount=1;acceleration.pAccelerationStructures=&flight.tlas.handle;VkWriteDescriptorSet accelerationWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};accelerationWrite.pNext=&acceleration;accelerationWrite.dstSet=flight.descriptors;accelerationWrite.dstBinding=16;accelerationWrite.descriptorCount=1;accelerationWrite.descriptorType=VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;writes.push_back(accelerationWrite);
    vkUpdateDescriptorSets(device,unsigned(writes.size()),writes.data(),0,nullptr);vkCmdBindPipeline(commands,VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR,rayPipeline);vkCmdBindDescriptorSets(commands,VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR,rayPipelineLayout,0,1,&flight.descriptors,0,nullptr);
    vkCmdTraceRaysKHR(commands,&raygenRegion,&missRegion,&hitRegion,&callableRegion,rayWidth,rayHeight,1);
    VkMemoryBarrier readable{VK_STRUCTURE_TYPE_MEMORY_BARRIER};readable.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;readable.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;vkCmdPipelineBarrier(commands,VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,0,1,&readable,0,nullptr,0,nullptr);
    if(testRayReadback){
        rayTestReadback.reserve(size_t(rayWidth)*rayHeight*8,VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        barrier(commands,rayImages[testRayReadbackImage]->handle,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT);
        VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={rayWidth,rayHeight,1};vkCmdCopyImageToBuffer(commands,rayImages[testRayReadbackImage]->handle,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,rayTestReadback.handle,1,&copy);
        barrier(commands,rayImages[testRayReadbackImage]->handle,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_TRANSFER_READ_BIT,VK_ACCESS_SHADER_READ_BIT);
        VkBufferMemoryBarrier host{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;host.srcQueueFamilyIndex=host.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;host.buffer=rayTestReadback.handle;host.size=VK_WHOLE_SIZE;vkCmdPipelineBarrier(commands,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,0,nullptr,1,&host,0,nullptr);
    }
    rayImagesInitialized=true;rayOutputValid=true;std::swap(rayImages[1],rayImages[4]);rayHistoryIndex=1-rayHistoryIndex;
}

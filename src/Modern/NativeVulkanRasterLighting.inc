// CPU light selection, shadow fitting and material math are shared with the
// existing renderer. All allocations, shadow draws and replay below are Vulkan.
struct NativeRasterFlight {Buffer lighting,indices,instances;};
NativeRasterFlight rasterFlights[3];
std::vector<hwmodern::ResolvedSceneLight> canonicalRasterLights;
bool rasterLightsConfigured=false;
float rasterExposure=1,rasterShadowStrength=1,rasterReceiverBias=.16f,rasterNormalBias=.11f;
float rasterReflectivity=1,rasterEnvironment=1,rasterEmissionBrightness=.29f;
struct RasterUniformLayout {
    size_t fixed,selection,emission,shadow,stride;
    RasterUniformLayout(){const size_t alignment=std::max<size_t>(16,properties.limits.minUniformBufferOffsetAlignment);auto align=[&](size_t n){return(n+alignment-1)&~(alignment-1);};fixed=align(sizeof(DrawConstants));selection=fixed+align(sizeof(GpuFixedFunctionState));emission=selection+align(8);shadow=emission+align(16);stride=shadow+align(sizeof(DrawConstants));}
};
void initializeRasterShadow() {
    if(shadowPass)return;
    shadowMap=createImage(2048,2048,1,VK_FORMAT_D32_SFLOAT,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_IMAGE_ASPECT_DEPTH_BIT);
    VkAttachmentDescription depth{};depth.format=VK_FORMAT_D32_SFLOAT;depth.samples=VK_SAMPLE_COUNT_1_BIT;depth.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;depth.storeOp=VK_ATTACHMENT_STORE_OP_STORE;depth.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;depth.finalLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    VkAttachmentReference reference{0,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};VkSubpassDescription subpass{};subpass.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;subpass.pDepthStencilAttachment=&reference;
    VkSubpassDependency dependencies[2]{};dependencies[0].srcSubpass=VK_SUBPASS_EXTERNAL;dependencies[0].dstSubpass=0;dependencies[0].srcStageMask=VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;dependencies[0].dstStageMask=VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;dependencies[0].srcAccessMask=VK_ACCESS_SHADER_READ_BIT;dependencies[0].dstAccessMask=VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dependencies[1].srcSubpass=0;dependencies[1].dstSubpass=VK_SUBPASS_EXTERNAL;dependencies[1].srcStageMask=VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;dependencies[1].dstStageMask=VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;dependencies[1].srcAccessMask=VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;dependencies[1].dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
    VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};info.attachmentCount=1;info.pAttachments=&depth;info.subpassCount=1;info.pSubpasses=&subpass;info.dependencyCount=2;info.pDependencies=dependencies;check(vkCreateRenderPass(device,&info,nullptr,&shadowPass),"native shadow pass");shadowFramebuffer=framebuffer(shadowPass,&shadowMap->view,1,2048,2048);
}
void shutdownRasterLighting() {
    for(auto &flight:rasterFlights){flight.lighting.reset();flight.indices.reset();flight.instances.reset();}
    if(shadowFramebuffer)vkDestroyFramebuffer(device,shadowFramebuffer,nullptr);shadowFramebuffer={};if(shadowPass)vkDestroyRenderPass(device,shadowPass,nullptr);shadowPass={};shadowMap.reset();canonicalRasterLights.clear();
}
void prepareRasterLighting() {
    initializeRasterShadow();
    if(!rasterLightsConfigured){canonicalRasterLights.clear();hwmodern::ResolvedSceneLight ambient{};ambient.type=0;for(unsigned i=0;i<3;++i)ambient.color[i]=skyAmbient[i]*ambientIntensity;ambient.intensity=1;canonicalRasterLights.push_back(ambient);if(sunValid){hwmodern::ResolvedSceneLight light{};light.type=1;auto eye=transform(sceneView,sunDirection[0],sunDirection[1],sunDirection[2],0);for(unsigned i=0;i<3;++i){light.direction[i]=eye[i];light.color[i]=sunColor[i];}light.intensity=sunIntensity;canonicalRasterLights.push_back(light);}}
    hwlegacyd3d12::missionView=sceneView;
    hwlegacyd3d12::setMissionLighting(!rayScene,canonicalRasterLights,rasterExposure,rasterShadowStrength,rasterReceiverBias,rasterNormalBias,reflectionSky,1,rasterReflectivity,rasterEnvironment);
    hwlegacyd3d12::prepareMissionCpu(gCommands.size());
    auto &flight=rasterFlights[frameIndex];const auto &lighting=hwlegacyd3d12::missionLighting;
    flight.lighting.reserve(sizeof(lighting),VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);memcpy(flight.lighting.mapped,&lighting,sizeof(lighting));
    const auto &indices=hwlegacyd3d12::missionIndices;flight.indices.reserve(std::max<size_t>(1,indices.size())*4,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);if(!indices.empty())memcpy(flight.indices.mapped,indices.data(),indices.size()*4);
    const auto &instances=hwlegacyd3d12::missionShadowInstances;flight.instances.reserve(std::max<size_t>(1,instances.size())*64,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);if(!instances.empty())memcpy(flight.instances.mapped,instances.data(),instances.size()*64);
}
void bindRasterDescriptors(VkCommandBuffer commands,VkDescriptorSet descriptors,size_t slot,bool shadow) {
    const RasterUniformLayout layout;const size_t base=slot*layout.stride;
    if(base+layout.stride>UINT_MAX)throw std::runtime_error("Native raster uniform offsets exceed Vulkan's address range");
    const unsigned offsets[]={unsigned(base+(shadow?layout.shadow:0)),unsigned(base+layout.fixed),unsigned(base+layout.selection),unsigned(base+layout.emission)};
    vkCmdBindDescriptorSets(commands,VK_PIPELINE_BIND_POINT_GRAPHICS,pipelineLayout,0,1,&descriptors,4,offsets);
}
VkDescriptorSet rasterDescriptors(const RasterCommand &c,size_t index,Frame &f,unsigned shadowFirst=UINT_MAX,size_t uniformSlot=SIZE_MAX) {
    const RasterUniformLayout layout;const bool shadow=shadowFirst!=UINT_MAX,sky=c.type==RasterCommand::MissionSky;
    GpuFixedFunctionState fixed{};if(c.gpuFixedFunctionEnabled)fixed=gFrameFixedStates.at(c.fixedStateIndex);
    const Material m=materialImages(c.state.materialIdentity),idle=materialImages(c.state.engineIdleMaterial);
    const bool mission=hwlegacyd3d12::missionLightingEnabled&&hwlegacyd3d12::missionCaster(c);
    DrawConstants draw{};draw.textureEnabled=c.state.texture2D;draw.textureEnvMode=shadow?shadowFirst:c.state.texEnvMode;draw.alphaTestEnabled=c.state.alphaTest;draw.alphaFunction=c.state.alphaFunc;draw.alphaReference=c.state.alphaRef;draw.fogEnabled=c.state.fog;draw.padding[0]=c.state.blend?1.f:0.f;draw.padding[1]=mission?1.f:0.f;memcpy(draw.fogColor,c.state.fogColor,16);draw.gpuFixedFunctionEnabled=c.gpuFixedFunctionEnabled;draw.engineBlend=c.state.engineBlend;memcpy(draw.glowMotionUv,c.glowMotion,8);
    draw.padding1[0]=c.state.blendSrc==GL_ONE?1.f:0.f;draw.padding1[1]=c.engineTrail?1.f:0.f;
    ImagePtr images[12]={texture(c.state.texture),texture(c.state.engineIdleTexture),shadowMap,nullptr,nullptr,m.emission,idle.emission,m.orm,m.normal,idle.orm,idle.normal,reflectionSky?texture(reflectionSky):white};
    if(sky){memcpy(&draw,c.skyConstants,64);const bool split=c.skyNorthTexture&&c.skySouthTexture;reinterpret_cast<float*>(&draw)[12]=split?1.f:0.f;images[0]=texture(split?c.skyNorthTexture:c.state.texture);images[1]=texture(split?c.skySouthTexture:c.state.texture);}
    struct Emission{unsigned flags;float gain,idleGain,padding;};Emission emission{};
    if(mission){if(m.emission&&c.state.emissionGain>0)emission.flags|=1;if(idle.emission&&c.state.engineIdleEmissionGain>0)emission.flags|=2;if(m.rm&&m.orm)emission.flags|=4;if(m.rm&&m.normal)emission.flags|=8;if(idle.rm&&idle.orm)emission.flags|=16;if(idle.rm&&idle.normal)emission.flags|=32;if(reflectionSky)emission.flags|=64;emission.gain=c.state.emissionGain*rasterEmissionBrightness;emission.idleGain=c.state.engineIdleEmissionGain*rasterEmissionBrightness;}
    if(uniformSlot==SIZE_MAX)uniformSlot=index;
    auto destination=static_cast<char*>(f.constants.mapped)+uniformSlot*layout.stride;memcpy(destination+(shadow?layout.shadow:0),&draw,sizeof(draw));memcpy(destination+layout.fixed,&fixed,sizeof(fixed));memcpy(destination+layout.emission,&emission,sizeof(emission));
    const auto selection=index<hwlegacyd3d12::missionSelections.size()?hwlegacyd3d12::missionSelections[index]:std::array<unsigned,2>{};memcpy(destination+layout.selection,selection.data(),8);
    std::array<VkImageView,12> imageKey{};for(unsigned i=0;i<12;++i)if(i!=3&&i!=4)imageKey[i]=(images[i]?images[i]:white)->view;
    auto sourceTexture=gTextures.find(sky&&c.skyNorthTexture?c.skyNorthTexture:c.state.texture);const unsigned sampleIndex=sourceTexture==gTextures.end()?60u:samplerIndex(sourceTexture->second);
    const auto descriptorKey=std::make_pair(imageKey,sampleIndex);auto cached=f.rasterDescriptors.find(descriptorKey);if(cached!=f.rasterDescriptors.end())return cached->second;
    VkDescriptorSetAllocateInfo allocation{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};allocation.descriptorPool=f.descriptors;allocation.descriptorSetCount=1;allocation.pSetLayouts=&descriptorLayout;VkDescriptorSet descriptors{};check(vkAllocateDescriptorSets(device,&allocation,&descriptors),"native raster descriptors");
    auto &lighting=rasterFlights[frameIndex];VkDescriptorBufferInfo buffers[]={{f.constants.handle,0,sizeof(draw)},{f.constants.handle,0,sizeof(fixed)},{lighting.lighting.handle,0,sizeof(hwlegacyd3d12::missionLighting)},{f.constants.handle,0,8},{f.constants.handle,0,16},{lighting.indices.handle,0,VK_WHOLE_SIZE},{lighting.instances.handle,0,VK_WHOLE_SIZE}};
    std::vector<VkWriteDescriptorSet> writes;std::vector<VkDescriptorImageInfo> imageInfos;writes.reserve(19);imageInfos.reserve(12);
    for(unsigned i=0;i<7;++i){VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=descriptors;w.dstBinding=i<5?i:i==5?19:20;w.descriptorCount=1;w.descriptorType=i<5?(i==2?VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC):VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w.pBufferInfo=&buffers[i];writes.push_back(w);}
    for(unsigned i=0;i<12;++i){if(i==3||i==4)continue;auto image=images[i]?images[i]:white;imageInfos.push_back({VK_NULL_HANDLE,image->view,i==2?VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=descriptors;w.dstBinding=16+i;w.descriptorCount=1;w.descriptorType=VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;w.pImageInfo=&imageInfos.back();writes.push_back(w);}
    for(unsigned i=0;i<2;++i){imageInfos.push_back({i?comparisonSampler:rasterSamplers[sampleIndex],VK_NULL_HANDLE,VK_IMAGE_LAYOUT_UNDEFINED});VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=descriptors;w.dstBinding=32+i;w.descriptorCount=1;w.descriptorType=VK_DESCRIPTOR_TYPE_SAMPLER;w.pImageInfo=&imageInfos.back();writes.push_back(w);}
    vkUpdateDescriptorSets(device,unsigned(writes.size()),writes.data(),0,nullptr);f.rasterDescriptors.emplace(descriptorKey,descriptors);return descriptors;
}
void recordRasterShadows(VkCommandBuffer commands,Frame &f) {
    VkClearValue clear{};clear.depthStencil.depth=1;VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};begin.renderPass=shadowPass;begin.framebuffer=shadowFramebuffer;begin.renderArea.extent={2048,2048};begin.clearValueCount=1;begin.pClearValues=&clear;vkCmdBeginRenderPass(commands,&begin,VK_SUBPASS_CONTENTS_INLINE);
    VkViewport viewport{0,0,2048,2048,0,1};VkRect2D scissor{{0,0},{2048,2048}};vkCmdSetViewport(commands,0,1,&viewport);vkCmdSetScissor(commands,0,1,&scissor);
    size_t shadowSlot=gCommands.size();
    for(const auto &batch:hwlegacyd3d12::missionShadowBatches){const auto &c=gCommands[batch.command];auto descriptors=rasterDescriptors(c,batch.command,f,batch.first,shadowSlot);bindRasterDescriptors(commands,descriptors,shadowSlot++,true);vkCmdBindPipeline(commands,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline(c,false,true));VkDeviceSize offset=0;vkCmdBindVertexBuffers(commands,0,1,&f.vertices.handle,&offset);if(c.indexCount){vkCmdBindIndexBuffer(commands,f.indices.handle,0,VK_INDEX_TYPE_UINT32);vkCmdDrawIndexed(commands,unsigned(c.indexCount),batch.count,unsigned(c.firstIndex),int(c.firstVertex),0);}else vkCmdDraw(commands,unsigned(c.vertexCount),batch.count,unsigned(c.firstVertex),0);}
    vkCmdEndRenderPass(commands);
}

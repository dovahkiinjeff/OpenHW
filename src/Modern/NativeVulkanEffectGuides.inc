// Exact production native-effects guide merge, recorded into independent
// per-flight Vulkan targets. Temporal SR's opaque guides remain read-only.
struct NativeEffectConstants {
    float current[4][4]{},previous[4][4]{};
    unsigned dimensions[4]{};float projection[4]{};unsigned flags[4]{};
};
static_assert(sizeof(NativeEffectConstants)==176,"Shared effect guide constants ABI");
struct NativeEffectFlight {ImagePtr depth,motion;Buffer constants;unsigned width=0,height=0;bool initialized=false;};
NativeEffectFlight effectFlights[3];
VkDescriptorSetLayout effectMergeDescriptors{};
VkPipelineLayout effectMergeLayout{};
VkPipeline effectMergePipeline{};
hwmodern::FGEffectGuideCamera previousEffectCamera,pendingEffectCamera;
unsigned previousEffectWidth=0,previousEffectHeight=0;
bool effectCameraHistory=false,pendingEffectHistory=false;

void releaseNativeEffectGuides() {
    for(auto &flight:effectFlights){flight.depth.reset();flight.motion.reset();flight.constants.reset();flight.width=flight.height=0;flight.initialized=false;}
    effectCameraHistory=pendingEffectHistory=false;
}
void shutdownNativeEffectGuides() {
    releaseNativeEffectGuides();
    if(effectMergePipeline)vkDestroyPipeline(device,effectMergePipeline,nullptr);effectMergePipeline={};
    if(effectMergeLayout)vkDestroyPipelineLayout(device,effectMergeLayout,nullptr);effectMergeLayout={};
    if(effectMergeDescriptors)vkDestroyDescriptorSetLayout(device,effectMergeDescriptors,nullptr);effectMergeDescriptors={};
}
void prepareNativeEffectGuides() {
    pendingEffectHistory=false;
    if(!rayScene||!compositeScene||!compositeScene->guideCameraValid||compositeScene->frameGeneration==HW_MODERN_FRAME_GENERATION_OFF)return;
    if(!effectMergePipeline){
        std::vector<VkDescriptorSetLayoutBinding> bindings={{0,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr}};
        for(unsigned i=0;i<5;++i)bindings.push_back({16+i,VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr});
        for(unsigned i=0;i<2;++i)bindings.push_back({64+i,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr});
        VkDescriptorSetLayoutCreateInfo descriptors{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};descriptors.bindingCount=unsigned(bindings.size());descriptors.pBindings=bindings.data();
        check(vkCreateDescriptorSetLayout(device,&descriptors,nullptr,&effectMergeDescriptors),"create effect merge descriptor layout");
        VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};layout.setLayoutCount=1;layout.pSetLayouts=&effectMergeDescriptors;
        check(vkCreatePipelineLayout(device,&layout,nullptr,&effectMergeLayout),"create effect merge layout");
        auto module=shader(shaders::MergeEffectGuides,sizeof(shaders::MergeEffectGuides));
        VkComputePipelineCreateInfo info{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};info.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};info.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;info.stage.module=module;info.stage.pName="MergeEffectGuides";info.layout=effectMergeLayout;
        const auto result=vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&info,nullptr,&effectMergePipeline);vkDestroyShaderModule(device,module,nullptr);check(result,"create native effect merge pipeline");
    }
    auto &flight=effectFlights[frameIndex];
    if(flight.width!=rayWidth||flight.height!=rayHeight){
        check(vkDeviceWaitIdle(device),"resize native effect guides");
        const auto usage=VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        flight.depth=createImage(rayWidth,rayHeight,1,VK_FORMAT_R32_SFLOAT,usage,VK_IMAGE_ASPECT_COLOR_BIT);
        flight.motion=createImage(rayWidth,rayHeight,1,VK_FORMAT_R16G16_SFLOAT,usage,VK_IMAGE_ASPECT_COLOR_BIT);
        flight.width=rayWidth;flight.height=rayHeight;flight.initialized=false;
    }
    flight.constants.reserve(sizeof(NativeEffectConstants),VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
}
bool recordNativeEffectGuides(VkCommandBuffer commands,unsigned long long serial) {
    if(!rayOutputValid||!compositeScene||!compositeScene->guideCameraValid||!effectMergePipeline)return false;
    auto &flight=effectFlights[frameIndex];if(!flight.depth||flight.width!=rayWidth||flight.height!=rayHeight)return false;
    auto camera=compositeScene->guideCamera;camera.frameId=serial;
    const bool history=effectCameraHistory&&!rayScene->historyReset&&camera.frameId==previousEffectCamera.frameId+1&&previousEffectWidth==rayWidth&&previousEffectHeight==rayHeight;
    NativeEffectConstants constants{};
    auto copyCamera=[](float (&out)[4][4],const hwmodern::FGEffectGuideCamera &in){memcpy(out[0],in.position,12);memcpy(out[1],in.right,12);memcpy(out[2],in.up,12);memcpy(out[3],in.forward,12);};
    copyCamera(constants.current,camera);copyCamera(constants.previous,history?previousEffectCamera:camera);
    constants.dimensions[0]=rayWidth;constants.dimensions[1]=rayHeight;
    constants.projection[0]=std::tan(camera.verticalFovRadians*.5f);constants.projection[1]=camera.aspect;
    constants.projection[2]=history?std::tan(previousEffectCamera.verticalFovRadians*.5f):constants.projection[0];constants.projection[3]=history?previousEffectCamera.aspect:camera.aspect;
    constants.flags[0]=gFrameGenerationGuidesEnabled&&gSnapshots[HW_LEGACY_RASTER_WORLD]>0;
    constants.flags[1]=0; // Production policy: optical flow handles translucent clouds.
    constants.flags[2]=history;constants.flags[3]=gTrackEngineGlow&&gGlowMotionRecorded;
    memcpy(flight.constants.mapped,&constants,sizeof(constants));
    for(unsigned i:{2u,3u})barrier(commands,rayImages[i]->handle,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
    for(const auto &image:{flight.depth,flight.motion})barrier(commands,image->handle,flight.initialized?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,flight.initialized?VK_ACCESS_SHADER_READ_BIT:0,VK_ACCESS_SHADER_WRITE_BIT);
    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};allocate.descriptorPool=frames[frameIndex].descriptors;allocate.descriptorSetCount=1;allocate.pSetLayouts=&effectMergeDescriptors;
    VkDescriptorSet set{};check(vkAllocateDescriptorSets(device,&allocate,&set),"allocate effect guide merge descriptors");
    const ImagePtr inputs[]={rayImages[2],rayImages[3],nativeEffectDepth,white,nativeGlowMotion,flight.depth,flight.motion};
    std::array<VkDescriptorImageInfo,7> images{};std::array<VkWriteDescriptorSet,8> writes{};
    VkDescriptorBufferInfo buffer{flight.constants.handle,0,sizeof(constants)};
    writes[0]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};writes[0].dstSet=set;writes[0].dstBinding=0;writes[0].descriptorCount=1;writes[0].descriptorType=VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;writes[0].pBufferInfo=&buffer;
    for(unsigned i=0;i<7;++i){images[i]={VK_NULL_HANDLE,inputs[i]->view,(i<2||i>=5)?VK_IMAGE_LAYOUT_GENERAL:VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};auto &w=writes[i+1];w={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=set;w.dstBinding=i<5?16+i:64+i-5;w.descriptorCount=1;w.descriptorType=i<5?VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;w.pImageInfo=&images[i];}
    vkUpdateDescriptorSets(device,unsigned(writes.size()),writes.data(),0,nullptr);
    vkCmdBindPipeline(commands,VK_PIPELINE_BIND_POINT_COMPUTE,effectMergePipeline);vkCmdBindDescriptorSets(commands,VK_PIPELINE_BIND_POINT_COMPUTE,effectMergeLayout,0,1,&set,0,nullptr);vkCmdDispatch(commands,(rayWidth+7)/8,(rayHeight+7)/8,1);
    for(const auto &image:{flight.depth,flight.motion})barrier(commands,image->handle,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
    flight.initialized=true;pendingEffectCamera=camera;pendingEffectHistory=true;return true;
}
void commitNativeEffectGuides() {
    if(!pendingEffectHistory)return;previousEffectCamera=pendingEffectCamera;previousEffectWidth=rayWidth;previousEffectHeight=rayHeight;effectCameraHistory=true;pendingEffectHistory=false;
}

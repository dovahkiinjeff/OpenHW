// Native replay snapshots and the production HDR/cloud/display compositor.
struct NativePresenterConstants {
    unsigned rayOverlayEnabled,antiAliasingMode,sceneCompositeEnabled,frameIndex;
    float chromaticAberration,motionBlur,filmGrain,godRays,godRayCenter[2];
    unsigned scenePrepass,streamlineResolvedScene;
    float outputDither,godRaySourceColor[3];unsigned godRaySourceExternal;
    float bloom,presenterPadding[2];
    unsigned dustVolumeCount,dustLightCount,dustRenderEnabled,dustWakeCount;
    float dustCameraPositionMaxDistance[4],dustRayUv00[4],dustRayUv10[4],dustRayUv01SunStrength[4];
    float dustSunDirectionValid[4],dustSunColor[4],dustAmbientColorStrength[4],dustGridMinWidth[4],dustGridSizeHeight[4];
    unsigned displayControls;
};
static_assert(sizeof(NativePresenterConstants)==244,"Native compositor ABI");
const hwmodern::CompositeSceneSnapshot *compositeScene=nullptr;
ImagePtr sceneColor,worldSnapshot,backgroundSnapshot,occluderSnapshot,cloudNoise;
ImagePtr nativeEffectDepth,nativeGlowMotion,cloudEffectGuide;
bool cloudEffectGuideValid=false;
ImagePtr dustNear,dustFar,dustScreen,godRayField,sceneInput,resolvedScene;
VkRenderPass finalPass{},hdrPass{},godRayPass{},dustGuidePass{};
VkFramebuffer rasterFramebuffer{},dustFramebuffer{},godRayFramebuffer{},sceneFramebuffer{},dustGuideFramebuffer{};
VkDescriptorSetLayout compositeLayout{},cloudComputeLayout{};
VkPipelineLayout compositePipelineLayout{},cloudComputePipelineLayout{};
VkPipeline presentPipeline{},scenePipeline{},dustPipeline{},godRayPipeline{},dustComputePipeline{},sunComputePipeline{},dustGuidePipeline{},dustRayComputePipeline{};
VkShaderModule presentVS{},presentPS{},dustPS{},godRayPS{},dustCS{},sunCS{},dustGuidePS{},dustRayCS{};
VkSampler compositeSampler{};
unsigned dustWidth=0,dustHeight=0,godRayWidth=0,godRayHeight=0;
bool fieldInitialized=false,resolvedInitialized=false;
unsigned sceneInputWidth=0,sceneInputHeight=0;
size_t compositeConstantStride=256;
struct CompositeFlight {Buffer constants,shadow,volumes,lights,wakes,tiles;};
CompositeFlight compositeFlights[3];

VkRenderPass colorPass(VkFormat fmt,VkImageLayout initial,VkImageLayout final,VkFormat second=VK_FORMAT_UNDEFINED) {
    VkAttachmentDescription attachment{};attachment.format=fmt;attachment.samples=VK_SAMPLE_COUNT_1_BIT;attachment.loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;attachment.storeOp=VK_ATTACHMENT_STORE_OP_STORE;attachment.initialLayout=initial;attachment.finalLayout=final;
    VkAttachmentDescription attachments[]={attachment,attachment};attachments[1].format=second;
    VkAttachmentReference references[]={{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},{1,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}};VkSubpassDescription subpass{};subpass.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;subpass.colorAttachmentCount=second==VK_FORMAT_UNDEFINED?1:2;subpass.pColorAttachments=references;
    VkSubpassDependency dependency{};dependency.srcSubpass=VK_SUBPASS_EXTERNAL;dependency.dstSubpass=0;dependency.srcStageMask=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;dependency.dstStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;dependency.srcAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;dependency.dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};info.attachmentCount=second==VK_FORMAT_UNDEFINED?1:2;info.pAttachments=attachments;info.subpassCount=1;info.pSubpasses=&subpass;info.dependencyCount=1;info.pDependencies=&dependency;VkRenderPass pass{};check(vkCreateRenderPass(device,&info,nullptr,&pass),"create compositor pass");return pass;
}
VkFramebuffer framebuffer(VkRenderPass pass,const VkImageView *views,unsigned count,unsigned w,unsigned h) {
    VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};info.renderPass=pass;info.attachmentCount=count;info.pAttachments=views;info.width=w;info.height=h;info.layers=1;VkFramebuffer result{};check(vkCreateFramebuffer(device,&info,nullptr,&result),"create compositor framebuffer");return result;
}
VkPipeline fullscreenPipeline(VkRenderPass pass,VkShaderModule pixel,const char *entry,unsigned targets=1) {
    VkPipelineShaderStageCreateInfo stages[2]={{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage=VK_SHADER_STAGE_VERTEX_BIT;stages[0].module=presentVS;stages[0].pName="PresentVS";stages[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;stages[1].module=pixel;stages[1].pName=entry;
    VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};assembly.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};viewport.viewportCount=viewport.scissorCount=1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};raster.polygonMode=VK_POLYGON_MODE_FILL;raster.lineWidth=1;
    VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};samples.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState attachment{};attachment.colorWriteMask=15;VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};VkPipelineColorBlendAttachmentState attachments[]={attachment,attachment};blend.attachmentCount=targets;blend.pAttachments=attachments;
    VkDynamicState states[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};dynamic.dynamicStateCount=2;dynamic.pDynamicStates=states;
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};info.stageCount=2;info.pStages=stages;info.pVertexInputState=&vertex;info.pInputAssemblyState=&assembly;info.pViewportState=&viewport;info.pRasterizationState=&raster;info.pMultisampleState=&samples;info.pColorBlendState=&blend;info.pDynamicState=&dynamic;info.layout=compositePipelineLayout;info.renderPass=pass;
    VkPipeline result{};check(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&info,nullptr,&result),"create compositor graphics pipeline");return result;
}
void destroyCompositeTargets() {
    for(auto pipeline:{presentPipeline,scenePipeline,dustPipeline,godRayPipeline,dustGuidePipeline})if(pipeline)vkDestroyPipeline(device,pipeline,nullptr);presentPipeline=scenePipeline=dustPipeline=godRayPipeline=dustGuidePipeline={};
    for(auto target:{rasterFramebuffer,dustFramebuffer,godRayFramebuffer,sceneFramebuffer,dustGuideFramebuffer})if(target)vkDestroyFramebuffer(device,target,nullptr);rasterFramebuffer=dustFramebuffer=godRayFramebuffer=sceneFramebuffer=dustGuideFramebuffer={};
    sceneColor.reset();worldSnapshot.reset();backgroundSnapshot.reset();occluderSnapshot.reset();dustScreen.reset();godRayField.reset();sceneInput.reset();resolvedScene.reset();dustNear.reset();dustFar.reset();
    nativeEffectDepth.reset();nativeGlowMotion.reset();cloudEffectGuide.reset();cloudEffectGuideValid=false;
    // Swapchain framebuffers are destroyed by the swapchain owner first.
    for(auto pass:{finalPass,hdrPass,godRayPass,dustGuidePass})if(pass)vkDestroyRenderPass(device,pass,nullptr);finalPass=hdrPass=godRayPass=dustGuidePass={};fieldInitialized=false;resolvedInitialized=false;sceneInputWidth=sceneInputHeight=0;
}
void shutdownComposite() {
    for(auto &flight:compositeFlights){flight.constants.reset();flight.shadow.reset();flight.volumes.reset();flight.lights.reset();flight.wakes.reset();flight.tiles.reset();}
    cloudNoise.reset();for(auto pipeline:{dustComputePipeline,sunComputePipeline,dustRayComputePipeline})if(pipeline)vkDestroyPipeline(device,pipeline,nullptr);dustComputePipeline=sunComputePipeline=dustRayComputePipeline={};
    for(auto module:{presentVS,presentPS,dustPS,godRayPS,dustCS,sunCS,dustGuidePS,dustRayCS})if(module)vkDestroyShaderModule(device,module,nullptr);presentVS=presentPS=dustPS=godRayPS=dustCS=sunCS=dustGuidePS=dustRayCS={};
    if(compositeSampler)vkDestroySampler(device,compositeSampler,nullptr);compositeSampler={};
    if(compositePipelineLayout)vkDestroyPipelineLayout(device,compositePipelineLayout,nullptr);compositePipelineLayout={};if(cloudComputePipelineLayout)vkDestroyPipelineLayout(device,cloudComputePipelineLayout,nullptr);cloudComputePipelineLayout={};
    if(compositeLayout)vkDestroyDescriptorSetLayout(device,compositeLayout,nullptr);compositeLayout={};if(cloudComputeLayout)vkDestroyDescriptorSetLayout(device,cloudComputeLayout,nullptr);cloudComputeLayout={};compositeScene=nullptr;
}
void initializeComposite() {
    if(compositeLayout)return;
    compositeConstantStride=(244+properties.limits.minUniformBufferOffsetAlignment-1)&~size_t(properties.limits.minUniformBufferOffsetAlignment-1);
    std::vector<VkDescriptorSetLayoutBinding> bindings;
    for(unsigned b=0;b<2;++b)bindings.push_back({b,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1,VK_SHADER_STAGE_ALL,nullptr});
    for(unsigned t=0;t<21;++t)bindings.push_back({16+t,(t==9||t==10||t==11||t==16||t==17)?VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,1,VK_SHADER_STAGE_ALL,nullptr});
    bindings.push_back({64,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,VK_SHADER_STAGE_ALL,nullptr});bindings.push_back({96,VK_DESCRIPTOR_TYPE_SAMPLER,1,VK_SHADER_STAGE_ALL,nullptr});bindings.push_back({97,VK_DESCRIPTOR_TYPE_SAMPLER,1,VK_SHADER_STAGE_ALL,nullptr});
    VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};info.bindingCount=unsigned(bindings.size());info.pBindings=bindings.data();check(vkCreateDescriptorSetLayout(device,&info,nullptr,&compositeLayout),"compositor descriptor layout");
    VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};layout.setLayoutCount=1;layout.pSetLayouts=&compositeLayout;check(vkCreatePipelineLayout(device,&layout,nullptr,&compositePipelineLayout),"compositor pipeline layout");
    dustGuidePS=shader(shaders::DustScreenGuidedPS,sizeof(shaders::DustScreenGuidedPS));
    presentVS=shader(shaders::PresentVS,sizeof(shaders::PresentVS));presentPS=shader(shaders::PresentPS,sizeof(shaders::PresentPS));dustPS=shader(shaders::DustScreenPS,sizeof(shaders::DustScreenPS));godRayPS=shader(shaders::GoodGodRaysPS,sizeof(shaders::GoodGodRaysPS));dustCS=shader(shaders::BuildDustFroxelCS,sizeof(shaders::BuildDustFroxelCS));
    VkComputePipelineCreateInfo compute{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};compute.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;compute.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;compute.stage.module=dustCS;compute.stage.pName="BuildDustFroxelCS";compute.layout=compositePipelineLayout;check(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&compute,nullptr,&dustComputePipeline),"cloud density pipeline");
    if(raySupported){for(auto &binding:bindings)if(binding.binding==34)binding.descriptorType=VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
        check(vkCreateDescriptorSetLayout(device,&info,nullptr,&cloudComputeLayout),"cloud shadow descriptor layout");layout.pSetLayouts=&cloudComputeLayout;check(vkCreatePipelineLayout(device,&layout,nullptr,&cloudComputePipelineLayout),"cloud shadow pipeline layout");sunCS=shader(shaders::BuildDustSunColumnsCS,sizeof(shaders::BuildDustSunColumnsCS));compute.layout=cloudComputePipelineLayout;compute.stage.module=sunCS;compute.stage.pName="BuildDustSunColumnsCS";check(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&compute,nullptr,&sunComputePipeline),"cloud geometric sun pipeline");dustRayCS=shader(shaders::BuildDustFroxelRayCS,sizeof(shaders::BuildDustFroxelRayCS));compute.stage.module=dustRayCS;compute.stage.pName="BuildDustFroxelCS";check(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&compute,nullptr,&dustRayComputePipeline),"cloud density and geometric shadow pipeline");}
    VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};samplerInfo.minFilter=samplerInfo.magFilter=VK_FILTER_LINEAR;samplerInfo.mipmapMode=VK_SAMPLER_MIPMAP_MODE_LINEAR;samplerInfo.addressModeU=samplerInfo.addressModeV=samplerInfo.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;samplerInfo.maxLod=VK_LOD_CLAMP_NONE;check(vkCreateSampler(device,&samplerInfo,nullptr,&compositeSampler),"compositor clamp sampler");
}
void createCompositeTargets() {
    initializeComposite();
    const auto usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    sceneColor=createImage(extent.width,extent.height,1,VK_FORMAT_R16G16B16A16_SFLOAT,usage,VK_IMAGE_ASPECT_COLOR_BIT);
    for(auto *snapshot:{&worldSnapshot,&backgroundSnapshot,&occluderSnapshot})*snapshot=createImage(extent.width,extent.height,1,VK_FORMAT_R16G16B16A16_SFLOAT,usage,VK_IMAGE_ASPECT_COLOR_BIT);
    depth=createImage(extent.width,extent.height,1,VK_FORMAT_D32_SFLOAT,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_IMAGE_ASPECT_DEPTH_BIT);
    nativeEffectDepth=createImage(extent.width,extent.height,1,VK_FORMAT_R32_SFLOAT,usage,VK_IMAGE_ASPECT_COLOR_BIT);
    nativeGlowMotion=createImage(extent.width,extent.height,1,VK_FORMAT_R16G16B16A16_SFLOAT,usage,VK_IMAGE_ASPECT_COLOR_BIT);
    VkImageView views[]={sceneColor->view,depth->view,nativeEffectDepth->view,nativeGlowMotion->view};rasterFramebuffer=framebuffer(renderPass,views,4,extent.width,extent.height);
    finalPass=colorPass(format,VK_IMAGE_LAYOUT_UNDEFINED,usingFidelitySwapchain()?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);hdrPass=colorPass(VK_FORMAT_R16G16B16A16_SFLOAT,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);godRayPass=colorPass(VK_FORMAT_R32G32_SFLOAT,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    dustWidth=std::max(1u,(extent.width+3)/4);dustHeight=std::max(1u,(extent.height+3)/4);godRayWidth=std::max(1u,(extent.width+1)/2);godRayHeight=std::max(1u,(extent.height+1)/2);
    dustScreen=createImage(dustWidth,dustHeight,1,VK_FORMAT_R16G16B16A16_SFLOAT,usage,VK_IMAGE_ASPECT_COLOR_BIT);dustFramebuffer=framebuffer(hdrPass,&dustScreen->view,1,dustWidth,dustHeight);
    cloudEffectGuide=createImage(dustWidth,dustHeight,1,VK_FORMAT_R32G32_SFLOAT,usage,VK_IMAGE_ASPECT_COLOR_BIT);
    dustGuidePass=colorPass(VK_FORMAT_R16G16B16A16_SFLOAT,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_FORMAT_R32G32_SFLOAT);
    VkImageView cloudViews[]={dustScreen->view,cloudEffectGuide->view};dustGuideFramebuffer=framebuffer(dustGuidePass,cloudViews,2,dustWidth,dustHeight);
    dustGuidePipeline=fullscreenPipeline(dustGuidePass,dustGuidePS,"DustScreenGuidedPS",2);
    godRayField=createImage(godRayWidth,godRayHeight,1,VK_FORMAT_R32G32_SFLOAT,usage,VK_IMAGE_ASPECT_COLOR_BIT);godRayFramebuffer=framebuffer(godRayPass,&godRayField->view,1,godRayWidth,godRayHeight);
    sceneInput=createImage(extent.width,extent.height,1,VK_FORMAT_R16G16B16A16_SFLOAT,usage|VK_IMAGE_USAGE_STORAGE_BIT,VK_IMAGE_ASPECT_COLOR_BIT);sceneFramebuffer=framebuffer(hdrPass,&sceneInput->view,1,extent.width,extent.height);
    dustNear=createImage(160,160,1,VK_FORMAT_R16G16B16A16_SFLOAT,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_IMAGE_ASPECT_COLOR_BIT,1,160);
    dustFar=createImage(80,80,1,VK_FORMAT_R16G16B16A16_SFLOAT,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_IMAGE_ASPECT_COLOR_BIT,1,80);
    presentPipeline=fullscreenPipeline(finalPass,presentPS,"PresentPS");scenePipeline=fullscreenPipeline(hdrPass,presentPS,"PresentPS");dustPipeline=fullscreenPipeline(hdrPass,dustPS,"DustScreenPS");godRayPipeline=fullscreenPipeline(godRayPass,godRayPS,"GoodGodRaysPS");
}
void prepareComposite() {
    resizeReconstructionTargets();
    if(!cloudNoise){CompressedMip noise;noise.width=openmw_clouds::NoiseWidth;noise.height=openmw_clouds::NoiseHeight;noise.bytes.assign(std::begin(openmw_clouds::NoiseRG8),std::end(openmw_clouds::NoiseRG8));cloudNoise=uploadImage(noise.width,noise.height,VK_FORMAT_R8G8_UNORM,{noise});}
    auto &flight=compositeFlights[frameIndex];flight.constants.reserve(compositeConstantStride*16,VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);flight.shadow.reserve(64,VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    auto upload=[](Buffer &buffer,const void*data,size_t bytes,size_t minimum){buffer.reserve(std::max(bytes,minimum),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);if(bytes)memcpy(buffer.mapped,data,bytes);else memset(buffer.mapped,0,size_t(buffer.capacity));};
    upload(flight.volumes,compositeScene?compositeScene->volumes.data():nullptr,compositeScene?compositeScene->volumes.size():0,176*256+16);
    upload(flight.lights,compositeScene?compositeScene->lights.data():nullptr,compositeScene?compositeScene->lights.size():0,64);
    upload(flight.wakes,compositeScene?compositeScene->wakes.data():nullptr,compositeScene?compositeScene->wakes.size():0,48);
    upload(flight.tiles,compositeScene?compositeScene->tileMasks.data():nullptr,compositeScene?compositeScene->tileMasks.size()*4:0,16*9*8*4);
    float shadow[16]={};for(unsigned row=0;row<3;++row)for(unsigned column=0;column<4;++column)shadow[row*4+column]=sceneView.m[column*4+row];shadow[12]=rayScene?1.f:0.f;shadow[13]=compositeScene?compositeScene->shadowMaximumDistance:500000;shadow[14]=.5f;memcpy(flight.shadow.mapped,shadow,64);
}
void clearNativeEffectGuides(VkCommandBuffer commands) {
    VkClearAttachment guides[2]{};guides[0].aspectMask=guides[1].aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;guides[0].colorAttachment=1;guides[0].clearValue.color.float32[0]=FLT_MAX;guides[1].colorAttachment=2;
    VkClearRect rect{{{0,0},extent},0,1};vkCmdClearAttachments(commands,2,guides,1,&rect);
}
void beginRaster(VkCommandBuffer commands,VkRenderPassBeginInfo &pass) {
    for(const auto &image:{nativeEffectDepth,nativeGlowMotion})barrier(commands,image->handle,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,0,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    barrier(commands,sceneColor->handle,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    VkImageMemoryBarrier depthBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};depthBarrier.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;depthBarrier.newLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;depthBarrier.srcQueueFamilyIndex=depthBarrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;depthBarrier.image=depth->handle;depthBarrier.subresourceRange={VK_IMAGE_ASPECT_DEPTH_BIT,0,1,0,1};depthBarrier.srcAccessMask=VK_ACCESS_SHADER_READ_BIT;depthBarrier.dstAccessMask=VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;vkCmdPipelineBarrier(commands,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,0,0,nullptr,0,nullptr,1,&depthBarrier);
    for(const auto &image:{worldSnapshot,backgroundSnapshot,occluderSnapshot}){barrier(commands,image->handle,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);VkClearColorValue clear{};VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};vkCmdClearColorImage(commands,image->handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,&clear,1,&range);barrier(commands,image->handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);}
    pass={VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};pass.renderPass=renderPass;pass.framebuffer=rasterFramebuffer;pass.renderArea.extent=extent;vkCmdBeginRenderPass(commands,&pass,VK_SUBPASS_CONTENTS_INLINE);
    VkClearAttachment clear[2]{};clear[0].aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;clear[1].aspectMask=VK_IMAGE_ASPECT_DEPTH_BIT;clear[1].clearValue.depthStencil.depth=1;VkClearRect rect{{{0,0},extent},0,1};vkCmdClearAttachments(commands,2,clear,1,&rect);
    clearNativeEffectGuides(commands);
}
void captureSnapshot(VkCommandBuffer commands,VkRenderPassBeginInfo &pass,size_t commandCount) {
    const ImagePtr targets[]={backgroundSnapshot,occluderSnapshot,worldSnapshot};
    bool end=false;
    for(unsigned i=0;i<3;++i)if(gSnapshots[i]&&gSnapshots[i]==commandCount){if(!end){vkCmdEndRenderPass(commands);end=true;barrier(commands,sceneColor->handle,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT);}
        const auto &target=targets[i];barrier(commands,target->handle,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);VkImageCopy copy{};copy.srcSubresource=copy.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.extent={extent.width,extent.height,1};vkCmdCopyImage(commands,sceneColor->handle,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,target->handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);barrier(commands,target->handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);}
    if(end){barrier(commands,sceneColor->handle,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_TRANSFER_READ_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);vkCmdBeginRenderPass(commands,&pass,VK_SUBPASS_CONTENTS_INLINE);}
}
VkDescriptorSet compositeDescriptors(unsigned slot,const NativePresenterConstants &constants,bool geometric=false,bool farCascade=false) {
    auto &flight=compositeFlights[frameIndex];memcpy(static_cast<char*>(flight.constants.mapped)+slot*compositeConstantStride,&constants,sizeof(constants));
    VkDescriptorSetLayout layout=geometric?cloudComputeLayout:compositeLayout;VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};allocate.descriptorPool=frames[frameIndex].descriptors;allocate.descriptorSetCount=1;allocate.pSetLayouts=&layout;VkDescriptorSet set{};check(vkAllocateDescriptorSets(device,&allocate,&set),"allocate compositor descriptors");
    std::vector<VkWriteDescriptorSet> writes;std::vector<VkDescriptorBufferInfo> buffers;std::vector<VkDescriptorImageInfo> images;writes.reserve(28);buffers.reserve(8);images.reserve(24);
    auto buffer=[&](unsigned binding,const Buffer &source,VkDescriptorType type,VkDeviceSize offset=0,VkDeviceSize size=VK_WHOLE_SIZE){buffers.push_back({source.handle,offset,size});VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=set;w.dstBinding=binding;w.descriptorCount=1;w.descriptorType=type;w.pBufferInfo=&buffers.back();writes.push_back(w);};
    buffer(0,flight.constants,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,slot*compositeConstantStride,244);buffer(1,flight.shadow,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,0,64);
    buffer(25,flight.volumes,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);buffer(26,flight.lights,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);buffer(27,flight.wakes,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);buffer(32,flight.volumes,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,256*176);buffer(33,flight.tiles,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
    const ImagePtr sources[]={sceneColor,rayOutputValid?rayImages[0]:white,worldSnapshot,resolvedScene&&resolvedInitialized?resolvedScene:worldSnapshot,rayOutputValid?rayImages[3]:white,backgroundSnapshot,cloudNoise,occluderSnapshot,depth,nullptr,nullptr,nullptr,dustNear,rayOutputValid?rayImages[5]:white,dustFar,slot==3?worldSnapshot:dustScreen,nullptr,nullptr,nativeEffectDepth,slot==2?worldSnapshot:godRayField,rayOutputValid?rayImages[11]:white};
    for(unsigned t=0;t<21;++t){if(!sources[t]||(t==18&&geometric))continue;auto image=sources[t];VkImageLayout imageLayout=t==8?VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:(t==12||t==14||(rayOutputValid&&(t==1||t==4||t==13||t==20)))?VK_IMAGE_LAYOUT_GENERAL:VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;images.push_back({VK_NULL_HANDLE,image->view,imageLayout});VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=set;w.dstBinding=16+t;w.descriptorCount=1;w.descriptorType=VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;w.pImageInfo=&images.back();writes.push_back(w);}
    images.push_back({VK_NULL_HANDLE,(farCascade?dustFar:dustNear)->view,VK_IMAGE_LAYOUT_GENERAL});VkWriteDescriptorSet storage{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};storage.dstSet=set;storage.dstBinding=64;storage.descriptorCount=1;storage.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;storage.pImageInfo=&images.back();writes.push_back(storage);
    for(unsigned i=0;i<2;++i){images.push_back({i?sampler:compositeSampler,VK_NULL_HANDLE,VK_IMAGE_LAYOUT_UNDEFINED});VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=set;w.dstBinding=96+i;w.descriptorCount=1;w.descriptorType=VK_DESCRIPTOR_TYPE_SAMPLER;w.pImageInfo=&images.back();writes.push_back(w);}
    VkWriteDescriptorSetAccelerationStructureKHR acceleration{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR};if(geometric){acceleration.accelerationStructureCount=1;acceleration.pAccelerationStructures=&rayFlights[frameIndex].tlas.handle;VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.pNext=&acceleration;w.dstSet=set;w.dstBinding=34;w.descriptorCount=1;w.descriptorType=VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;writes.push_back(w);}
    vkUpdateDescriptorSets(device,unsigned(writes.size()),writes.data(),0,nullptr);return set;
}
void fullscreenPass(VkCommandBuffer commands,VkRenderPass pass,VkFramebuffer target,VkPipeline pipeline,VkDescriptorSet descriptors,unsigned w,unsigned h) {
    VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};begin.renderPass=pass;begin.framebuffer=target;begin.renderArea.extent={w,h};vkCmdBeginRenderPass(commands,&begin,VK_SUBPASS_CONTENTS_INLINE);VkViewport viewport{0,0,float(w),float(h),0,1};VkRect2D scissor{{0,0},{w,h}};vkCmdSetViewport(commands,0,1,&viewport);vkCmdSetScissor(commands,0,1,&scissor);vkCmdBindPipeline(commands,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);vkCmdBindDescriptorSets(commands,VK_PIPELINE_BIND_POINT_GRAPHICS,compositePipelineLayout,0,1,&descriptors,0,nullptr);vkCmdDraw(commands,3,1,0,0);vkCmdEndRenderPass(commands);
}
void recordComposite(VkCommandBuffer commands,unsigned imageIndex) {
    cloudEffectGuideValid=false;
    for(const auto &image:{nativeEffectDepth,nativeGlowMotion})barrier(commands,image->handle,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
    barrier(commands,sceneColor->handle,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
    VkImageMemoryBarrier readable{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};readable.oldLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;readable.newLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;readable.srcQueueFamilyIndex=readable.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;readable.image=depth->handle;readable.subresourceRange={VK_IMAGE_ASPECT_DEPTH_BIT,0,1,0,1};readable.srcAccessMask=VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;readable.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;vkCmdPipelineBarrier(commands,VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,0,0,nullptr,0,nullptr,1,&readable);
    NativePresenterConstants constants{};if(compositeScene)memcpy(&constants,compositeScene->constants.data(),sizeof(constants));else constants.displayControls=1000u|(1000u<<16);
    constants.rayOverlayEnabled=rayOutputValid?1u:0u;
    for(const auto &image:{dustNear,dustFar}){barrier(commands,image->handle,fieldInitialized?VK_IMAGE_LAYOUT_GENERAL:VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,fieldInitialized?VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT:0,VK_ACCESS_TRANSFER_WRITE_BIT);if(!fieldInitialized){VkClearColorValue clear{};clear.float32[3]=1;VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};vkCmdClearColorImage(commands,image->handle,VK_IMAGE_LAYOUT_GENERAL,&clear,1,&range);}barrier(commands,image->handle,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_SHADER_READ_BIT);}
    for(const auto &image:{dustScreen,godRayField}){barrier(commands,image->handle,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);VkClearColorValue clear{};if(image==dustScreen)clear.float32[3]=1;VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};vkCmdClearColorImage(commands,image->handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,&clear,1,&range);barrier(commands,image->handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);}
    fieldInitialized=true;
    const bool geometric=rayOutputValid&&sunComputePipeline&&constants.dustSunDirectionValid[3]>.5f;const bool cache=compositeScene&&compositeScene->worldCache;
    if((constants.dustRenderEnabled||constants.godRays>0)&&(cache||geometric)){
        if(geometric)buildBarrier(commands,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR);
        for(unsigned cascade=0;cascade<2;++cascade){auto compute=constants;compute.presenterPadding[1]=cache?float(cascade*2):float(3+cascade);auto set=compositeDescriptors(cascade,compute,geometric,cascade!=0);auto layout=geometric?cloudComputePipelineLayout:compositePipelineLayout;vkCmdBindPipeline(commands,VK_PIPELINE_BIND_POINT_COMPUTE,geometric?(cache?dustRayComputePipeline:sunComputePipeline):dustComputePipeline);vkCmdBindDescriptorSets(commands,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,nullptr);
            unsigned w=cascade?80u:std::max(1u,unsigned(std::lround(constants.dustGridMinWidth[3]))),h=cascade?80u:std::max(1u,unsigned(std::lround(constants.dustGridSizeHeight[3]))),d=cascade?80u:std::max(1u,unsigned(std::lround(constants.presenterPadding[0])));const bool columns=geometric&&!cache;vkCmdDispatch(commands,(w+(columns?7:3))/(columns?8:4),(h+(columns?7:3))/(columns?8:4),columns?1:(d+3)/4);}
        for(const auto &image:{dustNear,dustFar})barrier(commands,image->handle,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
        constants.presenterPadding[1]=cache?1.f:3.f;
    }
    if(constants.godRays>0&&constants.dustSunDirectionValid[3]>.5f&&constants.presenterPadding[1]==3.f){barrier(commands,godRayField->handle,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);auto set=compositeDescriptors(2,constants);fullscreenPass(commands,godRayPass,godRayFramebuffer,godRayPipeline,set,godRayWidth,godRayHeight);barrier(commands,godRayField->handle,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);constants.godRaySourceExternal|=32u;if(!constants.dustVolumeCount)constants.dustRenderEnabled=0;}
    if(constants.dustRenderEnabled){barrier(commands,dustScreen->handle,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);auto set=compositeDescriptors(3,constants);const bool guided=compositeScene&&compositeScene->frameGeneration!=HW_MODERN_FRAME_GENERATION_OFF;
        if(guided)barrier(commands,cloudEffectGuide->handle,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,0,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
        fullscreenPass(commands,guided?dustGuidePass:hdrPass,guided?dustGuideFramebuffer:dustFramebuffer,guided?dustGuidePipeline:dustPipeline,set,dustWidth,dustHeight);
        if(guided){barrier(commands,cloudEffectGuide->handle,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);cloudEffectGuideValid=true;}
        barrier(commands,dustScreen->handle,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);constants.presenterPadding[1]=2.f;}
    evaluateNativeReconstruction(commands,constants);
    recordNativeFrameGeneration(commands,constants);
    auto set=compositeDescriptors(4,constants);fullscreenPass(commands,finalPass,framebuffers[imageIndex],presentPipeline,set,extent.width,extent.height);
}

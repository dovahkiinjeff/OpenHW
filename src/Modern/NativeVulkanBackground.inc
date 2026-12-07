// Imported RM material programs use the same constants, animation and textures
// as DirectX; each owned program includes separately compiled native SPIR-V.
VkDescriptorSetLayout backgroundDescriptors{};
VkPipelineLayout backgroundLayout{};
VkShaderModule backgroundVertex{};
std::map<unsigned,VkShaderModule> backgroundModules;
std::map<std::pair<unsigned,unsigned>,VkPipeline> backgroundPipelines;

VkDeviceSize backgroundStride() {
    const auto alignment=properties.limits.minUniformBufferOffsetAlignment;
    return (sizeof(BackgroundConstants)+alignment-1)&~(alignment-1);
}
void releaseBackgroundPipelines() {
    for(auto &entry:backgroundPipelines)vkDestroyPipeline(device,entry.second,nullptr);
    backgroundPipelines.clear();
}
void shutdownBackgrounds() {
    releaseBackgroundPipelines();
    for(auto &entry:backgroundModules)vkDestroyShaderModule(device,entry.second,nullptr);
    backgroundModules.clear();
    if(backgroundVertex)vkDestroyShaderModule(device,backgroundVertex,nullptr);backgroundVertex={};
    if(backgroundLayout)vkDestroyPipelineLayout(device,backgroundLayout,nullptr);backgroundLayout={};
    if(backgroundDescriptors)vkDestroyDescriptorSetLayout(device,backgroundDescriptors,nullptr);backgroundDescriptors={};
}
VkPipeline backgroundPipeline(unsigned id,unsigned flags) {
    const auto key=std::make_pair(id,flags);auto found=backgroundPipelines.find(key);
    if(found!=backgroundPipelines.end())return found->second;
    if(!id||id>=backgroundPrograms.size()||backgroundPrograms[id].vulkanShader.empty())
        throw std::runtime_error("Imported background has no native Vulkan shader; repair the owned-data import");
    if(!backgroundDescriptors){
        std::array<VkDescriptorSetLayoutBinding,12> bindings{};
        bindings[0]={0,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1,VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
        for(unsigned i=0;i<10;++i)bindings[i+1]={16+i,VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
        bindings[11]={32,VK_DESCRIPTOR_TYPE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo descriptors{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};descriptors.bindingCount=unsigned(bindings.size());descriptors.pBindings=bindings.data();
        check(vkCreateDescriptorSetLayout(device,&descriptors,nullptr,&backgroundDescriptors),"create background descriptor layout");
        VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};layout.setLayoutCount=1;layout.pSetLayouts=&backgroundDescriptors;
        check(vkCreatePipelineLayout(device,&layout,nullptr,&backgroundLayout),"create background pipeline layout");
        backgroundVertex=shader(shaders::BackgroundVS,sizeof(shaders::BackgroundVS));
    }
    auto &pixel=backgroundModules[id];if(!pixel){const auto &code=backgroundPrograms[id].vulkanShader;pixel=shader(reinterpret_cast<const unsigned char*>(code.data()),code.size()*4);}
    VkPipelineShaderStageCreateInfo stages[2]={{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage=VK_SHADER_STAGE_VERTEX_BIT;stages[0].module=backgroundVertex;stages[0].pName="BackgroundVS";
    stages[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;stages[1].module=pixel;stages[1].pName="BackgroundPS";
    VkVertexInputBindingDescription binding{0,sizeof(HWBackgroundVertex),VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attributes[]={{0,0,VK_FORMAT_R32G32B32_SFLOAT,0},{1,0,VK_FORMAT_R32G32B32_SFLOAT,12},
        {2,0,VK_FORMAT_R32G32B32_SFLOAT,24},{3,0,VK_FORMAT_R32G32B32_SFLOAT,36},{4,0,VK_FORMAT_R32G32B32A32_SFLOAT,48},
        {5,0,VK_FORMAT_R32G32_SFLOAT,64},{6,0,VK_FORMAT_R32G32_SFLOAT,72}};
    VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};vertex.vertexBindingDescriptionCount=1;vertex.pVertexBindingDescriptions=&binding;vertex.vertexAttributeDescriptionCount=7;vertex.pVertexAttributeDescriptions=attributes;
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};assembly.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};viewport.viewportCount=viewport.scissorCount=1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};raster.polygonMode=VK_POLYGON_MODE_FILL;raster.lineWidth=1;raster.frontFace=VK_FRONT_FACE_CLOCKWISE;
    raster.cullMode=(flags&12)==4?VK_CULL_MODE_BACK_BIT:(flags&12)==8?VK_CULL_MODE_FRONT_BIT:VK_CULL_MODE_NONE;
    VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};samples.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};depth.depthTestEnable=VK_TRUE;depth.depthWriteEnable=(flags&3)==0;depth.depthCompareOp=VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState attachment{};attachment.blendEnable=(flags&3)!=0;
    attachment.srcColorBlendFactor=((flags&3)==1||(flags&3)==3)?VK_BLEND_FACTOR_SRC_ALPHA:VK_BLEND_FACTOR_ONE;
    attachment.dstColorBlendFactor=(flags&3)==1?VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA:(flags&3)>=2?VK_BLEND_FACTOR_ONE:VK_BLEND_FACTOR_ZERO;
    attachment.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;attachment.dstAlphaBlendFactor=VK_BLEND_FACTOR_ZERO;
    attachment.colorBlendOp=attachment.alphaBlendOp=VK_BLEND_OP_ADD;attachment.colorWriteMask=7; // background never becomes ship coverage
    VkPipelineColorBlendAttachmentState attachments[3]={attachment,{},{}};
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};blend.attachmentCount=3;blend.pAttachments=attachments;
    VkDynamicState states[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};dynamic.dynamicStateCount=2;dynamic.pDynamicStates=states;
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};info.stageCount=2;info.pStages=stages;info.pVertexInputState=&vertex;info.pInputAssemblyState=&assembly;info.pViewportState=&viewport;info.pRasterizationState=&raster;info.pMultisampleState=&samples;info.pDepthStencilState=&depth;info.pColorBlendState=&blend;info.pDynamicState=&dynamic;info.layout=backgroundLayout;info.renderPass=renderPass;
    VkPipeline result{};check(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&info,nullptr,&result),"create native background material pipeline");backgroundPipelines[key]=result;return result;
}
void prepareBackgrounds(Frame &frame) {
    if(gBackgroundVertices.empty())return;
    frame.backgroundVertices.reserve(gBackgroundVertices.size()*sizeof(HWBackgroundVertex),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    memcpy(frame.backgroundVertices.mapped,gBackgroundVertices.data(),gBackgroundVertices.size()*sizeof(HWBackgroundVertex));
    const auto stride=backgroundStride();frame.backgroundConstants.reserve(gBackgroundConstants.size()*stride,VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    for(size_t i=0;i<gBackgroundConstants.size();++i)memcpy(static_cast<char*>(frame.backgroundConstants.mapped)+i*stride,&gBackgroundConstants[i],sizeof(BackgroundConstants));
    for(const auto &command:gCommands)if(command.type==RasterCommand::BackgroundMesh){
        backgroundPipeline(command.backgroundProgram,command.backgroundFlags);
        for(auto name:command.backgroundTextures)frame.retain(texture(name));
    }
}
void recordBackground(Frame &frame,const RasterCommand &command) {
    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};allocate.descriptorPool=frame.descriptors;allocate.descriptorSetCount=1;allocate.pSetLayouts=&backgroundDescriptors;
    VkDescriptorSet descriptors{};check(vkAllocateDescriptorSets(device,&allocate,&descriptors),"allocate native background descriptors");
    VkDescriptorBufferInfo constants{frame.backgroundConstants.handle,command.backgroundParameterIndex*backgroundStride(),sizeof(BackgroundConstants)};
    std::array<VkDescriptorImageInfo,11> images{};std::array<VkWriteDescriptorSet,12> writes{};
    for(unsigned i=0;i<writes.size();++i){auto &w=writes[i];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;w.dstSet=descriptors;w.descriptorCount=1;
        if(i==0){w.dstBinding=0;w.descriptorType=VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;w.pBufferInfo=&constants;}
        else {const unsigned index=i-1;w.dstBinding=i==11?32:16+index;w.descriptorType=i==11?VK_DESCRIPTOR_TYPE_SAMPLER:VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
            if(i==11)images[index].sampler=sampler;else{images[index].imageView=texture(command.backgroundTextures[index])->view;images[index].imageLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;}w.pImageInfo=&images[index];}
    }
    vkUpdateDescriptorSets(device,unsigned(writes.size()),writes.data(),0,nullptr);
    vkCmdBindPipeline(frame.commands,VK_PIPELINE_BIND_POINT_GRAPHICS,backgroundPipeline(command.backgroundProgram,command.backgroundFlags));
    vkCmdBindDescriptorSets(frame.commands,VK_PIPELINE_BIND_POINT_GRAPHICS,backgroundLayout,0,1,&descriptors,0,nullptr);
    VkViewport viewport{0,0,float(extent.width),float(extent.height),0,1};VkRect2D scissor{{0,0},extent};vkCmdSetViewport(frame.commands,0,1,&viewport);vkCmdSetScissor(frame.commands,0,1,&scissor);
    VkDeviceSize offset=command.firstVertex*sizeof(HWBackgroundVertex);vkCmdBindVertexBuffers(frame.commands,0,1,&frame.backgroundVertices.handle,&offset);
    vkCmdDraw(frame.commands,unsigned(command.vertexCount),1,0,0);
}

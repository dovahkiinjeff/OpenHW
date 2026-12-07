bool nativeSlInitialized=false,nativeDlssSupported=false,nativeRrSupported=false;
std::vector<sl::FeatureRequirements> nativeSlRequirements;
unsigned long long nativeDlssDispatches=0,nativeRrDispatches=0;
bool nativeDlssUsed=false,nativeRrUsed=false;
ImagePtr nativeSlSpecularMotion;
bool nativeSlResult(sl::Result result,const char *stage) {
    if(result==sl::Result::eOk)return true;
    HW_DIAG_FPRINTF(stderr,"[Vulkan Streamline] %s failed: %d\n",stage,int(result));return false;
}
void appendExtension(std::vector<const char*> &extensions,const char *name) {
    // Streamline reports both historical alternatives. Vulkan 1.2 uses the
    // core/KHR address feature; EXT and KHR must never be enabled together.
    if(!strcmp(name,VK_EXT_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME))return;
    if(std::none_of(extensions.begin(),extensions.end(),[&](const char *value){return !strcmp(value,name);}))extensions.push_back(name);
}
void initializeNativeStreamline() {
    HW_DIAG_FPRINTF(stderr,"[Vulkan Streamline] Initializing native plugins\n");
    static const sl::Feature features[]={sl::kFeatureDLSS,sl::kFeatureDLSS_RR};
    sl::Preferences preferences{};preferences.showConsole=false;
    preferences.logLevel=HW_ENABLE_DIAGNOSTICS?sl::LogLevel::eDefault:sl::LogLevel::eOff;
    preferences.flags=sl::PreferenceFlags::eUseManualHooking|sl::PreferenceFlags::eDisableCLStateTracking|
        sl::PreferenceFlags::eDisableDebugText|sl::PreferenceFlags::eUseFrameBasedResourceTagging;
    preferences.featuresToLoad=features;preferences.numFeaturesToLoad=2;
    preferences.engine=sl::EngineType::eCustom;preferences.engineVersion="OpenHW";
    preferences.projectId="1f070a4e-e397-49ee-86fc-e9f429326b11";preferences.renderAPI=sl::RenderAPI::eVulkan;
    nativeSlInitialized=nativeSlResult(slInit(preferences),"initialize native Vulkan plugins");
    nativeSlRequirements.clear();
    if(nativeSlInitialized)for(auto feature:features){sl::FeatureRequirements requirements{};
        if(nativeSlResult(slGetFeatureRequirements(feature,requirements),"query native requirements")){
            HW_DIAG_FPRINTF(stderr,"[Vulkan Streamline] Feature %u: %u graphics and %u compute queues required; %u Vulkan 1.2 and %u Vulkan 1.3 features.\n",unsigned(feature),requirements.vkNumGraphicsQueuesRequired,requirements.vkNumComputeQueuesRequired,requirements.vkNumFeatures12,requirements.vkNumFeatures13);
            nativeSlRequirements.push_back(requirements);}}
}
void releaseNativeSlReconstruction() {
    if(nativeSlInitialized){
        if(nativeRrUsed)slFreeResources(sl::kFeatureDLSS_RR,sl::ViewportHandle(0u));
        if(nativeDlssUsed)slFreeResources(sl::kFeatureDLSS,sl::ViewportHandle(0u));
    }
    nativeDlssUsed=nativeRrUsed=false;
    nativeSlSpecularMotion.reset();
}
void shutdownNativeStreamline() {
    releaseNativeSlReconstruction();
    nativeDlssSupported=nativeRrSupported=false;nativeSlRequirements.clear();
    if(nativeSlInitialized)nativeSlResult(slShutdown(),"shutdown native Vulkan plugins");nativeSlInitialized=false;
    if(device)volkLoadDevice(device);
}

template<typename Function> Function *nativeSlFunction(sl::Feature feature,const char *name) {
    void *address=nullptr;if(!nativeSlResult(slGetFeatureFunction(feature,name,address),name))return nullptr;
    return reinterpret_cast<Function*>(address);
}
sl::DLSSMode nativeDlssMode(int mode) {
    switch(mode){case HW_MODERN_AA_DLSS_QUALITY:case HW_MODERN_AA_AUTO_QUALITY:return sl::DLSSMode::eMaxQuality;
    case HW_MODERN_AA_DLSS_BALANCED:return sl::DLSSMode::eBalanced;
    case HW_MODERN_AA_DLSS_PERFORMANCE:return sl::DLSSMode::eMaxPerformance;
    case HW_MODERN_AA_DLSS_ULTRA_PERFORMANCE:return sl::DLSSMode::eUltraPerformance;
    default:return sl::DLSSMode::eDLAA;}
}
bool useNativeDlss(int mode) {
    return nativeDlssSupported&&(mode==HW_MODERN_AA_DLAA||(mode>=HW_MODERN_AA_DLSS_QUALITY&&mode<=HW_MODERN_AA_DLSS_ULTRA_PERFORMANCE)||mode==HW_MODERN_AA_AUTO_QUALITY||mode==HW_MODERN_AA_AUTO_NATIVE);
}
bool nativeDlssSize(int mode,unsigned &w,unsigned &h) {
    sl::DLSSOptions options{};options.mode=nativeDlssMode(mode);options.outputWidth=extent.width;options.outputHeight=extent.height;
    auto query=nativeSlFunction<PFun_slDLSSGetOptimalSettings>(sl::kFeatureDLSS,"slDLSSGetOptimalSettings");
    sl::DLSSOptimalSettings settings{};
    if(!query||!nativeSlResult(query(options,settings),"query render dimensions")||!settings.optimalRenderWidth||!settings.optimalRenderHeight)return false;
    w=settings.optimalRenderWidth;h=settings.optimalRenderHeight;return true;
}
void nativeSlIdentity(sl::float4x4 &m) {m={};m[0].x=m[1].y=m[2].z=m[3].w=1;}
sl::Resource nativeSlImage(const ImagePtr &image,VkFormat format,unsigned width,unsigned height) {
    sl::Resource resource(sl::ResourceType::eTex2d,reinterpret_cast<void*>(image->handle),reinterpret_cast<void*>(image->memory),reinterpret_cast<void*>(image->view),VK_IMAGE_LAYOUT_GENERAL);
    resource.width=width;resource.height=height;resource.nativeFormat=format;resource.mipLevels=resource.arrayLayers=1;
    resource.flags=VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_STORAGE_BIT;return resource;
}
bool evaluateNativeDlss(VkCommandBuffer commands,int mode,float frameDelta) {
    if(!useNativeDlss(mode)||!rayScene)return false;
    unsigned serial=unsigned(nativeDlssDispatches+nativeRrDispatches);sl::FrameToken *frame=nullptr;
    if(!nativeSlResult(slGetNewFrameToken(frame,&serial),"get frame token")||!frame)return false;
    float tanHalf=0;memcpy(&tanHalf,rayScene->constants.data(),4);tanHalf=std::max(.01f,tanHalf);
    sl::Constants constants{};nativeSlIdentity(constants.clipToLensClip);nativeSlIdentity(constants.clipToPrevClip);nativeSlIdentity(constants.prevClipToClip);
    const float aspect=float(extent.width)/extent.height,nearPlane=.05f,farPlane=500000.f;
    constants.cameraViewToClip={};constants.cameraViewToClip[0].x=1/(tanHalf*aspect);constants.cameraViewToClip[1].y=1/tanHalf;
    constants.cameraViewToClip[2].z=farPlane/(farPlane-nearPlane);constants.cameraViewToClip[2].w=1;constants.cameraViewToClip[3].z=-nearPlane*farPlane/(farPlane-nearPlane);
    constants.clipToCameraView={};constants.clipToCameraView[0].x=tanHalf*aspect;constants.clipToCameraView[1].y=tanHalf;
    constants.clipToCameraView[2].w=1/constants.cameraViewToClip[3].z;constants.clipToCameraView[3].z=1;constants.clipToCameraView[3].w=-constants.cameraViewToClip[2].z/constants.cameraViewToClip[3].z;
    // Shared DXR rays shift the top-down sample position. Streamline expects
    // the equivalent displacement of the projected geometry.
    constants.jitterOffset={compositeScene?-compositeScene->jitterX:0,compositeScene?-compositeScene->jitterY:0};
    constants.mvecScale={1.f/rayWidth,1.f/rayHeight};constants.cameraPinholeOffset={0,0};constants.cameraPos={0,0,0};
    constants.cameraUp={0,1,0};constants.cameraRight={1,0,0};constants.cameraFwd={0,0,1};constants.cameraNear=nearPlane;constants.cameraFar=farPlane;
    constants.cameraFOV=2*std::atan(tanHalf);constants.cameraAspectRatio=aspect;constants.depthInverted=sl::Boolean::eFalse;
    constants.cameraMotionIncluded=sl::Boolean::eTrue;constants.motionVectors3D=sl::Boolean::eFalse;constants.reset=rayScene->historyReset?sl::Boolean::eTrue:sl::Boolean::eFalse;
    constants.orthographicProjection=constants.motionVectorsDilated=constants.motionVectorsJittered=sl::Boolean::eFalse;
    const sl::ViewportHandle viewport(0u);if(!nativeSlResult(slSetConstants(constants,*frame,viewport),"set reconstruction constants"))return false;
    sl::DLSSOptions options{};options.mode=nativeDlssMode(mode);options.outputWidth=extent.width;options.outputHeight=extent.height;
    options.colorBuffersHDR=options.useAutoExposure=options.alphaUpscalingEnabled=sl::Boolean::eFalse;
    options.dlaaPreset=options.qualityPreset=options.balancedPreset=sl::DLSSPreset::ePresetK;options.performancePreset=sl::DLSSPreset::ePresetM;options.ultraPerformancePreset=sl::DLSSPreset::ePresetL;
    auto setOptions=nativeSlFunction<PFun_slDLSSSetOptions>(sl::kFeatureDLSS,"slDLSSSetOptions");
    if(!setOptions||!nativeSlResult(setOptions(viewport,options),"set DLSS options"))return false;nativeDlssUsed=true;
    bool rr=nativeRrSupported&&compositeScene&&compositeScene->rayReconstruction;
    if(rr){sl::DLSSDOptions rrOptions{};rrOptions.mode=options.mode;rrOptions.outputWidth=extent.width;rrOptions.outputHeight=extent.height;
        rrOptions.preExposure=rrOptions.exposureScale=1;rrOptions.normalRoughnessMode=sl::DLSSDNormalRoughnessMode::ePacked;
        nativeSlIdentity(rrOptions.worldToCameraView);nativeSlIdentity(rrOptions.cameraViewToWorld);
        rrOptions.dlaaPreset=rrOptions.qualityPreset=rrOptions.balancedPreset=rrOptions.performancePreset=rrOptions.ultraPerformancePreset=sl::DLSSDPreset::ePresetE;
        auto setRrOptions=nativeSlFunction<PFun_slDLSSDSetOptions>(sl::kFeatureDLSS_RR,"slDLSSDSetOptions");
        rr=setRrOptions&&nativeSlResult(setRrOptions(viewport,rrOptions),"set ray reconstruction options");nativeRrUsed|=rr;
    }
    barrier(commands,sceneInput->handle,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
    for(unsigned i:{2u,3u,5u,6u,7u})barrier(commands,rayImages[i]->handle,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
    if(rr){
        barrier(commands,rayImages[3]->handle,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT);
        barrier(commands,nativeSlSpecularMotion->handle,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,VK_ACCESS_TRANSFER_WRITE_BIT);
        VkImageCopy copy{};copy.srcSubresource=copy.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.extent={rayWidth,rayHeight,1};
        vkCmdCopyImage(commands,rayImages[3]->handle,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,nativeSlSpecularMotion->handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);
        barrier(commands,rayImages[3]->handle,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_TRANSFER_READ_BIT,VK_ACCESS_SHADER_READ_BIT);
        barrier(commands,nativeSlSpecularMotion->handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
    }
    sl::Resource resources[]={nativeSlImage(sceneInput,VK_FORMAT_R16G16B16A16_SFLOAT,sceneInputWidth,sceneInputHeight),nativeSlImage(resolvedScene,VK_FORMAT_R16G16B16A16_SFLOAT,extent.width,extent.height),
        nativeSlImage(rayImages[2],VK_FORMAT_R32_SFLOAT,rayWidth,rayHeight),nativeSlImage(rayImages[3],VK_FORMAT_R16G16_SFLOAT,rayWidth,rayHeight),
        nativeSlImage(rayImages[5],VK_FORMAT_R16G16B16A16_SFLOAT,rayWidth,rayHeight),nativeSlImage(rayImages[6],VK_FORMAT_R16G16B16A16_SFLOAT,rayWidth,rayHeight),nativeSlImage(rayImages[7],VK_FORMAT_R16G16B16A16_SFLOAT,rayWidth,rayHeight)};
    sl::Extent inputExtent{0,0,sceneInputWidth,sceneInputHeight},outputExtent{0,0,extent.width,extent.height};
    const sl::BufferType semantics[]={sl::kBufferTypeScalingInputColor,sl::kBufferTypeScalingOutputColor,sl::kBufferTypeDepth,sl::kBufferTypeMotionVectors,sl::kBufferTypeAlbedo,sl::kBufferTypeSpecularAlbedo,sl::kBufferTypeNormalRoughness};
    std::vector<sl::ResourceTag> tags;for(unsigned i=0;i<(rr?7u:4u);++i)tags.emplace_back(&resources[i],semantics[i],sl::ResourceLifecycle::eValidUntilEvaluate,i==1?&outputExtent:&inputExtent);
    sl::Resource specularMotion;
    if(rr){specularMotion=nativeSlImage(nativeSlSpecularMotion,VK_FORMAT_R16G16_SFLOAT,rayWidth,rayHeight);tags.emplace_back(&specularMotion,sl::kBufferTypeSpecularMotionVectors,sl::ResourceLifecycle::eValidUntilEvaluate,&inputExtent);}
    auto result=slSetTagForFrame(*frame,viewport,tags.data(),unsigned(tags.size()),reinterpret_cast<sl::CommandBuffer*>(commands));
    if(result==sl::Result::eOk){const sl::BaseStructure *inputs[]={&viewport};result=slEvaluateFeature(rr?sl::kFeatureDLSS_RR:sl::kFeatureDLSS,*frame,inputs,1,reinterpret_cast<sl::CommandBuffer*>(commands));}
    barrier(commands,sceneInput->handle,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_SHADER_READ_BIT);
    if(!nativeSlResult(result,"evaluate native reconstruction"))return false;
    if(rr)++nativeRrDispatches;else ++nativeDlssDispatches;return true;
}
void setNativeStreamlineDevice() {
    if(!nativeSlInitialized)return;
    sl::VulkanInfo info{};info.device=device;info.instance=instance;info.physicalDevice=physical;
    info.computeQueueFamily=info.graphicsQueueFamily=family;
    info.computeQueueIndex=info.graphicsQueueIndex=0;
    if(!nativeSlResult(slSetVulkanInfo(info),"set native device"))return;
    const auto module=GetModuleHandleW(L"sl.interposer.dll");
    const auto proxy=reinterpret_cast<PFN_vkGetDeviceProcAddr>(GetProcAddress(module,"vkGetDeviceProcAddr"));
    if(!proxy)throw std::runtime_error("Streamline native Vulkan presentation hooks are missing");
    // These proxies invoke Streamline's common Present bookkeeping and resource
    // collection even when AMD owns the outer interpolation swapchain.
    hw_vkCreateSwapchainKHR=reinterpret_cast<PFN_vkCreateSwapchainKHR>(proxy(device,"vkCreateSwapchainKHR"));
    hw_vkDestroySwapchainKHR=reinterpret_cast<PFN_vkDestroySwapchainKHR>(proxy(device,"vkDestroySwapchainKHR"));
    hw_vkGetSwapchainImagesKHR=reinterpret_cast<PFN_vkGetSwapchainImagesKHR>(proxy(device,"vkGetSwapchainImagesKHR"));
    hw_vkAcquireNextImageKHR=reinterpret_cast<PFN_vkAcquireNextImageKHR>(proxy(device,"vkAcquireNextImageKHR"));
    hw_vkQueuePresentKHR=reinterpret_cast<PFN_vkQueuePresentKHR>(proxy(device,"vkQueuePresentKHR"));
    hw_vkDeviceWaitIdle=reinterpret_cast<PFN_vkDeviceWaitIdle>(proxy(device,"vkDeviceWaitIdle"));
    sl::AdapterInfo adapter{};adapter.vkPhysicalDevice=physical;
    nativeDlssSupported=slIsFeatureSupported(sl::kFeatureDLSS,adapter)==sl::Result::eOk;
    nativeRrSupported=slIsFeatureSupported(sl::kFeatureDLSS_RR,adapter)==sl::Result::eOk;
    HW_DIAG_FPRINTF(stderr,"[Vulkan Streamline] DLSS supported=%d, Ray Reconstruction supported=%d\n",nativeDlssSupported,nativeRrSupported);
}

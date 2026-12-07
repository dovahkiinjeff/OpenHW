// Signed native Vulkan FidelityFX runtimes are loaded independently from the
// DirectX loader: both SDKs export the same C entry-point names.
HMODULE fidelityModule{};
ffxFunctions fidelity{};
ffxContext fidelityUpscale{},fidelityFrames{};
IFrameInterpolationSwapChainVK *fidelitySwap{};
bool fidelityUpscaleReady=false,fidelityGenerationEnabled=false,fidelityGenerationPrepared=false;
unsigned fidelityDisplayWidth=0,fidelityDisplayHeight=0;
int reconstructionMode=0;
int nativeResolvedAA=HW_MODERN_AA_OFF;
bool nativeReconstructionActive=false,nativePendingReconstruction=false,nativeGenerationFailed=false;
int previousGenerationRequest=HW_MODERN_FRAME_GENERATION_OFF;
const char *nativeGenerationFailure="Native frame generation failed.";
unsigned long long generatedCallbacks=0,nativePresentCount=0,fidelityUpscaleDispatches=0;
std::chrono::steady_clock::time_point previousNativeFrame{};
float nativeFrameDelta=16.6667f;
unsigned long long nativeFrameSerial=0;
ImagePtr hudlessFrame[3];
VkFramebuffer hudlessFramebuffer[3]{};
VkRenderPass hudlessPass{};
VkPipeline hudlessPipeline{};
std::mutex nativeQueueMutex;
VkResult submitNativeQueue(uint32_t count,const VkSubmitInfo *submits,VkFence fence) {
    std::lock_guard<std::mutex> lock(nativeQueueMutex);return vkQueueSubmit(queue,count,submits,fence);
}
bool loadFidelity() {
    if(fidelityModule)return fidelity.CreateContext&&fidelity.Dispatch;
    wchar_t path[32768]{};const auto length=GetModuleFileNameW(nullptr,path,_countof(path));if(!length||length>=_countof(path))return false;
    auto filename=std::filesystem::path(path).parent_path()/L"amd_fidelityfx_loader_vk.dll";
    fidelityModule=LoadLibraryExW(filename.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if(!fidelityModule)return false;ffxLoadFunctions(&fidelity,fidelityModule);
    return fidelity.CreateContext&&fidelity.DestroyContext&&fidelity.Configure&&fidelity.Query&&fidelity.Dispatch;
}
bool fidelityResult(ffxReturnCode_t result,const char *stage) {
    if(result==FFX_API_RETURN_OK)return true;
    HW_DIAG_FPRINTF(stderr,"[Vulkan FidelityFX] %s failed: %u\n",stage,result);return false;
}
void fidelityMessage(unsigned,const wchar_t *message){HW_DIAG_FPRINTF(stderr,"[Vulkan FidelityFX] %ls\n",message);}
VKAPI_ATTR VkResult VKAPI_CALL createFidelityShaderModule(VkDevice gpu,const VkShaderModuleCreateInfo *info,const VkAllocationCallbacks *allocator,VkShaderModule *module) {
    const auto legalized=legalizeFidelityImageWrites(info->pCode,info->codeSize/4);
    if(legalized.empty())return vkCreateShaderModule(gpu,info,allocator,module);
    auto adjusted=*info;adjusted.pCode=legalized.data();adjusted.codeSize=legalized.size()*4;
    return vkCreateShaderModule(gpu,&adjusted,allocator,module);
}
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL fidelityDeviceProc(VkDevice gpu,const char *name) {
    if(!strcmp(name,"vkCreateShaderModule"))return reinterpret_cast<PFN_vkVoidFunction>(createFidelityShaderModule);
    return vkGetDeviceProcAddr(gpu,name);
}
ffxCreateBackendVKDesc fidelityBackend() {
    ffxCreateBackendVKDesc backend{};backend.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;backend.deviceContext={device,physical,fidelityDeviceProc};return backend;
}
FfxApiResource fidelityImage(const ImagePtr &image,VkFormat fmt,unsigned w,unsigned h,unsigned state,unsigned usage=FFX_API_RESOURCE_USAGE_READ_ONLY) {
    FfxApiResourceDescription description{};description.type=FFX_API_RESOURCE_TYPE_TEXTURE2D;description.format=ffxApiGetSurfaceFormatVK(fmt);description.width=w;description.height=h;description.depth=1;description.mipCount=1;description.usage=usage;
    return ffxApiGetResourceVK(reinterpret_cast<void*>(image->handle),description,state);
}
float reconstructionRatio(int mode) {
    switch(mode){case HW_MODERN_AA_DLSS_QUALITY:case HW_MODERN_AA_AUTO_QUALITY:case HW_MODERN_AA_FSR_QUALITY:case HW_MODERN_AA_XESS_QUALITY:return 1.5f;
    case HW_MODERN_AA_DLSS_BALANCED:case HW_MODERN_AA_FSR_BALANCED:case HW_MODERN_AA_XESS_BALANCED:return 1.7f;
    case HW_MODERN_AA_DLSS_PERFORMANCE:case HW_MODERN_AA_FSR_PERFORMANCE:case HW_MODERN_AA_XESS_PERFORMANCE:return 2.f;
    case HW_MODERN_AA_DLSS_ULTRA_PERFORMANCE:case HW_MODERN_AA_FSR_ULTRA_PERFORMANCE:case HW_MODERN_AA_XESS_ULTRA_PERFORMANCE:return 3.f;default:return 1.f;}
}
void releaseNativeReconstruction() {
    releaseNativeSlReconstruction();
    releaseNativeXess();
    if(fidelityUpscale&&fidelity.DestroyContext)fidelityResult(fidelity.DestroyContext(&fidelityUpscale,nullptr),"destroy upscale context");fidelityUpscale={};fidelityUpscaleReady=false;fidelityDisplayWidth=fidelityDisplayHeight=0;
}
void prepareNativeReconstruction() {
    const int requested=compositeScene?compositeScene->antiAliasing:0;
    if(requested==reconstructionMode&&fidelityDisplayWidth==extent.width&&fidelityDisplayHeight==extent.height)return;
    check(vkDeviceWaitIdle(device),"change reconstruction mode");releaseNativeReconstruction();reconstructionMode=requested;fidelityDisplayWidth=extent.width;fidelityDisplayHeight=extent.height;
    nativeResolvedAA=requested==HW_MODERN_AA_OFF?HW_MODERN_AA_OFF:HW_MODERN_AA_FXAA;
    const float ratio=reconstructionRatio(requested);reconstructionWidth=std::max(1u,unsigned(std::lround(extent.width/ratio)));reconstructionHeight=std::max(1u,unsigned(std::lround(extent.height/ratio)));
    if(useNativeDlss(requested)){
        nativeResolvedAA=requested==HW_MODERN_AA_AUTO_QUALITY?HW_MODERN_AA_DLSS_QUALITY:requested==HW_MODERN_AA_AUTO_NATIVE?HW_MODERN_AA_DLAA:requested;
        nativeDlssSize(requested,reconstructionWidth,reconstructionHeight);
        nativeSlSpecularMotion=createImage(reconstructionWidth,reconstructionHeight,1,VK_FORMAT_R16G16_SFLOAT,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_IMAGE_ASPECT_COLOR_BIT);return;
    }
    if(useNativeXess(requested)&&prepareNativeXess(requested,reconstructionWidth,reconstructionHeight)){
        nativeResolvedAA=requested==HW_MODERN_AA_AUTO_QUALITY?HW_MODERN_AA_XESS_QUALITY:requested==HW_MODERN_AA_AUTO_NATIVE?HW_MODERN_AA_XESS_AA:requested;return;
    }
    if(requested==HW_MODERN_AA_OFF||requested==HW_MODERN_AA_FXAA||!nativeFidelitySupported||!loadFidelity()){reconstructionWidth=extent.width;reconstructionHeight=extent.height;return;}
    auto backend=fidelityBackend();ffxCreateContextDescUpscale create{};create.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;create.header.pNext=&backend.header;create.maxRenderSize={extent.width,extent.height};create.maxUpscaleSize={extent.width,extent.height};create.flags=FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE;create.fpMessage=fidelityMessage;
    ffxCreateContextDescUpscaleVersion version{};version.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;version.version=FFX_UPSCALER_VERSION;backend.header.pNext=&version.header;
    fidelityUpscaleReady=fidelityResult(fidelity.CreateContext(&fidelityUpscale,&create.header,nullptr),"create native upscale context");
    if(fidelityUpscaleReady){
        if(requested>=HW_MODERN_AA_FSR_NATIVE&&requested<=HW_MODERN_AA_FSR_ULTRA_PERFORMANCE)nativeResolvedAA=requested;
        else if(requested>=HW_MODERN_AA_DLSS_QUALITY&&requested<=HW_MODERN_AA_DLSS_ULTRA_PERFORMANCE)nativeResolvedAA=HW_MODERN_AA_FSR_QUALITY+requested-HW_MODERN_AA_DLSS_QUALITY;
        else if(requested>=HW_MODERN_AA_XESS_QUALITY&&requested<=HW_MODERN_AA_XESS_ULTRA_PERFORMANCE)nativeResolvedAA=HW_MODERN_AA_FSR_QUALITY+requested-HW_MODERN_AA_XESS_QUALITY;
        else nativeResolvedAA=requested==HW_MODERN_AA_AUTO_QUALITY?HW_MODERN_AA_FSR_QUALITY:HW_MODERN_AA_FSR_NATIVE;
    }
    if(fidelityUpscaleReady){fidelityDisplayWidth=extent.width;fidelityDisplayHeight=extent.height;}
    else {reconstructionWidth=extent.width;reconstructionHeight=extent.height;}
}
void resizeReconstructionTargets() {
    prepareNativeReconstruction();
    // Target dimensions follow the requested reconstruction mode, while the
    // legacy raster recorder remains at display resolution for UI precision.
    if(sceneInputWidth==reconstructionWidth&&sceneInputHeight==reconstructionHeight&&resolvedScene)return;
    check(vkDeviceWaitIdle(device),"resize native reconstruction targets");
    if(sceneFramebuffer)vkDestroyFramebuffer(device,sceneFramebuffer,nullptr);sceneFramebuffer={};sceneInput.reset();resolvedScene.reset();
    sceneInputWidth=reconstructionWidth;sceneInputHeight=reconstructionHeight;
    const auto usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    sceneInput=createImage(sceneInputWidth,sceneInputHeight,1,VK_FORMAT_R16G16B16A16_SFLOAT,usage,VK_IMAGE_ASPECT_COLOR_BIT);sceneFramebuffer=framebuffer(hdrPass,&sceneInput->view,1,sceneInputWidth,sceneInputHeight);
    resolvedScene=createImage(extent.width,extent.height,1,VK_FORMAT_R16G16B16A16_SFLOAT,usage,VK_IMAGE_ASPECT_COLOR_BIT);resolvedInitialized=false;
}
bool evaluateNativeReconstruction(VkCommandBuffer commands,NativePresenterConstants &constants) {
    if((!fidelityUpscaleReady&&!useNativeDlss(reconstructionMode)&&!nativeXessReady)||!rayOutputValid)return false;
    barrier(commands,sceneInput->handle,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    auto prepass=constants;prepass.scenePrepass=1;prepass.antiAliasingMode=0;prepass.streamlineResolvedScene=0;
    prepass.godRayCenter[0]=compositeScene?compositeScene->jitterX/sceneInputWidth:0;prepass.godRayCenter[1]=compositeScene?-compositeScene->jitterY/sceneInputHeight:0;
    auto descriptors=compositeDescriptors(5,prepass);fullscreenPass(commands,hdrPass,sceneFramebuffer,scenePipeline,descriptors,sceneInputWidth,sceneInputHeight);
    barrier(commands,sceneInput->handle,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
    barrier(commands,resolvedScene->handle,resolvedInitialized?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,resolvedInitialized?VK_ACCESS_SHADER_READ_BIT:0,VK_ACCESS_SHADER_WRITE_BIT);
    if(useNativeDlss(reconstructionMode)){
        const bool success=evaluateNativeDlss(commands,reconstructionMode,nativeFrameDelta);
        barrier(commands,resolvedScene->handle,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);resolvedInitialized=true;
        if(success){nativePendingReconstruction=true;constants.streamlineResolvedScene=1;constants.antiAliasingMode=unsigned(nativeResolvedAA);}return success;
    }
    if(nativeXessReady){
        const bool success=evaluateNativeXess(commands);
        barrier(commands,resolvedScene->handle,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);resolvedInitialized=true;
        if(success){nativePendingReconstruction=true;constants.streamlineResolvedScene=1;constants.antiAliasingMode=unsigned(nativeResolvedAA);}return success;
    }
    for(unsigned i:{2u,3u})barrier(commands,rayImages[i]->handle,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
    ffxDispatchDescUpscale dispatch{};dispatch.header.type=FFX_API_DISPATCH_DESC_TYPE_UPSCALE;dispatch.commandList=commands;
    dispatch.jitterOffset={compositeScene?-compositeScene->jitterX:0,compositeScene?-compositeScene->jitterY:0};dispatch.flags=FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB;
    dispatch.color=fidelityImage(sceneInput,VK_FORMAT_R16G16B16A16_SFLOAT,sceneInputWidth,sceneInputHeight,FFX_API_RESOURCE_STATE_COMPUTE_READ);
    dispatch.depth=fidelityImage(rayImages[2],VK_FORMAT_R32_SFLOAT,rayWidth,rayHeight,FFX_API_RESOURCE_STATE_COMPUTE_READ);
    dispatch.motionVectors=fidelityImage(rayImages[3],VK_FORMAT_R16G16_SFLOAT,rayWidth,rayHeight,FFX_API_RESOURCE_STATE_COMPUTE_READ);
    dispatch.output=fidelityImage(resolvedScene,VK_FORMAT_R16G16B16A16_SFLOAT,extent.width,extent.height,FFX_API_RESOURCE_STATE_UNORDERED_ACCESS,FFX_API_RESOURCE_USAGE_UAV);
    dispatch.renderSize={sceneInputWidth,sceneInputHeight};dispatch.upscaleSize={extent.width,extent.height};dispatch.motionVectorScale={1,1};dispatch.frameTimeDelta=nativeFrameDelta;dispatch.preExposure=1;dispatch.reset=rayScene->historyReset;dispatch.cameraNear=.05f;dispatch.cameraFar=500000;float tanHalf=0;memcpy(&tanHalf,rayScene->constants.data(),4);dispatch.cameraFovAngleVertical=2*std::atan(tanHalf);dispatch.viewSpaceToMetersFactor=1;
    const bool success=fidelityResult(fidelity.Dispatch(&fidelityUpscale,&dispatch.header),"dispatch native upscale");
    for(unsigned i:{2u,3u})barrier(commands,rayImages[i]->handle,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
    barrier(commands,resolvedScene->handle,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);resolvedInitialized=true;
    if(success){nativePendingReconstruction=true;++fidelityUpscaleDispatches;constants.streamlineResolvedScene=1;constants.antiAliasingMode=unsigned(nativeResolvedAA);}return success;
}

bool usingFidelitySwapchain(){return fidelitySwap!=nullptr;}
void waitFidelityPresents() {
    if(!fidelitySwap)return;
    fidelitySwap->waitForPresents();
}
void disableNativeFrameGeneration() {
    fidelityGenerationPrepared=false;
    if(fidelityFrames&&fidelityGenerationEnabled){ffxConfigureDescFrameGeneration config{};config.header.type=FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;config.swapChain=reinterpret_cast<void*>(swapchain);config.frameGenerationEnabled=false;fidelityResult(fidelity.Configure(&fidelityFrames,&config.header),"disable frame generation");}
    fidelityGenerationEnabled=false;waitFidelityPresents();
}
void releaseNativeFrameGeneration() {
    disableNativeFrameGeneration();
    if(fidelityFrames)fidelityResult(fidelity.DestroyContext(&fidelityFrames,nullptr),"destroy frame generation");fidelityFrames={};
    for(auto &fb:hudlessFramebuffer){if(fb)vkDestroyFramebuffer(device,fb,nullptr);fb={};}for(auto &image:hudlessFrame)image.reset();
    if(hudlessPipeline)vkDestroyPipeline(device,hudlessPipeline,nullptr);hudlessPipeline={};if(hudlessPass)vkDestroyRenderPass(device,hudlessPass,nullptr);hudlessPass={};
    nativeGenerationFailed=false;
}
bool createFidelitySwapchain(const VkSwapchainCreateInfoKHR &info) {
    if(!nativeFidelitySupported||!loadFidelity()||!nativeQueues.interpolation)return false;
    VkFrameInterpolationInfoFFX interpolation{};
    interpolation.physicalDevice=physical;interpolation.device=device;
    interpolation.gameQueue={queue,family,submitNativeQueue};
    interpolation.asyncComputeQueue={nativeAsyncQueue,nativeQueues.async.family,nullptr};
    interpolation.presentQueue={nativePresentQueue,nativeQueues.present.family,nullptr};
    interpolation.imageAcquireQueue={nativeAcquireQueue,nativeQueues.acquire.family,nullptr};
    auto host=std::make_unique<FrameInterpolationSwapChainVK>();
    const auto result=host->init(&info,&interpolation);
    if(result!=VK_SUCCESS){host->destroySwapchain(device,nullptr);return false;}
    fidelitySwap=host.release();swapchain=reinterpret_cast<VkSwapchainKHR>(fidelitySwap);
    return true;
}

void destroyFidelitySwapchain() {
    if(!fidelitySwap)return;
    releaseNativeFrameGeneration();waitFidelityPresents();
    fidelitySwap->destroySwapchain(device,nullptr);delete fidelitySwap;
    fidelitySwap=nullptr;swapchain={};
}
VkResult nativeSwapchainImages(uint32_t *count,VkImage *images) {
    return fidelitySwap?fidelitySwap->getSwapchainImages(device,count,images):vkGetSwapchainImagesKHR(device,swapchain,count,images);
}
VkResult nativeAcquireImage(VkSemaphore semaphore,uint32_t *index) {
    return fidelitySwap?fidelitySwap->acquireNextImage(device,swapchain,UINT64_MAX,semaphore,VK_NULL_HANDLE,index):vkAcquireNextImageKHR(device,swapchain,UINT64_MAX,semaphore,VK_NULL_HANDLE,index);
}
VkResult nativePresent(const VkPresentInfoKHR *info) {
    const auto result=fidelitySwap?fidelitySwap->queuePresent(queue,info):vkQueuePresentKHR(queue,info);
    // The native SDK owns its pacing queues. Drain generated consumers before
    // the next frame may overwrite shared ray/depth/motion inputs.
    if(fidelityGenerationEnabled)waitFidelityPresents();
    if(fidelitySwap)nativePresentCount=fidelitySwap->getLastPresentCount();
    else if(result==VK_SUCCESS||result==VK_SUBOPTIMAL_KHR)++nativePresentCount;
    return result;
}
ffxReturnCode_t generateNativeFrame(ffxDispatchDescFrameGeneration *params,void*) {
    if(!params||!fidelityFrames||!fidelityGenerationPrepared)return FFX_API_RETURN_ERROR_PARAMETER;
    const auto result=fidelity.Dispatch(&fidelityFrames,&params->header);if(result==FFX_API_RETURN_OK)++generatedCallbacks;else fidelityResult(result,"dispatch interpolated frame");return result;
}
bool ensureNativeFrameGeneration() {
    if(fidelityFrames)return true;if(!fidelitySwap)return false;
    auto backend=fidelityBackend();ffxCreateContextDescFrameGenerationVersion version{};version.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION;version.version=FFX_FRAMEGENERATION_VERSION;backend.header.pNext=&version.header;
    ffxCreateContextDescFrameGeneration create{};create.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;create.header.pNext=&backend.header;create.displaySize={extent.width,extent.height};create.maxRenderSize={extent.width,extent.height};create.backBufferFormat=ffxApiGetSurfaceFormatVK(format);
    if(!fidelityResult(fidelity.CreateContext(&fidelityFrames,&create.header,nullptr),"create native frame generation context")){fidelityFrames={};nativeGenerationFailed=true;nativeGenerationFailure="Native FSR frame-generation context creation failed.";return false;}
    hudlessPass=colorPass(format,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);hudlessPipeline=fullscreenPipeline(hudlessPass,presentPS,"PresentPS");
    for(unsigned i=0;i<3;++i){hudlessFrame[i]=createImage(extent.width,extent.height,1,format,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT,VK_IMAGE_ASPECT_COLOR_BIT);hudlessFramebuffer[i]=framebuffer(hudlessPass,&hudlessFrame[i]->view,1,extent.width,extent.height);}
    return true;
}
void recordNativeFrameGeneration(VkCommandBuffer commands,const NativePresenterConstants &constants) {
    const int requested=compositeScene?compositeScene->frameGeneration:HW_MODERN_FRAME_GENERATION_OFF;
    if(requested!=previousGenerationRequest){disableNativeFrameGeneration();nativeGenerationFailed=false;previousGenerationRequest=requested;}
    if(nativeGenerationFailed)return;
    const bool wanted=requested==HW_MODERN_FRAME_GENERATION_AUTO_2X||requested==HW_MODERN_FRAME_GENERATION_FSR_2X;
    if(!wanted||!rayOutputValid||!constants.sceneCompositeEnabled){if(fidelityGenerationEnabled)disableNativeFrameGeneration();return;}
    if(!ensureNativeFrameGeneration())return;
    if(!recordNativeEffectGuides(commands,nativeFrameSerial)){if(fidelityGenerationEnabled)disableNativeFrameGeneration();return;}
    barrier(commands,hudlessFrame[frameIndex]->handle,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    auto hudless=constants;hudless.scenePrepass=2;auto descriptors=compositeDescriptors(6,hudless);fullscreenPass(commands,hudlessPass,hudlessFramebuffer[frameIndex],hudlessPipeline,descriptors,extent.width,extent.height);
    barrier(commands,hudlessFrame[frameIndex]->handle,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
    ffxDispatchDescFrameGenerationPrepare prepare{};prepare.header.type=FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE;prepare.commandList=commands;prepare.frameID=nativeFrameSerial;prepare.renderSize={rayWidth,rayHeight};prepare.motionVectorScale={1,1};prepare.frameTimeDelta=nativeFrameDelta;prepare.cameraNear=.05f;prepare.cameraFar=500000;float tanHalf=0;memcpy(&tanHalf,rayScene->constants.data(),4);prepare.cameraFovAngleVertical=2*std::atan(tanHalf);prepare.viewSpaceToMetersFactor=1;
    prepare.jitterOffset={compositeScene?-compositeScene->jitterX:0,compositeScene?-compositeScene->jitterY:0};
    const auto &guides=effectFlights[frameIndex];
    prepare.depth=fidelityImage(guides.depth,VK_FORMAT_R32_SFLOAT,rayWidth,rayHeight,FFX_API_RESOURCE_STATE_COMPUTE_READ);prepare.motionVectors=fidelityImage(guides.motion,VK_FORMAT_R16G16_SFLOAT,rayWidth,rayHeight,FFX_API_RESOURCE_STATE_COMPUTE_READ);
    fidelityGenerationPrepared=fidelityResult(fidelity.Dispatch(&fidelityFrames,&prepare.header),"prepare native frame interpolation");
    if(!fidelityGenerationPrepared){disableNativeFrameGeneration();nativeGenerationFailed=true;nativeGenerationFailure="Native FSR guide preparation failed.";return;}
    ffxConfigureDescFrameGeneration config{};config.header.type=FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;config.swapChain=reinterpret_cast<void*>(swapchain);config.frameGenerationCallback=generateNativeFrame;config.frameGenerationEnabled=true;config.allowAsyncWorkloads=false;config.HUDLessColor=fidelityImage(hudlessFrame[frameIndex],format,extent.width,extent.height,FFX_API_RESOURCE_STATE_COMPUTE_READ);config.generationRect={0,0,int(extent.width),int(extent.height)};config.frameID=nativeFrameSerial;
    fidelityGenerationEnabled=fidelityResult(fidelity.Configure(&fidelityFrames,&config.header),"enable native interpolation");
    if(!fidelityGenerationEnabled){nativeGenerationFailed=true;nativeGenerationFailure="Native FSR frame-generation configuration failed.";}
}

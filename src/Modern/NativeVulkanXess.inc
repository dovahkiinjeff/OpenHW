HMODULE nativeXessModule{};
xess_context_handle_t nativeXessContext{};
bool nativeXessSupported=false,nativeXessReady=false;
unsigned long long nativeXessDispatches=0;
struct NativeXessFunctions {
    decltype(&xessVKGetRequiredInstanceExtensions) instanceExtensions{};
    decltype(&xessVKGetRequiredDeviceExtensions) deviceExtensions{};
    decltype(&xessVKGetRequiredDeviceFeatures) deviceFeatures{};
    decltype(&xessVKCreateContext) create{};
    decltype(&xessVKInit) initialize{};
    decltype(&xessVKExecute) execute{};
    decltype(&xessGetInputResolution) dimensions{};
    decltype(&xessDestroyContext) destroy{};
} nativeXess;
bool nativeXessResult(xess_result_t result,const char *stage) {
    if(result>=XESS_RESULT_SUCCESS)return true;
    HW_DIAG_FPRINTF(stderr,"[Vulkan XeSS] %s failed: %d\n",stage,int(result));return false;
}
void initializeNativeXess(std::vector<const char*> &extensions) {
    wchar_t executable[32768]{};const auto length=GetModuleFileNameW(nullptr,executable,_countof(executable));
    if(!length||length>=_countof(executable))return;
    const auto path=std::filesystem::path(executable).parent_path()/L"libxess.dll";
    nativeXessModule=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if(!nativeXessModule)return;
    auto function=[&](const char *name){const auto address=GetProcAddress(nativeXessModule,name);if(!address)throw std::runtime_error(std::string("Native XeSS runtime is missing ")+name);return address;};
    nativeXess.instanceExtensions=reinterpret_cast<decltype(nativeXess.instanceExtensions)>(function("xessVKGetRequiredInstanceExtensions"));
    nativeXess.deviceExtensions=reinterpret_cast<decltype(nativeXess.deviceExtensions)>(function("xessVKGetRequiredDeviceExtensions"));
    nativeXess.deviceFeatures=reinterpret_cast<decltype(nativeXess.deviceFeatures)>(function("xessVKGetRequiredDeviceFeatures"));
    nativeXess.create=reinterpret_cast<decltype(nativeXess.create)>(function("xessVKCreateContext"));
    nativeXess.initialize=reinterpret_cast<decltype(nativeXess.initialize)>(function("xessVKInit"));
    nativeXess.execute=reinterpret_cast<decltype(nativeXess.execute)>(function("xessVKExecute"));
    nativeXess.dimensions=reinterpret_cast<decltype(nativeXess.dimensions)>(function("xessGetInputResolution"));
    nativeXess.destroy=reinterpret_cast<decltype(nativeXess.destroy)>(function("xessDestroyContext"));
    uint32_t count=0,minApi=0;const char *const *required=nullptr;
    nativeXessSupported=nativeXessResult(nativeXess.instanceExtensions(&count,&required,&minApi),"query instance requirements")&&minApi<=nativeInstanceVersion;
    if(nativeXessSupported)for(unsigned i=0;i<count;++i)appendExtension(extensions,required[i]);
}
void releaseNativeXess() {
    if(nativeXessContext&&nativeXess.destroy)nativeXessResult(nativeXess.destroy(nativeXessContext),"release reconstruction");
    nativeXessContext={};nativeXessReady=false;
}
void shutdownNativeXess() {
    releaseNativeXess();nativeXessSupported=false;nativeXess={};
    if(nativeXessModule)FreeLibrary(nativeXessModule);nativeXessModule={};
}
bool useNativeXess(int mode) {
    return nativeXessSupported&&((mode>=HW_MODERN_AA_XESS_AA&&mode<=HW_MODERN_AA_XESS_ULTRA_PERFORMANCE)||
        (properties.vendorID==0x8086&&(mode==HW_MODERN_AA_AUTO_NATIVE||mode==HW_MODERN_AA_AUTO_QUALITY)));
}
xess_quality_settings_t nativeXessQuality(int mode) {
    switch(mode){case HW_MODERN_AA_XESS_AA:case HW_MODERN_AA_AUTO_NATIVE:return XESS_QUALITY_SETTING_AA;
    case HW_MODERN_AA_XESS_BALANCED:return XESS_QUALITY_SETTING_BALANCED;
    case HW_MODERN_AA_XESS_PERFORMANCE:return XESS_QUALITY_SETTING_PERFORMANCE;
    case HW_MODERN_AA_XESS_ULTRA_PERFORMANCE:return XESS_QUALITY_SETTING_ULTRA_PERFORMANCE;
    default:return XESS_QUALITY_SETTING_QUALITY;}
}
bool prepareNativeXess(int mode,unsigned &width,unsigned &height) {
    if(!nativeXessSupported)return false;
    if(!nativeXessResult(nativeXess.create(instance,physical,device,&nativeXessContext),"create native context"))return false;
    xess_vk_init_params_t init{};init.outputResolution={extent.width,extent.height};init.qualitySetting=nativeXessQuality(mode);init.initFlags=XESS_INIT_FLAG_LDR_INPUT_COLOR;
    if(!nativeXessResult(nativeXess.initialize(nativeXessContext,&init),"initialize native pipelines")){releaseNativeXess();return false;}
    xess_2d_t dimensions{};
    if(!nativeXessResult(nativeXess.dimensions(nativeXessContext,&init.outputResolution,init.qualitySetting,&dimensions),"query input dimensions")){releaseNativeXess();return false;}
    width=dimensions.x;height=dimensions.y;nativeXessReady=true;return true;
}
xess_vk_image_view_info nativeXessImage(const ImagePtr &image,VkFormat format,unsigned width,unsigned height) {
    xess_vk_image_view_info result{};result.image=image->handle;result.imageView=image->view;result.format=format;result.width=width;result.height=height;result.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};return result;
}
bool evaluateNativeXess(VkCommandBuffer commands) {
    if(!nativeXessReady)return false;
    for(unsigned i:{2u,3u})barrier(commands,rayImages[i]->handle,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT);
    xess_vk_execute_params_t execute{};
    execute.colorTexture=nativeXessImage(sceneInput,VK_FORMAT_R16G16B16A16_SFLOAT,sceneInputWidth,sceneInputHeight);
    execute.depthTexture=nativeXessImage(rayImages[2],VK_FORMAT_R32_SFLOAT,rayWidth,rayHeight);
    execute.velocityTexture=nativeXessImage(rayImages[3],VK_FORMAT_R16G16_SFLOAT,rayWidth,rayHeight);
    execute.outputTexture=nativeXessImage(resolvedScene,VK_FORMAT_R16G16B16A16_SFLOAT,extent.width,extent.height);
    execute.exposureScale=1;execute.resetHistory=rayScene->historyReset;execute.inputWidth=sceneInputWidth;execute.inputHeight=sceneInputHeight;
    // The ray shader moves the sample in texture space. XeSS takes the
    // opposite displacement of projected geometry in that texture.
    execute.jitterOffsetX = compositeScene ? -compositeScene->jitterX : 0.0f;
    execute.jitterOffsetY = compositeScene ? -compositeScene->jitterY : 0.0f;
    const bool success=nativeXessResult(nativeXess.execute(nativeXessContext,commands,&execute),"dispatch native reconstruction");
    for(unsigned i:{2u,3u})barrier(commands,rayImages[i]->handle,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR,VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
    if (success) {
        if (nativeXessDispatches == 0)
            HW_DIAG_FPRINTF(stderr, "[Vulkan XeSS] input=%ux%u output=%ux%u sdkJitter=(%.3f,%.3f)\n",
                sceneInputWidth, sceneInputHeight, extent.width, extent.height,
                execute.jitterOffsetX, execute.jitterOffsetY);
        ++nativeXessDispatches;
    }
    return success;
}

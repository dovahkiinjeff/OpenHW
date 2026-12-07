// Included by the common draw recorder. Vulkan owns every GPU object here.
#if defined(HW_ENABLE_VULKAN)
#include "VulkanDispatch.h"
#include "VulkanQueueSync.h"
#include "VulkanQueuePlan.h"
#include "VulkanShaders.h"
#include "VulkanRayShaders.h"
#include "VulkanCompositeShaders.h"
#include "VulkanFullRasterShaders.h"
#include "VulkanBackgroundShaders.h"
#include "OpenMWCloudNoise.h"
#include "VulkanVendorIncludes.h"
#include "VulkanFidelityShaderFix.h"
#include <sl.h>
#include <sl_dlss.h>
#include <sl_dlss_d.h>
#include <sl_helpers_vk.h>
#include <xess/xess_vk.h>
#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <map>

namespace hwvulkan {
namespace {
VkInstance instance{};
VkPhysicalDevice physical{};
VkDevice device{};
bool raySupported=false;
bool nativeFidelitySupported=false;
uint32_t nativeInstanceVersion=VK_API_VERSION_1_2;
VkSurfaceKHR surface{};
VkQueue queue{},nativePresentQueue{},nativeAcquireQueue{},nativeAsyncQueue{};
QueuePlan nativeQueues;
uint32_t family=0;
VkPhysicalDeviceProperties properties{};
VkPhysicalDeviceMemoryProperties memoryProperties{};
VkSwapchainKHR swapchain{};
VkFormat format{};
VkExtent2D extent{};
VkRenderPass renderPass{};
VkDescriptorSetLayout descriptorLayout{};
VkPipelineLayout pipelineLayout{};
VkCommandPool uploadPool{};
VkSampler sampler{}, comparisonSampler{};
std::array<VkSampler,hwmodern::nativeTextureSamplerCount> rasterSamplers{};
VkShaderModule vertexShader{},pixelShader{},skyVS{},skyPS{},litPixelShader{},shadowVertexShader{},shadowPixelShader{},effectPixelShader{},litEffectPixelShader{},glowPixelShader{};
VkRenderPass shadowPass{};VkFramebuffer shadowFramebuffer{};
bool opened=false, ready=false, recreate=false;
std::string nativeLastError;
ReadRasterMaterial readRasterMaterial=nullptr;
uint64_t nativeImageBytes=0,nativeImagePeakBytes=0;
uint64_t testImageBudget=0,imageAllocationRetries=0; // Hidden GPU regression injection only.
bool releaseUnusedGpuImages();
bool nativeRayFrameSubmitted=false;
bool testReadback=false; // Synthetic GPU verification only; never a player capture.
struct FrameCaptureRequest{HWModernFrameCapture callback;void *user;};
std::vector<FrameCaptureRequest> frameCaptureRequests;
int vsync=1;
unsigned frameIndex=0;
unsigned reconstructionWidth=0,reconstructionHeight=0;
void resizeReconstructionTargets();
void releaseNativeReconstruction();
struct NativePresenterConstants;
bool evaluateNativeReconstruction(VkCommandBuffer,NativePresenterConstants&);
void recordNativeFrameGeneration(VkCommandBuffer,const NativePresenterConstants&);
bool usingFidelitySwapchain();
std::vector<VkImage> swapImages;
std::vector<VkImageView> swapViews;
std::vector<VkFramebuffer> framebuffers;
std::vector<VkSemaphore> presentSemaphores;
unsigned validationErrors=0;
VkDebugUtilsMessengerEXT debugMessenger{};

void check(VkResult result,const char *operation) {
    if(result!=VK_SUCCESS)throw std::runtime_error(std::string(operation)+": Vulkan result "+std::to_string(result));
}
VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT,const VkDebugUtilsMessengerCallbackDataEXT *message,void*) {
    if(severity&VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)++validationErrors;
    HW_DIAG_FPRINTF(stderr,"[Vulkan validation %s %s] %s\n",(severity&VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)?"error":"warning",message->pMessageIdName?message->pMessageIdName:"",message->pMessage);
    return VK_FALSE;
}
uint32_t memoryType(uint32_t mask,VkMemoryPropertyFlags flags) {
    for(uint32_t i=0;i<memoryProperties.memoryTypeCount;++i)
        if((mask&(1u<<i)) && (memoryProperties.memoryTypes[i].propertyFlags&flags)==flags)return i;
    throw std::runtime_error("Vulkan memory type unavailable");
}
struct Buffer {
    VkBuffer handle{};VkDeviceMemory memory{};void *mapped=nullptr;VkDeviceSize capacity=0;
    Buffer()=default;Buffer(const Buffer&)=delete;Buffer&operator=(const Buffer&)=delete;
    ~Buffer(){reset();}
    void reset(){if(!device)return;if(mapped)vkUnmapMemory(device,memory);if(handle)vkDestroyBuffer(device,handle,nullptr);if(memory)vkFreeMemory(device,memory,nullptr);handle={};memory={};mapped=nullptr;capacity=0;}
    void reserve(VkDeviceSize bytes,VkBufferUsageFlags usage) {
        if(bytes<=capacity)return;
        reset();bytes=std::max<VkDeviceSize>(65536,(bytes+65535)&~VkDeviceSize(65535));
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};info.size=bytes;info.usage=usage;
        check(vkCreateBuffer(device,&info,nullptr,&handle),"create buffer");
        VkMemoryRequirements requirements;vkGetBufferMemoryRequirements(device,handle,&requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};allocation.allocationSize=requirements.size;
        allocation.memoryTypeIndex=memoryType(requirements.memoryTypeBits,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        VkMemoryAllocateFlagsInfo address{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};address.flags=VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;if(usage&VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT)allocation.pNext=&address;
        check(vkAllocateMemory(device,&allocation,nullptr,&memory),"allocate buffer");
        check(vkBindBufferMemory(device,handle,memory,0),"bind buffer");
        check(vkMapMemory(device,memory,0,VK_WHOLE_SIZE,0,&mapped),"map buffer");capacity=bytes;
    }
};
struct Image {
    VkImage handle{};VkDeviceMemory memory{};VkImageView view{};unsigned levels=1;
    uint64_t allocatedBytes=0;
    std::shared_ptr<Image> owner;
    ~Image(){if(!device)return;if(view)vkDestroyImageView(device,view,nullptr);if(handle&&!owner)vkDestroyImage(device,handle,nullptr);if(memory)vkFreeMemory(device,memory,nullptr);nativeImageBytes-=allocatedBytes;}
};
using ImagePtr=std::shared_ptr<Image>;
ImagePtr depth,white,shadowMap;
ImagePtr createImage(unsigned w,unsigned h,unsigned levels,VkFormat fmt,VkImageUsageFlags usage,VkImageAspectFlags aspect,unsigned layers=1,unsigned depthSize=1) {
    auto result=std::make_shared<Image>();result->levels=levels;
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};info.imageType=depthSize>1?VK_IMAGE_TYPE_3D:VK_IMAGE_TYPE_2D;
    info.format=fmt;info.extent={w,h,depthSize};info.mipLevels=levels;info.arrayLayers=layers;info.samples=VK_SAMPLE_COUNT_1_BIT;
    info.tiling=VK_IMAGE_TILING_OPTIMAL;info.usage=usage;
    check(vkCreateImage(device,&info,nullptr,&result->handle),"create image");
    VkMemoryRequirements requirements;vkGetImageMemoryRequirements(device,result->handle,&requirements);
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};allocation.allocationSize=requirements.size;
    allocation.memoryTypeIndex=memoryType(requirements.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    auto allocate=[&](){return testImageBudget&&(nativeImageBytes>testImageBudget||allocation.allocationSize>testImageBudget-nativeImageBytes)?VK_ERROR_OUT_OF_DEVICE_MEMORY:vkAllocateMemory(device,&allocation,nullptr,&result->memory);};
    auto allocated=allocate();
    if((allocated==VK_ERROR_OUT_OF_DEVICE_MEMORY||allocated==VK_ERROR_OUT_OF_HOST_MEMORY)&&releaseUnusedGpuImages()){++imageAllocationRetries;allocated=allocate();}
    if(allocated!=VK_SUCCESS)throw std::runtime_error("allocate "+std::to_string(w)+"x"+std::to_string(h)+" image ("+std::to_string(allocation.allocationSize/(1024*1024))+" MiB; native images already "+std::to_string(nativeImageBytes/(1024*1024))+" MiB): Vulkan result "+std::to_string(allocated));
    result->allocatedBytes=allocation.allocationSize;nativeImageBytes+=result->allocatedBytes;nativeImagePeakBytes=std::max(nativeImagePeakBytes,nativeImageBytes);
    check(vkBindImageMemory(device,result->handle,result->memory,0),"bind image");
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};view.image=result->handle;view.viewType=depthSize>1?VK_IMAGE_VIEW_TYPE_3D:layers>1?VK_IMAGE_VIEW_TYPE_2D_ARRAY:VK_IMAGE_VIEW_TYPE_2D;view.format=fmt;view.subresourceRange={aspect,0,levels,0,layers};
    check(vkCreateImageView(device,&view,nullptr,&result->view),"create image view");return result;
}
void barrier(VkCommandBuffer commands,VkImage image,VkImageLayout before,VkImageLayout after,
    VkPipelineStageFlags source,VkPipelineStageFlags destination,VkAccessFlags read,VkAccessFlags write,unsigned levels=1,unsigned layers=1) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};b.oldLayout=before;b.newLayout=after;
    b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;b.image=image;
    b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,levels,0,layers};b.srcAccessMask=read;b.dstAccessMask=write;
    vkCmdPipelineBarrier(commands,source,destination,0,0,nullptr,0,nullptr,1,&b);
}
VkFormat textureFormat(DXGI_FORMAT f) {
    switch(f){
    case DXGI_FORMAT_BC1_UNORM:return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    case DXGI_FORMAT_BC1_UNORM_SRGB:return VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
    case DXGI_FORMAT_BC2_UNORM:return VK_FORMAT_BC2_UNORM_BLOCK;
    case DXGI_FORMAT_BC3_UNORM:return VK_FORMAT_BC3_UNORM_BLOCK;
    case DXGI_FORMAT_BC4_UNORM:return VK_FORMAT_BC4_UNORM_BLOCK;
    case DXGI_FORMAT_BC5_UNORM:return VK_FORMAT_BC5_UNORM_BLOCK;
    case DXGI_FORMAT_BC6H_UF16:return VK_FORMAT_BC6H_UFLOAT_BLOCK;
    case DXGI_FORMAT_BC6H_SF16:return VK_FORMAT_BC6H_SFLOAT_BLOCK;
    case DXGI_FORMAT_BC7_UNORM:return VK_FORMAT_BC7_UNORM_BLOCK;
    case DXGI_FORMAT_BC7_UNORM_SRGB:return VK_FORMAT_BC7_SRGB_BLOCK;
    default:throw std::runtime_error("Unsupported Vulkan texture format");}
}
ImagePtr uploadImage(unsigned w,unsigned h,VkFormat fmt,const std::vector<CompressedMip>&mips) {
    if(!w||!h||mips.empty())return {};
    auto result=createImage(w,h,unsigned(mips.size()),fmt,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_IMAGE_ASPECT_COLOR_BIT);
    Buffer staging;size_t bytes=0;std::vector<VkBufferImageCopy> regions;
    for(unsigned i=0;i<mips.size();++i){bytes=(bytes+15)&~size_t(15);VkBufferImageCopy copy{};copy.bufferOffset=bytes;copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,i,0,1};copy.imageExtent={mips[i].width,mips[i].height,1};regions.push_back(copy);bytes+=mips[i].bytes.size();}
    staging.reserve(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    for(unsigned i=0;i<mips.size();++i)memcpy(static_cast<char*>(staging.mapped)+regions[i].bufferOffset,mips[i].bytes.data(),mips[i].bytes.size());
    VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};allocate.commandPool=uploadPool;allocate.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;allocate.commandBufferCount=1;
    VkCommandBuffer commands{};check(vkAllocateCommandBuffers(device,&allocate,&commands),"allocate upload commands");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(commands,&begin),"begin upload");
    barrier(commands,result->handle,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,VK_ACCESS_TRANSFER_WRITE_BIT,result->levels);
    vkCmdCopyBufferToImage(commands,staging.handle,result->handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,unsigned(regions.size()),regions.data());
    barrier(commands,result->handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT,result->levels);
    check(vkEndCommandBuffer(commands),"end upload");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&commands;
    check(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE),"submit upload");check(vkQueueWaitIdle(queue),"wait upload");
    vkFreeCommandBuffers(device,uploadPool,1,&commands);return result;
}
ImagePtr rgba(unsigned w,unsigned h,const unsigned *pixels,bool generateMips=true) {
    if(!pixels||!w||!h)return {};
    if(generateMips){
        DirectX::ScratchImage chain;
        if(!hwmodern::buildNativeTextureMips(reinterpret_cast<const unsigned char*>(pixels),size_t(w)*h*4,w,h,chain))throw std::runtime_error("Native Vulkan texture mip generation failed");
        std::vector<CompressedMip> mips;
        for(unsigned level=0;level<chain.GetMetadata().mipLevels;++level){const auto image=chain.GetImage(level,0,0);CompressedMip mip;mip.width=unsigned(image->width);mip.height=unsigned(image->height);mip.bytes.resize(size_t(mip.width)*mip.height*4);for(unsigned y=0;y<mip.height;++y)memcpy(mip.bytes.data()+size_t(y)*mip.width*4,image->pixels+y*image->rowPitch,size_t(mip.width)*4);mips.push_back(std::move(mip));}
        return uploadImage(w,h,VK_FORMAT_R8G8B8A8_UNORM,mips);
    }
    CompressedMip mip;mip.width=w;mip.height=h;mip.bytes.resize(size_t(w)*h*4);memcpy(mip.bytes.data(),pixels,mip.bytes.size());
    return uploadImage(w,h,VK_FORMAT_R8G8B8A8_UNORM,{mip});
}
std::unordered_map<GLuint,ImagePtr> textures;
struct MaterialBacking {
    ImagePtr emission,normal,orm,sharedArray;
    std::vector<unsigned> fallback[3];
    unsigned width=0,height=0,channels=0;
    uint64_t lastUse=0;
    bool rm=false,resident=false,shared=false;
    uint64_t bytes()const{return sharedArray?sharedArray->allocatedBytes:(emission?emission->allocatedBytes:0)+(normal?normal->allocatedBytes:0)+(orm?orm->allocatedBytes:0);}
    void evict(){emission.reset();normal.reset();orm.reset();sharedArray.reset();resident=false;}
};
struct Material{ImagePtr emission,normal,orm;bool rm=false;std::shared_ptr<MaterialBacking> backing;};
std::unordered_map<const void*,Material> materials;
std::unordered_map<std::string,Material> aliases;
uint64_t nativeMaterialSerial=0;
std::unordered_set<const MaterialBacking*> nativeLiveMaterials;
std::unordered_set<GLuint> nativeLiveTextures;
std::unordered_set<unsigned> nativeLiveRayMaterials;
bool shareRasterRayMaterials=false;
std::unordered_map<unsigned,std::weak_ptr<Image>> sharedMaterialImages;
ImagePtr sharedMaterialImage(const hwmodern::RayMaterialImage &source);
ImagePtr findSharedMaterialImage(unsigned index){auto found=sharedMaterialImages.find(index);return found==sharedMaterialImages.end()?ImagePtr{}:found->second.lock();}
ImagePtr materialLayer(const ImagePtr &array,unsigned layer) {
    auto image=std::make_shared<Image>();image->handle=array->handle;image->levels=array->levels;image->owner=array;
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};view.image=array->handle;view.viewType=VK_IMAGE_VIEW_TYPE_2D;view.format=VK_FORMAT_R8G8B8A8_UNORM;view.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,array->levels,layer,1};check(vkCreateImageView(device,&view,nullptr,&image->view),"shared material layer view");return image;
}
Material materialImages(const void *identity) {
    auto found=materials.find(identity);if(found==materials.end()||!found->second.backing)return {};
    auto result=found->second;const auto &backing=*result.backing;
    result.emission=backing.emission;result.normal=backing.normal;result.orm=backing.orm;result.rm=backing.rm;return result;
}
void ensureRasterMaterial(const void *identity) {
    auto found=materials.find(identity);if(found==materials.end()||!found->second.backing)return;
    auto &backing=*found->second.backing;backing.lastUse=nativeMaterialSerial;
    const bool fallback=!backing.fallback[0].empty()||!backing.fallback[1].empty()||!backing.fallback[2].empty();
    const bool share=shareRasterRayMaterials&&readRasterMaterial&&!fallback;
    if(backing.resident&&backing.shared==share)return;
    backing.evict();ImagePtr maps[3],array;
    if(backing.channels&&readRasterMaterial&&!fallback){
        hwmodern::RayMaterialImage source;if(!readRasterMaterial(identity,source))throw std::runtime_error("Native raster material source is unavailable");
        if(share){array=sharedMaterialImage(source);for(unsigned channel=0;channel<3;++channel)if(backing.channels&(1u<<channel))maps[channel]=materialLayer(array,channel+1);}
        else
        for(unsigned channel=0;channel<3;++channel)if(backing.channels&(1u<<channel)){
            std::vector<CompressedMip> mips;for(auto &input:source.mips)if(input.layer==channel+1){CompressedMip mip;mip.width=input.width;mip.height=input.height;mip.bytes=std::move(input.bytes);mips.push_back(std::move(mip));}
            if(mips.size()!=source.levels)throw std::runtime_error("Incomplete native raster material mip chain");
            maps[channel]=uploadImage(source.width,source.height,VK_FORMAT_R8G8B8A8_UNORM,mips);
        }
    }else for(unsigned channel=0;channel<3;++channel)if(!backing.fallback[channel].empty())maps[channel]=rgba(backing.width,backing.height,backing.fallback[channel].data());
    backing.emission=maps[0];backing.normal=maps[1];backing.orm=maps[2];backing.sharedArray=array;backing.shared=share;backing.resident=true;
}
ImagePtr texture(GLuint name) {
    auto found=gTextures.find(name);if(found==gTextures.end())return white;
    auto &source=found->second;auto &result=textures[name];
    if(result&&!source.dirty)return result;
    // A replacement gets separate storage; flight slots retain previous images
    // until their existing fences complete, including transient movie/UI data.
    if(source.compressed)result=uploadImage(source.width,source.height,textureFormat(source.gpuFormat),source.compressedMips);
    else result=rgba(source.width,source.height,reinterpret_cast<const unsigned*>(source.pixels.data()),source.generateMips||hwmodern::textureUsesMips(source.minFilter));
    source.dirty=false;return result?result:white;
}
struct Frame {
    VkCommandPool pool{};VkCommandBuffer commands{};VkFence fence{};VkSemaphore acquired{};VkDescriptorPool descriptors{};
    Buffer vertices,indices,constants,readback,backgroundVertices,backgroundConstants;
    std::vector<ImagePtr> imageReferences;
    std::unordered_set<const Image*> retainedImages;
    std::map<std::pair<std::array<VkImageView,12>,unsigned>,VkDescriptorSet> rasterDescriptors;
    void retain(const ImagePtr &image){if(image&&retainedImages.insert(image.get()).second)imageReferences.push_back(image);}
};
Frame frames[3];
std::map<std::array<unsigned,8>,VkPipeline> pipelines;
struct DrawData{unsigned textured,env,alpha,alphaFunction;float alphaReference;unsigned fog;float blend;unsigned raw;float fogColor[4];unsigned normalMap,emissionMap,ormMap;float engineBlend;};
struct ShadowData{float rows[16];unsigned enabled;float texel,bias,padding;};
struct LightingData{float position[32][4],direction[32][4],color[32][4],extra[32][4];unsigned count;float reflectivity,roughness,exposure;float ambient[4],skyRows[3][4];};
LightingData lighting{};ShadowData shadows{};
Mat4 sceneView=identityMatrix();bool sunValid=false;
float sunDirection[3]={0,0,1},sunColor[3]={1,1,1},skyAmbient[3]={.05f,.05f,.05f};
float sunIntensity=1,ambientIntensity=1,environmentStrength=1;
GLuint reflectionSky=0;

VkBlendFactor blendFactor(GLenum value) {
    switch(value){case GL_ZERO:return VK_BLEND_FACTOR_ZERO;case GL_ONE:return VK_BLEND_FACTOR_ONE;
    case GL_SRC_ALPHA:return VK_BLEND_FACTOR_SRC_ALPHA;case GL_ONE_MINUS_SRC_ALPHA:return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case GL_DST_ALPHA:return VK_BLEND_FACTOR_DST_ALPHA;case GL_ONE_MINUS_DST_ALPHA:return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case GL_SRC_COLOR:return VK_BLEND_FACTOR_SRC_COLOR;case GL_ONE_MINUS_SRC_COLOR:return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case GL_DST_COLOR:return VK_BLEND_FACTOR_DST_COLOR;case GL_ONE_MINUS_DST_COLOR:return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    default:throw std::runtime_error("Unsupported Vulkan blend factor");}
}
VkShaderModule shader(const unsigned char *code,size_t size) {
    VkShaderModule result{};VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};info.codeSize=size;info.pCode=reinterpret_cast<const uint32_t*>(code);
    check(vkCreateShaderModule(device,&info,nullptr,&result),"create SPIR-V module");return result;
}
VkBlendFactor alphaBlendFactor(GLenum value) {
    if(value==GL_SRC_COLOR)value=GL_SRC_ALPHA;
    else if(value==GL_ONE_MINUS_SRC_COLOR)value=GL_ONE_MINUS_SRC_ALPHA;
    else if(value==GL_DST_COLOR)value=GL_DST_ALPHA;
    else if(value==GL_ONE_MINUS_DST_COLOR)value=GL_ONE_MINUS_DST_ALPHA;
    return blendFactor(value);
}
VkPipeline pipeline(const RasterCommand &command,bool sky,bool shadow=false,unsigned guide=0) {
    const bool mission=!sky&&!shadow&&hwlegacyd3d12::missionLightingEnabled&&hwlegacyd3d12::missionCaster(command);
    auto s=command.state;if(!command.gpuFixedFunctionEnabled)s.cullFace=false;
    if(sky)s.polygonMode=GL_FILL;
    const std::array<unsigned,8> key={unsigned(sky)|(unsigned(shadow)<<1)|(unsigned(mission)<<2)|(guide<<3)|(unsigned(s.polygonMode==GL_LINE)<<5),unsigned(s.blend),s.blendSrc,s.blendDst,unsigned(s.depthTest)|(unsigned(s.depthWrite)<<1),s.depthFunc,s.cullFace?s.cullMode:0,command.topology};
    auto found=pipelines.find(key);if(found!=pipelines.end())return found->second;
    VkPipelineShaderStageCreateInfo stages[2]={{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage=VK_SHADER_STAGE_VERTEX_BIT;stages[0].module=sky?skyVS:shadow?shadowVertexShader:vertexShader;stages[0].pName=sky?"MissionSkyVS":shadow?"MissionShadowVS":"LegacyVS";
    stages[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;stages[1].module=sky?skyPS:shadow?shadowPixelShader:guide==2?glowPixelShader:guide?mission?litEffectPixelShader:effectPixelShader:mission?litPixelShader:pixelShader;stages[1].pName=sky?"MissionSkyPS":shadow?"MissionShadowPS":guide==2?"LegacyGlowMotionPS":guide?"LegacyEffectPS":"LegacyPS";
    VkVertexInputBindingDescription binding{0,sizeof(RasterVertex),VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attributes[]={{0,0,VK_FORMAT_R32G32B32A32_SFLOAT,0},{1,0,VK_FORMAT_R32G32B32A32_SFLOAT,16},{2,0,VK_FORMAT_R32G32_SFLOAT,32},{3,0,VK_FORMAT_R32G32B32A32_SFLOAT,40},{4,0,VK_FORMAT_R32_SFLOAT,56},{5,0,VK_FORMAT_R32_SFLOAT,60}};
    VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};vertex.vertexBindingDescriptionCount=sky?0:1;vertex.pVertexBindingDescriptions=&binding;vertex.vertexAttributeDescriptionCount=sky?0:6;vertex.pVertexAttributeDescriptions=attributes;
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};assembly.topology=sky?VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST:command.topology==D3D_PRIMITIVE_TOPOLOGY_LINELIST?VK_PRIMITIVE_TOPOLOGY_LINE_LIST:command.topology==D3D_PRIMITIVE_TOPOLOGY_POINTLIST?VK_PRIMITIVE_TOPOLOGY_POINT_LIST:command.topology==D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP?VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP:command.topology==D3D_PRIMITIVE_TOPOLOGY_LINESTRIP?VK_PRIMITIVE_TOPOLOGY_LINE_STRIP:VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};viewport.viewportCount=viewport.scissorCount=1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};raster.polygonMode=s.polygonMode==GL_LINE?VK_POLYGON_MODE_LINE:VK_POLYGON_MODE_FILL;raster.lineWidth=1;raster.frontFace=VK_FRONT_FACE_CLOCKWISE;raster.cullMode=!s.cullFace?VK_CULL_MODE_NONE:s.cullMode==GL_FRONT?VK_CULL_MODE_FRONT_BIT:s.cullMode==GL_FRONT_AND_BACK?VK_CULL_MODE_FRONT_AND_BACK:VK_CULL_MODE_BACK_BIT;
    if(shadow){raster.cullMode=VK_CULL_MODE_NONE;raster.depthBiasEnable=VK_TRUE;raster.depthBiasConstantFactor=2;raster.depthBiasSlopeFactor=1;}
    VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};samples.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depthState{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};depthState.depthTestEnable=shadow?VK_TRUE:s.depthTest;depthState.depthWriteEnable=shadow?VK_TRUE:s.depthWrite;depthState.depthCompareOp=shadow?VK_COMPARE_OP_LESS_OR_EQUAL:VkCompareOp(s.depthFunc-GL_NEVER);
    VkPipelineColorBlendAttachmentState attachment{};attachment.blendEnable=s.blend;attachment.srcColorBlendFactor=blendFactor(s.blendSrc);attachment.dstColorBlendFactor=blendFactor(s.blendDst);attachment.colorBlendOp=VK_BLEND_OP_ADD;attachment.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;attachment.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;attachment.alphaBlendOp=VK_BLEND_OP_ADD;attachment.colorWriteMask=15;
    if(s.blend&&s.blendDst==GL_ONE){attachment.srcAlphaBlendFactor=VK_BLEND_FACTOR_ZERO;attachment.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE;}
    else if(!(s.blend&&s.blendSrc==GL_SRC_ALPHA&&s.blendDst==GL_ONE_MINUS_SRC_ALPHA)){attachment.srcAlphaBlendFactor=alphaBlendFactor(s.blendSrc);attachment.dstAlphaBlendFactor=alphaBlendFactor(s.blendDst);}
    VkPipelineColorBlendAttachmentState attachments[3]={attachment,{},{}};
    if(guide){auto &g=attachments[1];g.colorWriteMask=VK_COLOR_COMPONENT_R_BIT;g.blendEnable=VK_TRUE;g.srcColorBlendFactor=g.dstColorBlendFactor=g.srcAlphaBlendFactor=g.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE;g.colorBlendOp=g.alphaBlendOp=VK_BLEND_OP_MIN;}
    if(guide==2){auto &g=attachments[2];g.colorWriteMask=15;g.blendEnable=VK_TRUE;g.srcColorBlendFactor=g.dstColorBlendFactor=g.srcAlphaBlendFactor=g.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE;g.colorBlendOp=g.alphaBlendOp=VK_BLEND_OP_ADD;}
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};blend.attachmentCount=shadow?0:3;blend.pAttachments=attachments;
    VkDynamicState dynamicStates[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};dynamic.dynamicStateCount=2;dynamic.pDynamicStates=dynamicStates;
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};info.stageCount=2;info.pStages=stages;info.pVertexInputState=&vertex;info.pInputAssemblyState=&assembly;info.pViewportState=&viewport;info.pRasterizationState=&raster;info.pMultisampleState=&samples;info.pDepthStencilState=&depthState;info.pColorBlendState=&blend;info.pDynamicState=&dynamic;info.layout=pipelineLayout;info.renderPass=shadow?shadowPass:renderPass;
    VkPipeline result{};check(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&info,nullptr,&result),"create raster pipeline");pipelines.emplace(key,result);return result;
}
#include "NativeVulkanRaytracing.inc"
#include "NativeVulkanComposite.inc"
#include "NativeVulkanStreamline.inc"
#include "NativeVulkanXess.inc"
#include "NativeVulkanEffectGuides.inc"
#include "NativeVulkanFidelityFX.inc"
#include "NativeVulkanRasterLighting.inc"
#include "NativeVulkanBackground.inc"

bool releaseUnusedGpuImages() {
    if(!device)return false;
    const auto before=nativeImageBytes;check(vkDeviceWaitIdle(device),"retire unused native images");
    for(unsigned i=0;i<3;++i)if(i!=frameIndex){frames[i].imageReferences.clear();frames[i].retainedImages.clear();}
    for(auto &entry:materials)if(entry.second.backing&&!nativeLiveMaterials.count(entry.second.backing.get()))entry.second.backing->evict();
    for(auto it=textures.begin();it!=textures.end();)if(!nativeLiveTextures.count(it->first))it=textures.erase(it);else ++it;
    for(auto it=rayMaterials.begin();it!=rayMaterials.end();)if(!nativeLiveRayMaterials.count(it->first))it=rayMaterials.erase(it);else ++it;
    HW_DIAG_FPRINTF(stderr,"[Vulkan] Released unused image residency: %llu -> %llu MiB. Active scene quality is unchanged.\n",before/(1024*1024),nativeImageBytes/(1024*1024));
    return nativeImageBytes<before;
}
void prepareRasterMaterialResidency() {
    ++nativeMaterialSerial;nativeLiveMaterials.clear();nativeLiveTextures.clear();nativeLiveRayMaterials.clear();
    shareRasterRayMaterials=rayScene!=nullptr;
    if(rayScene)nativeLiveRayMaterials.insert(rayScene->materialIndices.begin(),rayScene->materialIndices.end());
    for(const auto &command:gCommands){
        for(auto texture:{command.state.texture,command.state.engineIdleTexture,command.skyNorthTexture,command.skySouthTexture})if(texture)nativeLiveTextures.insert(texture);
        if(command.type==RasterCommand::BackgroundMesh)for(auto texture:command.backgroundTextures)if(texture)nativeLiveTextures.insert(texture);
        for(auto identity:{command.state.materialIdentity,command.state.engineIdleMaterial}){auto found=materials.find(identity);if(found!=materials.end()&&found->second.backing)nativeLiveMaterials.insert(found->second.backing.get());}
    }
    uint64_t optionalBytes=0;std::unordered_set<MaterialBacking*> seen;std::vector<MaterialBacking*> optional;
    for(auto &entry:materials){auto *backing=entry.second.backing.get();if(backing&&seen.insert(backing).second&&!nativeLiveMaterials.count(backing)&&backing->resident){optional.push_back(backing);optionalBytes+=backing->bytes();}}
    std::sort(optional.begin(),optional.end(),[](const auto *a,const auto *b){return a->lastUse<b->lastUse;});
    constexpr uint64_t warmBytes=512ull*1024*1024;
    for(auto *backing:optional){if(optionalBytes<=warmBytes)break;optionalBytes-=backing->bytes();backing->evict();}
    for(const auto &command:gCommands)for(auto identity:{command.state.materialIdentity,command.state.engineIdleMaterial})ensureRasterMaterial(identity);
}

void destroySwapchain() {
    releaseBackgroundPipelines();
    releaseNativeFrameGeneration();
    releaseNativeEffectGuides();
    destroyRayOutput();
    for(auto &entry:pipelines)vkDestroyPipeline(device,entry.second,nullptr);pipelines.clear();
    for(auto framebuffer:framebuffers)vkDestroyFramebuffer(device,framebuffer,nullptr);framebuffers.clear();
    destroyCompositeTargets();
    depth.reset();for(auto view:swapViews)vkDestroyImageView(device,view,nullptr);swapViews.clear();swapImages.clear();
    for(auto semaphore:presentSemaphores)vkDestroySemaphore(device,semaphore,nullptr);presentSemaphores.clear();
    if(renderPass)vkDestroyRenderPass(device,renderPass,nullptr);renderPass={};
    if(fidelitySwap)destroyFidelitySwapchain();else if(swapchain)vkDestroySwapchainKHR(device,swapchain,nullptr);swapchain={};
}
bool createSwapchain(unsigned w,unsigned h) {
    if(!w||!h)return false;
    check(vkDeviceWaitIdle(device),"retire swapchain");destroySwapchain();
    VkSurfaceCapabilitiesKHR capabilities;check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical,surface,&capabilities),"surface capabilities");
    extent=capabilities.currentExtent;
    if(extent.width==UINT32_MAX)extent={std::clamp(w,capabilities.minImageExtent.width,capabilities.maxImageExtent.width),std::clamp(h,capabilities.minImageExtent.height,capabilities.maxImageExtent.height)};
    if(!extent.width||!extent.height)return false;
    uint32_t count=0;check(vkGetPhysicalDeviceSurfaceFormatsKHR(physical,surface,&count,nullptr),"surface formats");std::vector<VkSurfaceFormatKHR> formats(count);check(vkGetPhysicalDeviceSurfaceFormatsKHR(physical,surface,&count,formats.data()),"surface formats");
    auto chosen=formats.front();for(auto candidate:formats)if(candidate.format==VK_FORMAT_B8G8R8A8_UNORM&&candidate.colorSpace==VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)chosen=candidate;format=chosen.format;
    VkPresentModeKHR mode=VK_PRESENT_MODE_FIFO_KHR;
    check(vkGetPhysicalDeviceSurfacePresentModesKHR(physical,surface,&count,nullptr),"present modes");std::vector<VkPresentModeKHR> modes(count);check(vkGetPhysicalDeviceSurfacePresentModesKHR(physical,surface,&count,modes.data()),"present modes");
    if(!vsync)for(auto candidate:modes)if(candidate==VK_PRESENT_MODE_MAILBOX_KHR||candidate==VK_PRESENT_MODE_IMMEDIATE_KHR){mode=candidate;break;}
    VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};info.surface=surface;info.minImageCount=std::max(3u,capabilities.minImageCount);if(capabilities.maxImageCount)info.minImageCount=std::min(info.minImageCount,capabilities.maxImageCount);info.imageFormat=format;info.imageColorSpace=chosen.colorSpace;info.imageExtent=extent;info.imageArrayLayers=1;info.imageUsage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if(capabilities.supportedUsageFlags&VK_IMAGE_USAGE_TRANSFER_SRC_BIT)info.imageUsage|=VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    info.imageSharingMode=VK_SHARING_MODE_EXCLUSIVE;info.preTransform=capabilities.currentTransform;info.compositeAlpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if(!(capabilities.supportedCompositeAlpha&info.compositeAlpha))for(unsigned bit=1;bit<=8;bit<<=1)if(capabilities.supportedCompositeAlpha&bit){info.compositeAlpha=VkCompositeAlphaFlagBitsKHR(bit);break;}
    info.presentMode=mode;info.clipped=VK_TRUE;
    if(!createFidelitySwapchain(info))check(vkCreateSwapchainKHR(device,&info,nullptr,&swapchain),"create swapchain");
    check(nativeSwapchainImages(&count,nullptr),"swap images");swapImages.resize(count);check(nativeSwapchainImages(&count,swapImages.data()),"swap images");
    VkAttachmentDescription attachments[4]{};attachments[0].format=VK_FORMAT_R16G16B16A16_SFLOAT;attachments[0].samples=VK_SAMPLE_COUNT_1_BIT;attachments[0].loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;attachments[0].storeOp=VK_ATTACHMENT_STORE_OP_STORE;attachments[0].initialLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;attachments[0].finalLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachments[1].format=VK_FORMAT_D32_SFLOAT;attachments[1].samples=VK_SAMPLE_COUNT_1_BIT;attachments[1].loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;attachments[1].storeOp=VK_ATTACHMENT_STORE_OP_STORE;attachments[1].initialLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;attachments[1].finalLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    attachments[2]=attachments[0];attachments[2].format=VK_FORMAT_R32_SFLOAT;attachments[3]=attachments[0];
    VkAttachmentReference colors[]={{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},{2,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},{3,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}},depthRef{1,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};subpass.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;subpass.colorAttachmentCount=3;subpass.pColorAttachments=colors;subpass.pDepthStencilAttachment=&depthRef;
    VkSubpassDependency dependency{};dependency.srcSubpass=VK_SUBPASS_EXTERNAL;dependency.dstSubpass=0;dependency.srcStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;dependency.dstStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;dependency.srcAccessMask=VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;dependency.dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};pass.attachmentCount=4;pass.pAttachments=attachments;pass.subpassCount=1;pass.pSubpasses=&subpass;pass.dependencyCount=1;pass.pDependencies=&dependency;check(vkCreateRenderPass(device,&pass,nullptr,&renderPass),"create render pass");
    createCompositeTargets();
    for(auto image:swapImages){VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};view.image=image;view.viewType=VK_IMAGE_VIEW_TYPE_2D;view.format=format;view.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};VkImageView handle{};check(vkCreateImageView(device,&view,nullptr,&handle),"swap image view");swapViews.push_back(handle);
        framebuffers.push_back(framebuffer(finalPass,&handle,1,extent.width,extent.height));
        VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};VkSemaphore complete{};check(vkCreateSemaphore(device,&semaphore,nullptr,&complete),"present semaphore");presentSemaphores.push_back(complete);}
    recreate=false;return true;
}
} // namespace

bool raytracingSupported(){return raySupported;}
bool queryCapabilities(HWModernGraphicsCapabilities &capabilities) {
    capabilities={};capabilities.graphicsApi=HW_MODERN_API_VULKAN;
    VkInstance probe{};VkPhysicalDevice selected=physical;
    if(!instance){
        if(volkInitialize()!=VK_SUCCESS)return false;
        VkApplicationInfo application{VK_STRUCTURE_TYPE_APPLICATION_INFO};application.pApplicationName="OpenHW hardware query";application.apiVersion=VK_API_VERSION_1_2;
        VkInstanceCreateInfo create{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};create.pApplicationInfo=&application;
        if(vkCreateInstance(&create,nullptr,&probe)!=VK_SUCCESS)return false;volkLoadInstance(probe);
        uint32_t count=0;if(vkEnumeratePhysicalDevices(probe,&count,nullptr)!=VK_SUCCESS){vkDestroyInstance(probe,nullptr);return false;}
        std::vector<VkPhysicalDevice> devices(count);vkEnumeratePhysicalDevices(probe,&count,devices.data());int best=-1;
        for(auto candidate:devices){VkPhysicalDeviceProperties info{};vkGetPhysicalDeviceProperties(candidate,&info);VkPhysicalDeviceFeatures features{};vkGetPhysicalDeviceFeatures(candidate,&features);
            if(info.apiVersion<VK_API_VERSION_1_2||!features.shaderClipDistance||!features.textureCompressionBC)continue;
            uint32_t families=0;vkGetPhysicalDeviceQueueFamilyProperties(candidate,&families,nullptr);std::vector<VkQueueFamilyProperties> queues(families);vkGetPhysicalDeviceQueueFamilyProperties(candidate,&families,queues.data());
            const bool graphics=std::any_of(queues.begin(),queues.end(),[](const auto &q){return(q.queueFlags&VK_QUEUE_GRAPHICS_BIT)!=0;});
            const int score=info.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU?2:1;if(graphics&&score>best){best=score;selected=candidate;}
        }
    }
    if(!selected){if(probe)vkDestroyInstance(probe,nullptr);return false;}
    VkPhysicalDeviceProperties info{};vkGetPhysicalDeviceProperties(selected,&info);
    capabilities.vulkanAvailable=1;capabilities.vulkanApiVersion=info.apiVersion;capabilities.vendorId=info.vendorID;capabilities.deviceId=info.deviceID;capabilities.hardwareAdapter=info.deviceType!=VK_PHYSICAL_DEVICE_TYPE_CPU;
    std::snprintf(capabilities.adapterName,sizeof(capabilities.adapterName),"%s",info.deviceName);
    VkPhysicalDeviceMemoryProperties memory{};vkGetPhysicalDeviceMemoryProperties(selected,&memory);
    for(unsigned i=0;i<memory.memoryHeapCount;++i)if(memory.memoryHeaps[i].flags&VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)capabilities.dedicatedVideoMemoryBytes+=memory.memoryHeaps[i].size;
    uint32_t count=0;vkEnumerateDeviceExtensionProperties(selected,nullptr,&count,nullptr);std::vector<VkExtensionProperties> extensions(count);vkEnumerateDeviceExtensionProperties(selected,nullptr,&count,extensions.data());
    auto has=[&](const char *name){return std::any_of(extensions.begin(),extensions.end(),[&](const auto &e){return!strcmp(e.extensionName,name);});};
    if(has(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME)&&has(VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME)&&has(VK_KHR_RAY_QUERY_EXTENSION_NAME)){
        VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};VkPhysicalDeviceAccelerationStructureFeaturesKHR acceleration{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};VkPhysicalDeviceRayTracingPipelineFeaturesKHR pipeline{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR};VkPhysicalDeviceRayQueryFeaturesKHR rayQuery{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
        v12.pNext=&acceleration;acceleration.pNext=&pipeline;pipeline.pNext=&rayQuery;VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};features.pNext=&v12;vkGetPhysicalDeviceFeatures2(selected,&features);
        if(v12.bufferDeviceAddress&&v12.scalarBlockLayout&&v12.shaderSampledImageArrayNonUniformIndexing&&v12.descriptorBindingPartiallyBound&&acceleration.accelerationStructure&&pipeline.rayTracingPipeline&&rayQuery.rayQuery&&features.features.shaderStorageImageReadWithoutFormat&&features.features.shaderStorageImageWriteWithoutFormat)capabilities.raytracingTier=HW_MODERN_RAYTRACING_TIER_1_1;
    }
    if(probe)vkDestroyInstance(probe,nullptr);return true;
}
void setRayScene(const hwmodern::RaySceneSnapshot *scene,ReadRayMaterial read){rayScene=scene;readRayMaterial=read;}
void setCompositeScene(const hwmodern::CompositeSceneSnapshot *scene){compositeScene=scene;}
void setRasterLighting(const std::vector<hwmodern::ResolvedSceneLight>& lights,float exposure,float strength,float receiver,float normal,float reflectivity,float environment){canonicalRasterLights=lights;rasterExposure=exposure;rasterShadowStrength=strength;rasterReceiverBias=receiver;rasterNormalBias=normal;rasterReflectivity=reflectivity;rasterEnvironment=environment;rasterLightsConfigured=true;}

bool active(){return ready;}
const char *lastError(){return nativeLastError.c_str();}
void setRasterMaterialReader(ReadRasterMaterial reader){readRasterMaterial=reader;}
bool frameOpen(){return opened;}
void setVSync(int mode){if(vsync!=(mode!=0)){vsync=mode!=0;recreate=true;}}
void beginScene(const float *view){if(view)memcpy(sceneView.m,view,64);g.draw.worldScene=true;}
void endScene(){g.draw.worldScene=false;g.draw.materialIdentity=nullptr;}
bool rayReconstructionSupported(){return nativeRrSupported;}
bool rayFrameSubmitted(){return nativeRayFrameSubmitted;}
bool reconstructionActive(){return ready&&nativeReconstructionActive;}
const char *reconstructionName(){
    if(!nativeReconstructionActive)return reconstructionMode==HW_MODERN_AA_OFF?"OFF":"FXAA";
    static const char *names[]={"OFF","DLAA","FXAA","DLSS QUALITY","DLSS BALANCED","DLSS PERFORMANCE","DLSS ULTRA PERFORMANCE","AUTO / QUALITY","AUTO / NATIVE AA","UNIVERSAL TEMPORAL AA","FSR NATIVE AA","FSR QUALITY","FSR BALANCED","FSR PERFORMANCE","FSR ULTRA PERFORMANCE","XESS AA","XESS QUALITY","XESS BALANCED","XESS PERFORMANCE","XESS ULTRA PERFORMANCE"};
    return nativeResolvedAA>=0&&nativeResolvedAA<20?names[nativeResolvedAA]:"FXAA";
}
int frameGenerationStatus(int requested){
    if(nativeGenerationFailed)return 4;
    if(requested==HW_MODERN_FRAME_GENERATION_OFF)return 0;
    if(requested==HW_MODERN_FRAME_GENERATION_DLSS_G_2X||requested==HW_MODERN_FRAME_GENERATION_XESS_2X||!fidelitySwap||!raySupported)return 3;
    return fidelityGenerationEnabled&&fidelityGenerationPrepared?2:1;
}
const char *frameGenerationReason(int requested){
    if(nativeGenerationFailed)return nativeGenerationFailure;
    if(requested==HW_MODERN_FRAME_GENERATION_OFF)return "Frame generation is off.";
    if(requested==HW_MODERN_FRAME_GENERATION_DLSS_G_2X)return "NVIDIA FG is unavailable in this presenter; use Auto or AMD FSR 2X.";
    if(requested==HW_MODERN_FRAME_GENERATION_XESS_2X)return "Intel XeSS frame generation is not implemented in this build.";
    if(!fidelitySwap)return "The native Vulkan interpolation presentation queues or FSR runtime are unavailable.";
    if(!raySupported)return "Frame generation requires native ray-traced depth and motion guides.";
    if(!fidelityGenerationEnabled||!fidelityGenerationPrepared)return "Waiting for a rendered game scene, camera, depth and motion guides.";
    return "AMD FSR 2X is generating native Vulkan presentations.";
}
unsigned long long presentedFrames(){return nativePresentCount;}
void setSun(bool valid,const float*d,const float*c,const float*a,float strength,float ambientStrength){sunValid=valid&&d&&c;if(d)memcpy(sunDirection,d,12);normalize3(sunDirection);if(c)memcpy(sunColor,c,12);if(a)memcpy(skyAmbient,a,12);sunIntensity=strength;ambientIntensity=ambientStrength;}
void setFrameLighting(const HWModernMapLightEmitter *map,unsigned mapCount,const HWModernMissionLightEmitter *mission,unsigned missionCount,const HWModernDynamicLightEmitter *dynamic,unsigned dynamicCount,bool replaceMap,float environment,float authored,float reflectivity,float roughness,float exposure,float fxStrength,float) {
    environmentStrength=environment;lighting={};lighting.reflectivity=reflectivity;lighting.roughness=roughness;lighting.exposure=exposure;
    auto add=[&](const float*p,const float*d,const float*c,float intensity,float radius,float cone,float edge,unsigned type){if(type==3){for(unsigned j=0;j<3;j++)lighting.ambient[j]+=c[j]*intensity;return;}if(lighting.count>=32||intensity<=0||radius<=0)return;unsigned i=lighting.count++;auto ep=transform(sceneView,p[0],p[1],p[2],1),ed=transform(sceneView,d[0],d[1],d[2],0);for(unsigned j=0;j<3;j++){lighting.position[i][j]=ep[j];lighting.direction[i][j]=ed[j];lighting.color[i][j]=c[j];}normalize3(lighting.direction[i]);lighting.position[i][3]=radius;lighting.color[i][3]=intensity;lighting.direction[i][3]=std::cos(cone*.01745329252f);lighting.extra[i][0]=std::cos((cone+std::max(edge,.01f))*.01745329252f);lighting.extra[i][1]=float(type);};
    if(!replaceMap)for(unsigned i=0;map&&i<mapCount;i++){const auto&l=map[i];if(l.type!=0&&l.type!=5)add(l.renderPosition,l.renderDirection,l.color,l.intensity*authored,250000,l.coneAngle,l.edgeAngle,l.type==2?2:1);}
    for(unsigned i=0;mission&&i<missionCount;i++){const auto&l=mission[i];if(l.enabled)add(l.position,l.direction,l.color,l.intensity*authored,l.radius,l.coneAngle,l.edgeAngle,l.type);}
    for(unsigned i=0;dynamic&&i<dynamicCount;i++){const auto&l=dynamic[i];float p[3];for(unsigned j=0;j<3;j++)p[j]=l.shape==HW_MODERN_LIGHT_LINE?(l.position[j]+l.endPosition[j])*.5f:l.position[j];add(p,l.direction,l.color,l.intensity*fxStrength,l.radius,0,0,1);}
}
void shutdown() {
    readRasterMaterial=nullptr;nativeLiveMaterials.clear();nativeLiveTextures.clear();nativeLiveRayMaterials.clear();
    auto cancelledCaptures=std::move(frameCaptureRequests);frameCaptureRequests.clear();
    for(const auto &capture:cancelledCaptures)capture.callback(nullptr,0,0,capture.user);
    ready=false;opened=false;if(!device){shutdownNativeXess();shutdownNativeStreamline();if(instance){if(surface)vkDestroySurfaceKHR(instance,surface,nullptr);if(debugMessenger)vkDestroyDebugUtilsMessengerEXT(instance,debugMessenger,nullptr);vkDestroyInstance(instance,nullptr);}instance={};surface={};debugMessenger={};return;}
    vkDeviceWaitIdle(device);shutdownRays();textures.clear();materials.clear();aliases.clear();sharedMaterialImages.clear();white.reset();destroySwapchain();releaseNativeReconstruction();shutdownComposite();shutdownRasterLighting();
    shutdownBackgrounds();shutdownNativeEffectGuides();shutdownNativeXess();shutdownNativeStreamline();
    for(auto &f:frames){f.imageReferences.clear();f.retainedImages.clear();f.vertices.reset();f.indices.reset();f.constants.reset();f.readback.reset();f.backgroundVertices.reset();f.backgroundConstants.reset();if(f.descriptors)vkDestroyDescriptorPool(device,f.descriptors,nullptr);if(f.fence)vkDestroyFence(device,f.fence,nullptr);if(f.acquired)vkDestroySemaphore(device,f.acquired,nullptr);if(f.pool)vkDestroyCommandPool(device,f.pool,nullptr);f.descriptors={};f.fence={};f.acquired={};f.pool={};f.commands={};}
    for(auto module:{vertexShader,pixelShader,skyVS,skyPS,litPixelShader,shadowVertexShader,shadowPixelShader,effectPixelShader,litEffectPixelShader,glowPixelShader})if(module)vkDestroyShaderModule(device,module,nullptr);vertexShader=pixelShader=skyVS=skyPS=litPixelShader=shadowVertexShader=shadowPixelShader=effectPixelShader=litEffectPixelShader=glowPixelShader={};
    for(auto &sample:rasterSamplers){if(sample)vkDestroySampler(device,sample,nullptr);sample={};}
    if(sampler)vkDestroySampler(device,sampler,nullptr);if(comparisonSampler)vkDestroySampler(device,comparisonSampler,nullptr);sampler=comparisonSampler={};
    if(pipelineLayout)vkDestroyPipelineLayout(device,pipelineLayout,nullptr);pipelineLayout={};if(descriptorLayout)vkDestroyDescriptorSetLayout(device,descriptorLayout,nullptr);descriptorLayout={};if(uploadPool)vkDestroyCommandPool(device,uploadPool,nullptr);uploadPool={};
    if(fidelityModule){FreeLibrary(fidelityModule);fidelityModule={};fidelity={};}
    vkDestroyDevice(device,nullptr);device={};if(surface)vkDestroySurfaceKHR(instance,surface,nullptr);surface={};if(debugMessenger)vkDestroyDebugUtilsMessengerEXT(instance,debugMessenger,nullptr);debugMessenger={};vkDestroyInstance(instance,nullptr);instance={};physical={};queue={};frameIndex=0;
}
bool initialize(void *window,unsigned w,unsigned h) try {
    shutdown();if(!window||!w||!h)return false;
    nativeLastError.clear();nativeImagePeakBytes=0;testImageBudget=0;imageAllocationRetries=0;
    check(volkInitialize(),"load Vulkan driver");
    uint32_t loaderVersion=VK_API_VERSION_1_0;if(vkEnumerateInstanceVersion)check(vkEnumerateInstanceVersion(&loaderVersion),"query Vulkan loader version");
    if(loaderVersion<VK_API_VERSION_1_2)throw std::runtime_error("The installed Vulkan driver requires Vulkan 1.2 or newer");
    nativeInstanceVersion=std::min(loaderVersion,uint32_t(VK_API_VERSION_1_3));initializeNativeStreamline();
    std::vector<const char*> extensions={VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
    initializeNativeXess(extensions);
    for(const auto &requirements:nativeSlRequirements)for(unsigned i=0;i<requirements.vkNumInstanceExtensions;++i)appendExtension(extensions,requirements.vkInstanceExtensions[i]);
    VkApplicationInfo application{VK_STRUCTURE_TYPE_APPLICATION_INFO};application.pApplicationName="OpenHW";application.apiVersion=nativeInstanceVersion;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};info.pApplicationInfo=&application;
    const char*layer="VK_LAYER_KHRONOS_validation";char debug[4]{};bool validation=GetEnvironmentVariableA("HW_VULKAN_VALIDATION",debug,sizeof(debug))&&debug[0]=='1';
    if(validation){info.enabledLayerCount=1;info.ppEnabledLayerNames=&layer;appendExtension(extensions,VK_EXT_DEBUG_UTILS_EXTENSION_NAME);}
    info.enabledExtensionCount=unsigned(extensions.size());info.ppEnabledExtensionNames=extensions.data();
    check(vkCreateInstance(&info,nullptr,&instance),"create instance");volkLoadInstance(instance);
    if(validation){VkDebugUtilsMessengerCreateInfoEXT messenger{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};messenger.messageSeverity=VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT|VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;messenger.messageType=VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT|VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;messenger.pfnUserCallback=debugCallback;check(vkCreateDebugUtilsMessengerEXT(instance,&messenger,nullptr,&debugMessenger),"validation messenger");}
    VkWin32SurfaceCreateInfoKHR win32{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};win32.hinstance=GetModuleHandleW(nullptr);win32.hwnd=static_cast<HWND>(window);check(vkCreateWin32SurfaceKHR(instance,&win32,nullptr,&surface),"create Windows surface");
    uint32_t count=0;check(vkEnumeratePhysicalDevices(instance,&count,nullptr),"enumerate GPUs");std::vector<VkPhysicalDevice> candidates(count);check(vkEnumeratePhysicalDevices(instance,&count,candidates.data()),"enumerate GPUs");
    int best=-1;for(auto candidate:candidates){VkPhysicalDeviceProperties p;vkGetPhysicalDeviceProperties(candidate,&p);VkPhysicalDeviceFeatures features;vkGetPhysicalDeviceFeatures(candidate,&features);if(p.apiVersion<VK_API_VERSION_1_2||!features.shaderClipDistance||!features.textureCompressionBC)continue;
        uint32_t n=0;check(vkEnumerateDeviceExtensionProperties(candidate,nullptr,&n,nullptr),"device extensions");std::vector<VkExtensionProperties> available(n);check(vkEnumerateDeviceExtensionProperties(candidate,nullptr,&n,available.data()),"device extensions");bool swap=false;for(auto&e:available)if(!strcmp(e.extensionName,VK_KHR_SWAPCHAIN_EXTENSION_NAME))swap=true;if(!swap)continue;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate,&n,nullptr);std::vector<VkQueueFamilyProperties> families(n);vkGetPhysicalDeviceQueueFamilyProperties(candidate,&n,families.data());
        for(uint32_t i=0;i<n;++i){VkBool32 present=VK_FALSE;check(vkGetPhysicalDeviceSurfaceSupportKHR(candidate,i,surface,&present),"presentation support");int score=p.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU?2:1;if(present&&((families[i].queueFlags&(VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT))==(VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT))&&score>best){physical=candidate;family=i;properties=p;best=score;}}}
    if(!physical)throw std::runtime_error("No Vulkan 1.2 GPU with presentation, clip distances and BC textures");
    vkGetPhysicalDeviceMemoryProperties(physical,&memoryProperties);
    uint32_t familyCount=0;vkGetPhysicalDeviceQueueFamilyProperties(physical,&familyCount,nullptr);
    std::vector<VkQueueFamilyProperties> queueFamilies(familyCount);vkGetPhysicalDeviceQueueFamilyProperties(physical,&familyCount,queueFamilies.data());
    std::vector<VkBool32> presentation(familyCount);for(uint32_t i=0;i<familyCount;++i)check(vkGetPhysicalDeviceSurfaceSupportKHR(physical,i,surface,&presentation[i]),"queue presentation support");
    nativeQueues=planQueues(queueFamilies,presentation,family);
    float priorities[]={1,1,1,1};std::vector<VkDeviceQueueCreateInfo> queueInfos;
    for(uint32_t i=0;i<familyCount;++i)if(nativeQueues.counts[i]){VkDeviceQueueCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};info.queueFamilyIndex=i;info.queueCount=nativeQueues.counts[i];info.pQueuePriorities=priorities;queueInfos.push_back(info);}
    VkPhysicalDeviceFeatures enabled{};enabled.shaderClipDistance=VK_TRUE;enabled.textureCompressionBC=VK_TRUE;VkPhysicalDeviceFeatures availableFeatures{};vkGetPhysicalDeviceFeatures(physical,&availableFeatures);enabled=availableFeatures;enabled.shaderStorageImageReadWithoutFormat=availableFeatures.shaderStorageImageReadWithoutFormat;enabled.shaderStorageImageWriteWithoutFormat=availableFeatures.shaderStorageImageWriteWithoutFormat;const char*swapExtension=VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    // Optional native ray tracing uses the same production hit shaders and
    // descriptor-indexed four-channel material arrays as the DirectX backend.
    VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceAccelerationStructureFeaturesKHR acceleration{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
    VkPhysicalDeviceRayTracingPipelineFeaturesKHR rayPipeline{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR};
    VkPhysicalDeviceRayQueryFeaturesKHR rayQuery{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
    VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR derivatives{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_KHR};
    VkPhysicalDeviceVulkan11Features v11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    rayQuery.pNext=&v11;if(properties.apiVersion>=VK_API_VERSION_1_3)v11.pNext=&v13;
    std::vector<const char*> deviceExtensions{swapExtension};
    uint32_t extensionCount=0;check(vkEnumerateDeviceExtensionProperties(physical,nullptr,&extensionCount,nullptr),"ray extensions");
    std::vector<VkExtensionProperties> extensionProperties(extensionCount);check(vkEnumerateDeviceExtensionProperties(physical,nullptr,&extensionCount,extensionProperties.data()),"ray extensions");
    auto hasExtension=[&](const char*name){return std::any_of(extensionProperties.begin(),extensionProperties.end(),[&](const auto&e){return !strcmp(e.extensionName,name);});};
    const char*rayExtensions[]={VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME,VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,VK_KHR_RAY_QUERY_EXTENSION_NAME};
    if(hasExtension(VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME)){deviceExtensions.push_back(VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME);if(properties.apiVersion>=VK_API_VERSION_1_3)v13.pNext=&derivatives;else v11.pNext=&derivatives;}
    raySupported=properties.apiVersion>=VK_API_VERSION_1_2;for(auto name:rayExtensions)raySupported=raySupported&&hasExtension(name);
    v12.pNext=&v11;
    if(raySupported){v12.pNext=&acceleration;acceleration.pNext=&rayPipeline;rayPipeline.pNext=&rayQuery;}
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};features.pNext=&v12;vkGetPhysicalDeviceFeatures2(physical,&features);
    nativeFidelitySupported=enabled.shaderStorageImageReadWithoutFormat&&enabled.shaderStorageImageWriteWithoutFormat&&derivatives.computeDerivativeGroupLinear;
    raySupported=raySupported&&v12.bufferDeviceAddress&&v12.shaderSampledImageArrayNonUniformIndexing&&v12.descriptorBindingPartiallyBound&&v12.scalarBlockLayout&&enabled.shaderStorageImageReadWithoutFormat&&enabled.shaderStorageImageWriteWithoutFormat&&acceleration.accelerationStructure&&rayPipeline.rayTracingPipeline&&rayQuery.rayQuery;
    if(raySupported)for(auto name:rayExtensions)deviceExtensions.push_back(name);else v12.pNext=&v11;
    bool slCompatible=nativeSlInitialized;
    for(const auto &requirements:nativeSlRequirements)for(unsigned i=0;i<requirements.vkNumDeviceExtensions;++i)
        slCompatible=slCompatible&&hasExtension(requirements.vkDeviceExtensions[i]);
    if(!slCompatible)shutdownNativeStreamline();
    for(const auto &requirements:nativeSlRequirements)for(unsigned i=0;i<requirements.vkNumDeviceExtensions;++i)appendExtension(deviceExtensions,requirements.vkDeviceExtensions[i]);
    if(nativeXessSupported){uint32_t count=0;const char *const *required=nullptr;
        nativeXessSupported=nativeXessResult(nativeXess.deviceExtensions(instance,physical,&count,&required),"query device extensions");
        for(unsigned i=0;i<count&&nativeXessSupported;++i)nativeXessSupported=hasExtension(required[i]);
        if(nativeXessSupported)for(unsigned i=0;i<count;++i)appendExtension(deviceExtensions,required[i]);}
    void *requestedFeatures=&features;
    if(nativeXessSupported)nativeXessSupported=nativeXessResult(nativeXess.deviceFeatures(instance,physical,&requestedFeatures),"query device features");
    VkDeviceCreateInfo create{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};create.queueCreateInfoCount=unsigned(queueInfos.size());create.pQueueCreateInfos=queueInfos.data();create.enabledExtensionCount=unsigned(deviceExtensions.size());create.ppEnabledExtensionNames=deviceExtensions.data();create.pNext=requestedFeatures;
    check(vkCreateDevice(physical,&create,nullptr,&device),"create device");volkLoadDevice(device);setNativeStreamlineDevice();vkGetDeviceQueue(device,family,0,&queue);vkGetDeviceQueue(device,nativeQueues.present.family,nativeQueues.present.index,&nativePresentQueue);vkGetDeviceQueue(device,nativeQueues.acquire.family,nativeQueues.acquire.index,&nativeAcquireQueue);vkGetDeviceQueue(device,nativeQueues.async.family,nativeQueues.async.index,&nativeAsyncQueue);
    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pool.queueFamilyIndex=family;pool.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;check(vkCreateCommandPool(device,&pool,nullptr,&uploadPool),"upload pool");
    std::vector<VkDescriptorSetLayoutBinding> bindings;for(unsigned i=0;i<5;++i)bindings.push_back({i,i==2?VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,1,VK_SHADER_STAGE_ALL_GRAPHICS,nullptr});for(unsigned i=0;i<12;++i)bindings.push_back({16+i,(i==3||i==4)?VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,1,VK_SHADER_STAGE_ALL_GRAPHICS,nullptr});for(unsigned i=0;i<2;++i)bindings.push_back({32+i,VK_DESCRIPTOR_TYPE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr});
    VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};layout.bindingCount=unsigned(bindings.size());layout.pBindings=bindings.data();check(vkCreateDescriptorSetLayout(device,&layout,nullptr,&descriptorLayout),"descriptor layout");
    VkPipelineLayoutCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pipelineInfo.setLayoutCount=1;pipelineInfo.pSetLayouts=&descriptorLayout;check(vkCreatePipelineLayout(device,&pipelineInfo,nullptr,&pipelineLayout),"pipeline layout");
    VkSamplerCreateInfo sample{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};sample.magFilter=sample.minFilter=VK_FILTER_LINEAR;sample.mipmapMode=VK_SAMPLER_MIPMAP_MODE_LINEAR;sample.addressModeU=sample.addressModeV=sample.addressModeW=VK_SAMPLER_ADDRESS_MODE_REPEAT;sample.maxLod=VK_LOD_CLAMP_NONE;check(vkCreateSampler(device,&sample,nullptr,&sampler),"sampler");sample.compareEnable=VK_TRUE;sample.compareOp=VK_COMPARE_OP_LESS_OR_EQUAL;sample.addressModeU=sample.addressModeV=sample.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;sample.mipmapMode=VK_SAMPLER_MIPMAP_MODE_NEAREST;check(vkCreateSampler(device,&sample,nullptr,&comparisonSampler),"comparison sampler");
    for(unsigned index=0;index<rasterSamplers.size();++index){
        const unsigned filter=index/4,bits=filter>=12?(filter-12)<<1:filter;
        VkSamplerCreateInfo state{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};state.minFilter=(bits&4)?VK_FILTER_LINEAR:VK_FILTER_NEAREST;state.magFilter=(bits&2)?VK_FILTER_LINEAR:VK_FILTER_NEAREST;state.mipmapMode=(bits&1)?VK_SAMPLER_MIPMAP_MODE_LINEAR:VK_SAMPLER_MIPMAP_MODE_NEAREST;
        state.addressModeU=(index&1)?VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE:VK_SAMPLER_ADDRESS_MODE_REPEAT;state.addressModeV=(index&2)?VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE:VK_SAMPLER_ADDRESS_MODE_REPEAT;state.addressModeW=VK_SAMPLER_ADDRESS_MODE_REPEAT;state.maxLod=filter>=12?0:VK_LOD_CLAMP_NONE;
        if(filter>=8&&filter<12){state.minFilter=state.magFilter=VK_FILTER_LINEAR;state.mipmapMode=VK_SAMPLER_MIPMAP_MODE_LINEAR;state.anisotropyEnable=availableFeatures.samplerAnisotropy;state.maxAnisotropy=std::min(float(2u<<(filter-8)),properties.limits.maxSamplerAnisotropy);}
        check(vkCreateSampler(device,&state,nullptr,&rasterSamplers[index]),"native texture sampler");
    }
    for(auto &f:frames){check(vkCreateCommandPool(device,&pool,nullptr,&f.pool),"frame command pool");VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};allocate.commandPool=f.pool;allocate.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;allocate.commandBufferCount=1;check(vkAllocateCommandBuffers(device,&allocate,&f.commands),"frame commands");VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};fence.flags=VK_FENCE_CREATE_SIGNALED_BIT;check(vkCreateFence(device,&fence,nullptr,&f.fence),"frame fence");VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};check(vkCreateSemaphore(device,&semaphore,nullptr,&f.acquired),"acquire semaphore");
        VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,65536},{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,163840},{VK_DESCRIPTOR_TYPE_SAMPLER,32768},{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,32768},{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,4096},{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,65536},{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,8}};VkDescriptorPoolCreateInfo descriptors{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};descriptors.maxSets=16384;descriptors.poolSizeCount=raySupported?7:6;descriptors.pPoolSizes=sizes;check(vkCreateDescriptorPool(device,&descriptors,nullptr,&f.descriptors),"frame descriptors");}
    vertexShader=shader(shaders::FullVS,sizeof(shaders::FullVS));pixelShader=shader(shaders::FullPS,sizeof(shaders::FullPS));litPixelShader=shader(shaders::LitPS,sizeof(shaders::LitPS));shadowVertexShader=shader(shaders::FullShadowVS,sizeof(shaders::FullShadowVS));shadowPixelShader=shader(shaders::FullShadowPS,sizeof(shaders::FullShadowPS));effectPixelShader=shader(shaders::EffectPS,sizeof(shaders::EffectPS));litEffectPixelShader=shader(shaders::LitEffectPS,sizeof(shaders::LitEffectPS));glowPixelShader=shader(shaders::GlowPS,sizeof(shaders::GlowPS));skyVS=shader(shaders::SkyVS,sizeof(shaders::SkyVS));skyPS=shader(shaders::SkyPS,sizeof(shaders::SkyPS));
    const unsigned pixel=~0u;white=rgba(1,1,&pixel);if(!createSwapchain(w,h))throw std::runtime_error("Vulkan surface is minimized");
    lighting={};lighting.reflectivity=1;lighting.roughness=.65f;lighting.exposure=1;ready=true;
    HW_DIAG_FPRINTF(stderr,"[Vulkan] Native device: %s; ray tracing %s, FSR %s, interpolation queues %s.\n",properties.deviceName,raySupported?"available":"unavailable",nativeFidelitySupported?"available":"unavailable",nativeQueues.interpolation?"available":"unavailable");return true;
} catch(const std::exception&e){HW_DIAG_FPRINTF(stderr,"[Vulkan] Initialization failed: %s\n",e.what());shutdown();return false;}

void sweepMaterialAliases() {
    for(auto alias=aliases.begin();alias!=aliases.end();){const auto &value=alias->second;
        const bool live=std::any_of(materials.begin(),materials.end(),[&](const auto &entry){return entry.second.backing==value.backing;});
        if(!live)alias=aliases.erase(alias);else ++alias;
    }
}
void registerMaterial(const void *id,const char *key,unsigned w,unsigned h,const unsigned*,const unsigned *e,const unsigned *n,const unsigned *o) {
    if(!active()||!id)return;
    Material m;m.backing=std::make_shared<MaterialBacking>();auto &backing=*m.backing;backing.width=w;backing.height=h;backing.rm=o&&key&&strstr(key,"|rm-material");m.rm=backing.rm;
    const unsigned *channels[]={e,n,o};
    for(unsigned channel=0;channel<3;++channel)if(channels[channel]){
        if(channel==0&&!std::any_of(e,e+size_t(w)*h,[](unsigned pixel){return(pixel&0x00ffffffu)!=0;}))continue;
        backing.channels|=1u<<channel;
        // Runtime materials already live in the shared lossless CPU store.
        // Standalone GPU harnesses may provide small local fallback inputs.
        if(!readRasterMaterial)backing.fallback[channel].assign(channels[channel],channels[channel]+size_t(w)*h);
    }
    materials[id]=m;if(key&&*key)aliases[key]=m;sweepMaterialAliases();
}
bool aliasMaterial(const void*id,const char*key){if(!id||!key)return false;auto found=aliases.find(key);if(found==aliases.end())return false;materials[id]=found->second;sweepMaterialAliases();return true;}
void unregisterMaterial(const void*id){if(!device)return;vkDeviceWaitIdle(device);materials.erase(id);sweepMaterialAliases();}
void beginFrame(unsigned w,unsigned h) {
    nativeRayFrameSubmitted=false;
    nativePendingReconstruction=false;
    if(!ready||opened||!w||!h)return;
    try{if(recreate||w!=extent.width||h!=extent.height)if(!createSwapchain(w,h))return;
        auto &f=frames[frameIndex];check(vkWaitForFences(device,1,&f.fence,VK_TRUE,UINT64_MAX),"wait frame");f.imageReferences.clear();f.retainedImages.clear();
        for(auto it=textures.begin();it!=textures.end();)if(!gTextures.count(it->first))it=textures.erase(it);else ++it;
        check(vkResetCommandPool(device,f.pool,0),"reset frame commands");check(vkResetDescriptorPool(device,f.descriptors,0),"reset descriptors");f.rasterDescriptors.clear();
        rayScene=nullptr;compositeScene=nullptr;rasterLightsConfigured=false;
        const auto now=std::chrono::steady_clock::now();if(previousNativeFrame!=std::chrono::steady_clock::time_point{})nativeFrameDelta=float(std::clamp(std::chrono::duration<double,std::milli>(now-previousNativeFrame).count(),.1,1000.));previousNativeFrame=now;
        hwglBeginFrame(extent.width,extent.height,frameIndex);opened=true;
    }catch(const std::exception&e){nativeLastError=e.what();HW_DIAG_FPRINTF(stderr,"[Vulkan] Begin frame failed: %s\n",e.what());ready=false;}
}

bool requestFrameCapture(HWModernFrameCapture callback,void *user) {
    if(!ready||!callback)return false;
    VkSurfaceCapabilitiesKHR capabilities{};
    if(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical,surface,&capabilities)!=VK_SUCCESS||!(capabilities.supportedUsageFlags&VK_IMAGE_USAGE_TRANSFER_SRC_BIT))return false;
    if(format!=VK_FORMAT_B8G8R8A8_UNORM&&format!=VK_FORMAT_R8G8B8A8_UNORM)return false;
    frameCaptureRequests.push_back({callback,user});return true;
}
bool present() try {
    if(!ready||!opened)return false;auto &f=frames[frameIndex];++nativeFrameSerial;
    prepareRasterMaterialResidency();
    // Resolve every texture before command recording: uploads submit their own
    // commands and finish before this replay references the resulting images.
    for(const auto&c:gCommands){f.retain(texture(c.state.texture));f.retain(texture(c.state.engineIdleTexture));if(c.skyNorthTexture)f.retain(texture(c.skyNorthTexture));if(c.skySouthTexture)f.retain(texture(c.skySouthTexture));}
    for(const auto &c:gCommands)for(auto identity:{c.state.materialIdentity,c.state.engineIdleMaterial}){
        const auto material=materialImages(identity);f.retain(material.emission);f.retain(material.normal);f.retain(material.orm);}
    reflectionSky=0;for(const auto&c:gCommands)if(c.type==RasterCommand::MissionSky){reflectionSky=c.state.texture;memcpy(lighting.skyRows,c.skyConstants,sizeof(lighting.skyRows));lighting.skyRows[1][3]=environmentStrength;break;}
    prepareComposite();prepareRays();prepareRasterLighting();prepareBackgrounds(f);prepareNativeEffectGuides();
    uint32_t imageIndex=0;auto acquired=nativeAcquireImage(f.acquired,&imageIndex);
    if(acquired==VK_ERROR_OUT_OF_DATE_KHR){recreate=true;hwglEndFrame();opened=false;return true;}
    if(acquired!=VK_SUBOPTIMAL_KHR)check(acquired,"acquire image");else recreate=true;
    f.vertices.reserve(gFrameVertices.size()*sizeof(RasterVertex),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);f.indices.reserve(gFrameIndices.size()*4,VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    if(!gFrameVertices.empty())memcpy(f.vertices.mapped,gFrameVertices.data(),gFrameVertices.size()*sizeof(RasterVertex));if(!gFrameIndices.empty())memcpy(f.indices.mapped,gFrameIndices.data(),gFrameIndices.size()*4);
    const RasterUniformLayout uniformLayout;
    f.constants.reserve(std::max<size_t>(1,gCommands.size()+hwlegacyd3d12::missionShadowBatches.size())*uniformLayout.stride,VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;check(vkBeginCommandBuffer(f.commands,&begin),"begin frame commands");
    recordRays(f.commands);recordRasterShadows(f.commands,f);
    VkRenderPassBeginInfo pass{};beginRaster(f.commands,pass);
    for(size_t i=0;i<gCommands.size();++i){const auto&c=gCommands[i];captureSnapshot(f.commands,pass,i);
        if(c.type==RasterCommand::Clear){VkClearAttachment clear[2]{};unsigned count=0;if(c.clearMask&GL_COLOR_BUFFER_BIT){clear[count].aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;memcpy(clear[count].clearValue.color.float32,c.clearColor,16);++count;}if(c.clearMask&GL_DEPTH_BUFFER_BIT){clear[count].aspectMask=VK_IMAGE_ASPECT_DEPTH_BIT;clear[count++].clearValue.depthStencil.depth=c.clearDepth;}VkClearRect rect{{{0,0},extent},0,1};if(count)vkCmdClearAttachments(f.commands,count,clear,1,&rect);if((c.clearMask&GL_DEPTH_BUFFER_BIT)&&i<gSnapshots[HW_LEGACY_RASTER_WORLD])clearNativeEffectGuides(f.commands);continue;}
        if(c.type==RasterCommand::BackgroundMesh){recordBackground(f,c);continue;}
        const bool sky=c.type==RasterCommand::MissionSky;
        const bool effects=gFrameGenerationGuidesEnabled&&isEffectGuideDraw(c,i,std::min(gSnapshots[HW_LEGACY_RASTER_WORLD],gCommands.size()));
        const unsigned guide=effects?(gTrackEngineGlow&&c.glowMotionValid&&!hwlegacyd3d12::missionCaster(c)?2u:1u):0u;
        auto descriptors=rasterDescriptors(c,i,f);
        bindRasterDescriptors(f.commands,descriptors,i,false);vkCmdBindPipeline(f.commands,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline(c,sky,false,guide));
        VkViewport viewport{float(c.state.viewport[0]),float(int(extent.height)-c.state.viewport[1]-c.state.viewport[3]),float(c.state.viewport[2]),float(c.state.viewport[3]),0,1};vkCmdSetViewport(f.commands,0,1,&viewport);
        int left=0,top=0,right=int(extent.width),bottom=int(extent.height);if(c.state.scissor){left=std::clamp(c.state.scissorBox[0],0,right);top=std::clamp(int(extent.height)-c.state.scissorBox[1]-c.state.scissorBox[3],0,bottom);right=std::clamp(c.state.scissorBox[0]+c.state.scissorBox[2],left,right);bottom=std::clamp(int(extent.height)-c.state.scissorBox[1],top,bottom);}VkRect2D scissor{{left,top},{unsigned(right-left),unsigned(bottom-top)}};vkCmdSetScissor(f.commands,0,1,&scissor);
        if(sky)vkCmdDraw(f.commands,3,1,0,0);else{VkDeviceSize offset=0;vkCmdBindVertexBuffers(f.commands,0,1,&f.vertices.handle,&offset);if(c.indexCount){vkCmdBindIndexBuffer(f.commands,f.indices.handle,0,VK_INDEX_TYPE_UINT32);vkCmdDrawIndexed(f.commands,unsigned(c.indexCount),1,unsigned(c.firstIndex),int(c.firstVertex),0);}else vkCmdDraw(f.commands,unsigned(c.vertexCount),1,unsigned(c.firstVertex),0);}
    }
    captureSnapshot(f.commands,pass,gCommands.size());
    vkCmdEndRenderPass(f.commands);recordComposite(f.commands,imageIndex);
    const bool captureFrame=testReadback||!frameCaptureRequests.empty();
    if(captureFrame){
        f.readback.reserve(size_t(extent.width)*extent.height*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        barrier(f.commands,swapImages[imageIndex],usingFidelitySwapchain()?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT);
        VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={extent.width,extent.height,1};vkCmdCopyImageToBuffer(f.commands,swapImages[imageIndex],VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,f.readback.handle,1,&copy);
        barrier(f.commands,swapImages[imageIndex],VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,usingFidelitySwapchain()?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,VK_ACCESS_TRANSFER_READ_BIT,0);
        VkBufferMemoryBarrier host{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;host.srcQueueFamilyIndex=host.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;host.buffer=f.readback.handle;host.size=VK_WHOLE_SIZE;vkCmdPipelineBarrier(f.commands,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,0,nullptr,1,&host,0,nullptr);
    }
    check(vkEndCommandBuffer(f.commands),"end frame commands");
    VkPipelineStageFlags stage=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.waitSemaphoreCount=1;submit.pWaitSemaphores=&f.acquired;submit.pWaitDstStageMask=&stage;submit.commandBufferCount=1;submit.pCommandBuffers=&f.commands;submit.signalSemaphoreCount=1;submit.pSignalSemaphores=&presentSemaphores[imageIndex];
    check(vkResetFences(device,1,&f.fence),"reset frame fence");check(vkQueueSubmit(queue,1,&submit,f.fence),"submit frame");
    nativeRayFrameSubmitted=rayOutputValid;nativeReconstructionActive=nativePendingReconstruction;
    commitNativeEffectGuides();
    if(captureFrame)check(vkWaitForFences(device,1,&f.fence,VK_TRUE,UINT64_MAX),"readback fence");
    if(!frameCaptureRequests.empty()){
        std::vector<unsigned char> rgb(size_t(extent.width)*extent.height*3);
        const auto source=static_cast<const unsigned char*>(f.readback.mapped);const bool bgra=format==VK_FORMAT_B8G8R8A8_UNORM;
        for(unsigned y=0;y<extent.height;++y)for(unsigned x=0;x<extent.width;++x){const size_t from=(size_t(y)*extent.width+x)*4,to=(size_t(extent.height-1-y)*extent.width+x)*3;rgb[to]=source[from+(bgra?2:0)];rgb[to+1]=source[from+1];rgb[to+2]=source[from+(bgra?0:2)];}
        auto captures=std::move(frameCaptureRequests);frameCaptureRequests.clear();
        for(const auto &capture:captures){auto pixels=rgb;capture.callback(pixels.data(),extent.width,extent.height,capture.user);}
    }
    VkPresentInfoKHR presentInfo{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};presentInfo.waitSemaphoreCount=1;presentInfo.pWaitSemaphores=&presentSemaphores[imageIndex];presentInfo.swapchainCount=1;presentInfo.pSwapchains=&swapchain;presentInfo.pImageIndices=&imageIndex;
    auto presented=nativePresent(&presentInfo);if(presented==VK_ERROR_OUT_OF_DATE_KHR||presented==VK_SUBOPTIMAL_KHR)recreate=true;else check(presented,"present frame");
    if(nativeFrameSerial%120==1){size_t resident=0;std::unordered_set<const MaterialBacking*> seen;for(const auto &entry:materials)if(entry.second.backing&&seen.insert(entry.second.backing.get()).second&&entry.second.backing->resident)++resident;
        HW_DIAG_FPRINTF(stderr,"[VulkanMemory] Registered material identities=%zu, resident raster sets=%zu, ray sets=%zu, tracked image memory=%llu MiB (peak %llu MiB).\n",materials.size(),resident,rayMaterials.size(),nativeImageBytes/(1024*1024),nativeImagePeakBytes/(1024*1024));}
    hwglEndFrame();opened=false;frameIndex=(frameIndex+1)%3;return true;
}catch(const std::exception&e){nativeLastError=e.what();HW_DIAG_FPRINTF(stderr,"[Vulkan] Frame failed: %s\n",e.what());if(opened)hwglEndFrame();opened=false;ready=false;return false;}
} // namespace hwvulkan
#endif

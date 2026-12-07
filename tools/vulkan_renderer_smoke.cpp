// Hidden synthetic GPU verification: no game, assets, profile or desktop input.
#include "../src/Modern/LegacyD3D12GL.cpp"
#include <iostream>
#include <DirectXPackedVector.h>
static void require(bool condition,const char *message){if(!condition)throw std::runtime_error(message);}
static unsigned rasterMaterialReads=0;
static bool readFleetRasterMaterial(const void*,hwmodern::RayMaterialImage &result) {
    ++rasterMaterialReads;result={};result.width=result.height=1024;result.levels=1;
    const unsigned pixels[]={0xff80c0ffu,0xff010101u,0xffff8080u,0xff0080ffu};
    for(unsigned layer=0;layer<4;++layer){hwmodern::RayMaterialMip mip;mip.width=mip.height=1024;mip.layer=layer;mip.bytes.resize(1024*1024*4);for(size_t offset=0;offset<mip.bytes.size();offset+=4)memcpy(mip.bytes.data()+offset,&pixels[layer],4);result.mips.push_back(std::move(mip));}
    return true;
}
static std::vector<unsigned char> readNativeImage(const hwvulkan::ImagePtr &image,unsigned width,unsigned height,unsigned bytesPerPixel,VkImageLayout layout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
    hwvulkan::Buffer readback;readback.reserve(size_t(width)*height*bytesPerPixel,VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};allocate.commandPool=hwvulkan::uploadPool;allocate.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;allocate.commandBufferCount=1;
    VkCommandBuffer commands{};hwvulkan::check(vkAllocateCommandBuffers(hwvulkan::device,&allocate,&commands),"allocate verification copy");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};hwvulkan::check(vkBeginCommandBuffer(commands,&begin),"begin verification copy");
    hwvulkan::barrier(commands,image->handle,layout,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT);
    VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={width,height,1};vkCmdCopyImageToBuffer(commands,image->handle,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,readback.handle,1,&copy);
    hwvulkan::barrier(commands,image->handle,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,layout,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_ACCESS_TRANSFER_READ_BIT,VK_ACCESS_SHADER_READ_BIT);
    VkBufferMemoryBarrier host{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;host.srcQueueFamilyIndex=host.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;host.buffer=readback.handle;host.size=VK_WHOLE_SIZE;vkCmdPipelineBarrier(commands,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,0,nullptr,1,&host,0,nullptr);
    hwvulkan::check(vkEndCommandBuffer(commands),"end verification copy");VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&commands;
    hwvulkan::check(vkQueueSubmit(hwvulkan::queue,1,&submit,VK_NULL_HANDLE),"submit verification copy");hwvulkan::check(vkQueueWaitIdle(hwvulkan::queue),"wait verification copy");
    auto data=static_cast<const unsigned char*>(readback.mapped);std::vector<unsigned char> result(data,data+size_t(width)*height*bytesPerPixel);vkFreeCommandBuffers(hwvulkan::device,hwvulkan::uploadPool,1,&commands);return result;
}
int main(int argc,char **argv) try {
    {std::vector<VkQueueFamilyProperties> families(3);families[0].queueFlags=VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT|VK_QUEUE_TRANSFER_BIT;families[0].queueCount=2;families[1].queueFlags=VK_QUEUE_COMPUTE_BIT|VK_QUEUE_TRANSFER_BIT;families[1].queueCount=1;families[2].queueFlags=VK_QUEUE_TRANSFER_BIT;families[2].queueCount=1;
    auto split=hwvulkan::planQueues(families,{VK_TRUE,VK_FALSE,VK_FALSE},0);require(split.interpolation&&split.present.family==0&&split.present.index==1&&split.async.family==1&&split.acquire.family==2,"split-family AMD/Intel queue allocation");
    families[2].queueCount=0;auto limited=hwvulkan::planQueues(families,{VK_TRUE,VK_FALSE,VK_FALSE},0);require(!limited.interpolation&&limited.counts[0]==1,"insufficient queues preserve the native raster renderer");}

    HWND window=CreateWindowExW(0,L"STATIC",L"OpenHW Vulkan verification",WS_POPUP,0,0,64,64,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    require(window!=nullptr,"create hidden synthetic window");
    for(int cycle=0;cycle<2;++cycle){
        require(hwvulkan::initialize(window,64,64),"initialize Vulkan");
        if(argc==3&&std::string(argv[1])=="--owned-backgrounds"){
            unsigned scenes=0,draws=0;
            for(const auto &entry:std::filesystem::directory_iterator(argv[2])){
                if(entry.path().filename().string().find("_scene.bin")==std::string::npos)continue;
                std::ifstream input(entry.path(),std::ios::binary);auto word=[&](){unsigned value=0;input.read(reinterpret_cast<char*>(&value),4);require(bool(input),"owned native background record");return value;};
                char signature[8];input.read(signature,8);require(!memcmp(signature,"RMSC3\0\0\0",8),"owned native background signature");
                const unsigned textures=word(),programs=word(),count=word();require(textures<=4096&&programs<=128&&count<=65536,"owned native background counts");
                for(unsigned i=0;i<textures;++i){const auto width=word(),height=word(),bytes=word();require(uint64_t(width)*height*4==bytes,"owned native background texture extent");input.seekg(bytes,std::ios::cur);}
                std::vector<unsigned> identities;for(unsigned i=0;i<programs;++i){const auto bytes=word();require(bytes<=2*1024*1024,"owned native program extent");std::vector<char> code(bytes);input.read(code.data(),bytes);auto identity=hwglCreateBackgroundProgram(code.data(),code.size());require(identity!=0,"owned dual shader program");identities.push_back(identity);}
                for(unsigned i=0;i<count;++i){const auto program=word(),flags=word(),vertices=word(),frames=word();require(program<identities.size()&&vertices<=1000000&&frames<=1024,"owned native background draw extent");require(hwvulkan::backgroundPipeline(identities[program],flags)!=VK_NULL_HANDLE,"owned native background pipeline");input.seekg(2*4+3*4+10*4+512*4+uint64_t(frames)*16*4+uint64_t(vertices)*80,std::ios::cur);++draws;}
                require(input.peek()==std::char_traits<char>::eof(),"owned native background trailing data");++scenes;
            }
            require(scenes==16&&draws>0,"complete owned campaign native background material coverage");std::cout<<"Vulkan owned backgrounds: "<<scenes<<" scenes / "<<draws<<" native material pipelines validated\n";
        }
        require(!hwlegacyd3d11::active()&&!r.root,"Vulkan must not create a DirectX renderer");
        hwvulkan::testReadback=true;
        const float sun[]={0,0,1},color[]={1,1,1},ambient[]={.05f,.05f,.05f};hwvulkan::setSun(true,sun,color,ambient,1,1);
        static int identity;const unsigned normals[]={0xffff8080u,0xff008080u},controls[]={0xff0080ffu,0xff0080ffu};
        hwvulkan::registerMaterial(&identity,"synthetic|rm-material",2,1,nullptr,nullptr,normals,controls);
        for(unsigned frame=0;frame<9;++frame){
            unsigned size=frame<5?64:96;if(frame==5)SetWindowPos(window,nullptr,0,0,size,size,SWP_NOACTIVATE|SWP_NOZORDER);
            hwvulkan::beginFrame(size,size);require(hwvulkan::frameOpen(),"open Vulkan frame");
            hwglClearColor(0,0,0,1);hwglClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
            hwglMatrixMode(GL_PROJECTION);hwglLoadIdentity();hwglMatrixMode(GL_MODELVIEW);hwglLoadIdentity();float view[16];hwglGetFloatv(GL_MODELVIEW_MATRIX,view);hwvulkan::beginScene(view);
            hwglTranslatef(0,0,-.25f);hwglEnable(GL_LIGHTING);hwglEnable(GL_LIGHT0);hwglDisable(GL_CULL_FACE);hwglColor4f(1,1,1,1);hwglNormal3f(0,0,1);hwglSurfaceMaterial(&identity);
            hwglBegin(GL_QUADS);hwglTexCoord2f(0,0);hwglVertex3f(-.9f,-.9f,0);hwglTexCoord2f(1,0);hwglVertex3f(.9f,-.9f,0);hwglTexCoord2f(1,1);hwglVertex3f(.9f,.9f,0);hwglTexCoord2f(0,1);hwglVertex3f(-.9f,.9f,0);hwglEnd();hwvulkan::endScene();
            hwglLoadIdentity();hwglDisable(GL_LIGHTING);hwglDisable(GL_TEXTURE_2D);hwglEnable(GL_CULL_FACE);hwglCullFace(GL_BACK);
            auto marker=[](float bottom,float top){hwglBegin(GL_QUADS);hwglVertex2f(-.8f,bottom);hwglVertex2f(-.4f,bottom);hwglVertex2f(-.4f,top);hwglVertex2f(-.8f,top);hwglEnd();};
            hwglColor4f(1,0,0,1);marker(.75f,.95f);hwglColor4f(0,0,1,1);marker(-.95f,-.75f);
            unsigned pixels[64];for(auto&p:pixels)p=0xff00ff00u;hwglRasterPos2f(.5f,.5f);hwglDrawPixels(8,8,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
            if(frame==0){const auto repeated=gCommands.back();for(unsigned draw=0;draw<16000;++draw)gCommands.push_back(repeated);}
            std::vector<unsigned char> captured;
            if(frame==0)require(hwvulkan::requestFrameCapture([](unsigned char *rgb,unsigned w,unsigned h,void *user){require(rgb!=nullptr,"completed-frame capture pixels");static_cast<std::vector<unsigned char>*>(user)->assign(rgb,rgb+size_t(w)*h*3);},&captured),"queue native screenshot");
            auto &slot=hwvulkan::frames[hwvulkan::frameIndex];require(hwvulkan::present(),"present Vulkan frame");
            if(frame==0){require(slot.rasterDescriptors.size()<10,"repeated draws reuse native descriptors");require(captured.size()==64*64*3,"native screenshot dimensions");require(captured[(59*64+12)*3]>240&&captured[(5*64+12)*3+2]>240,"native screenshot channels and legacy row orientation");}
            require(hwvulkan::textures.size()<=4,"transient DrawPixels/movie textures remain bounded");
            auto at=[&](unsigned x,unsigned y,unsigned c){if(hwvulkan::format==VK_FORMAT_B8G8R8A8_UNORM&&c!=1)c=2-c;return static_cast<const unsigned char*>(slot.readback.mapped)[(size_t(y)*hwvulkan::extent.width+x)*4+c];};
            const unsigned w=hwvulkan::extent.width,h=hwvulkan::extent.height;
            require(at(w*3/16,h*5/64,0)>240&&at(w*3/16,h*59/64,2)>240,"upright UI and front-face winding");
            require(at(w*13/16,h*3/16,1)>240,"upright pretransformed pixels");
            auto lit=at(w/4,h/2,0),dark=at(w*3/4,h/2,0);require(lit>dark+40,"per-pixel normal-map lighting contrast");
            if(frame==0)std::cout<<"Vulkan normal-map pixels: "<<unsigned(lit)<<" / "<<unsigned(dark)<<'\n';
        }
        {
            // A loaded fleet whose eager auxiliary maps alone would require
            // 24 GiB must not allocate VRAM until individual materials draw.
            std::vector<int> identities(2048);std::vector<unsigned> pixels(1024*1024,0xff010101u);
            hwvulkan::setRasterMaterialReader(readFleetRasterMaterial);rasterMaterialReads=0;const auto before=hwvulkan::nativeImageBytes;
            for(unsigned i=0;i<identities.size();++i)hwvulkan::registerMaterial(&identities[i],nullptr,1024,1024,nullptr,pixels.data(),pixels.data(),pixels.data());
            require(hwvulkan::nativeImageBytes==before&&rasterMaterialReads==0,"loaded fleet registration must not allocate GPU material maps");
            hwvulkan::testImageBudget=before+28ull*1024*1024;const auto retries=hwvulkan::imageAllocationRetries;
            auto drawMaterial=[&](unsigned index){hwvulkan::beginFrame(96,96);hwglClearColor(0,0,0,1);hwglClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);hwglMatrixMode(GL_PROJECTION);hwglLoadIdentity();hwglMatrixMode(GL_MODELVIEW);hwglLoadIdentity();hwglDisable(GL_LIGHTING);hwglDisable(GL_TEXTURE_2D);hwglDisable(GL_BLEND);hwglDisable(GL_DEPTH_TEST);hwglDisable(GL_CULL_FACE);hwglSurfaceMaterial(&identities[index]);hwglColor4f(1,1,1,1);hwglBegin(GL_QUADS);hwglVertex2f(-1,-1);hwglVertex2f(1,-1);hwglVertex2f(1,1);hwglVertex2f(-1,1);hwglEnd();require(hwvulkan::present(),"visible fleet material under a bounded image budget");require(hwvulkan::nativeImageBytes<=hwvulkan::testImageBudget,"native images respect the injected VRAM budget");const auto maps=hwvulkan::materialImages(&identities[index]);require(maps.normal&&maps.normal->allocatedBytes>=1024*1024*4,"visible normal maps retain full authored resolution");};
            for(unsigned i=0;i<6;++i)drawMaterial(i);
            require(rasterMaterialReads==6&&hwvulkan::imageAllocationRetries>retries,"allocation pressure evicts unused full-quality materials and retries");
            require(!hwvulkan::materials.at(&identities[0]).backing->resident,"old fleet view is evicted under pressure");drawMaterial(0);require(rasterMaterialReads==7,"an evicted fleet material restores from the lossless CPU source");
            hwvulkan::testImageBudget=0;hwvulkan::setRasterMaterialReader(nullptr);hwglSurfaceMaterial(nullptr);
            for(auto &identity:identities)hwvulkan::unregisterMaterial(&identity);
            std::cout<<"Vulkan fleet residency: 2048 loaded 1024x1024 materials, zero registration VRAM, 7 full-resolution visible uploads, bounded eviction/reload\n";
        }
        hwvulkan::beginFrame(96,96);hwglClearColor(0,0,0,1);hwglClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        hwglMatrixMode(GL_PROJECTION);hwglLoadIdentity();hwglMatrixMode(GL_MODELVIEW);hwglLoadIdentity();hwglDisable(GL_LIGHTING);hwglDisable(GL_TEXTURE_2D);hwglDisable(GL_CULL_FACE);hwglDisable(GL_DEPTH_TEST);
        hwglPolygonMode(GL_FRONT_AND_BACK,GL_LINE);hwglColor4f(1,0,0,1);hwglBegin(GL_TRIANGLES);hwglVertex2f(-.8f,-.8f);hwglVertex2f(.8f,-.8f);hwglVertex2f(0,.8f);hwglEnd();hwglPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
        hwglColor4f(0,0,1,1);hwglBegin(GL_POINTS);hwglVertex2f(0,0);hwglEnd();auto &primitiveFlight=hwvulkan::frames[hwvulkan::frameIndex];require(hwvulkan::present(),"native wireframe and points frame");
        const auto primitivePixels=static_cast<const unsigned char*>(primitiveFlight.readback.mapped);unsigned redPixels=0,bluePixels=0;const bool primitiveBgra=hwvulkan::format==VK_FORMAT_B8G8R8A8_UNORM;
        for(unsigned pixel=0;pixel<96*96;++pixel){redPixels+=primitivePixels[pixel*4+(primitiveBgra?2:0)]>240;bluePixels+=primitivePixels[pixel*4+(primitiveBgra?0:2)]>240;}
        require(redPixels>100&&redPixels<400&&bluePixels==1,"native wireframe coverage and one-pixel points");
        GLuint sampleTexture=0;hwglGenTextures(1,&sampleTexture);hwglBindTexture(GL_TEXTURE_2D,sampleTexture);const unsigned sampleColors[]={0xff0000ffu,0xff00ff00u};hwglTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,2,1,0,GL_RGBA,GL_UNSIGNED_BYTE,sampleColors);
        auto sampleFrame=[&](int filter,int wrap,float u){hwvulkan::beginFrame(96,96);hwglClearColor(0,0,0,1);hwglClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);hwglBindTexture(GL_TEXTURE_2D,sampleTexture);hwglTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,filter);hwglTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,filter==GL_NEAREST?GL_NEAREST:GL_LINEAR);hwglTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,wrap);hwglTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);hwglEnable(GL_TEXTURE_2D);hwglDisable(GL_BLEND);hwglColor4f(1,1,1,1);hwglBegin(GL_QUADS);hwglTexCoord2f(u,.5f);hwglVertex2f(-1,-1);hwglVertex2f(1,-1);hwglVertex2f(1,1);hwglVertex2f(-1,1);hwglEnd();auto &flight=hwvulkan::frames[hwvulkan::frameIndex];require(hwvulkan::present(),"native texture sampler frame");auto pixel=static_cast<const unsigned char*>(flight.readback.mapped)+(48*96+48)*4;return std::array<unsigned,3>{pixel[primitiveBgra?2:0],pixel[1],pixel[primitiveBgra?0:2]};};
        auto nearest=sampleFrame(GL_NEAREST,GL_CLAMP_TO_EDGE,.5f),linear=sampleFrame(GL_LINEAR,GL_CLAMP_TO_EDGE,.5f);
        require(nearest[1]>240&&nearest[0]<10&&linear[0]>90&&linear[1]>90,"native nearest and linear filtering");
        auto clamped=sampleFrame(GL_NEAREST,GL_CLAMP_TO_EDGE,-.25f),wrapped=sampleFrame(GL_NEAREST,GL_REPEAT,-.25f);
        require(clamped[0]>240&&wrapped[1]>240,"native clamp and repeat addressing");
        sampleFrame(GL_LINEAR_MIPMAP_LINEAR,GL_REPEAT,.5f);require(hwvulkan::textures.at(sampleTexture)->levels==2,"native generated texture mip chain");hwglDeleteTextures(1,&sampleTexture);
        DirectX::ScratchImage skyFloat,skyCompressed;require(SUCCEEDED(skyFloat.Initialize2D(DXGI_FORMAT_R32G32B32A32_FLOAT,8,4,1,1)),"synthetic HDR sky allocation");
        const auto skyImage=skyFloat.GetImage(0,0,0);for(unsigned y=0;y<4;++y)for(unsigned x=0;x<8;++x){auto pixel=reinterpret_cast<float*>(skyImage->pixels+y*skyImage->rowPitch)+x*4;pixel[0]=x<4?.7f:.1f;pixel[1]=.15f;pixel[2]=x<4?.1f:.7f;pixel[3]=1;}
        require(SUCCEEDED(DirectX::Compress(*skyImage,DXGI_FORMAT_BC6H_UF16,DirectX::TEX_COMPRESS_DEFAULT,1,skyCompressed)),"synthetic BC6H sky compression");
        GLuint skyTexture=0;hwglGenTextures(1,&skyTexture);hwglBindTexture(GL_TEXTURE_2D,skyTexture);const auto compressedSky=skyCompressed.GetImage(0,0,0);hwglCompressedTexImage2D(GL_TEXTURE_2D,0,0x8E8F,8,4,0,GLsizei(compressedSky->slicePitch),compressedSky->pixels);hwglTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);hwglTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        auto skyFrame=[&](float rotation){hwvulkan::beginFrame(96,96);hwglClearColor(0,0,0,1);hwglClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);hwglMatrixMode(GL_PROJECTION);hwglLoadIdentity();hwglFrustum(-1,1,-1,1,1,1000);hwglMatrixMode(GL_MODELVIEW);hwglLoadIdentity();hwglRotatef(rotation,0,1,0);require(hwglRecordMissionSky(skyTexture,1)!=0,"native BC6H sky recording");auto &flight=hwvulkan::frames[hwvulkan::frameIndex];require(hwvulkan::present(),"native HDR mission sky frame");auto pixel=static_cast<const unsigned char*>(flight.readback.mapped)+(48*96+48)*4;return std::array<unsigned,3>{pixel[primitiveBgra?2:0],pixel[1],pixel[primitiveBgra?0:2]};};
        const auto southSky=skyFrame(0),northSky=skyFrame(180);require(southSky[2]>southSky[0]+80&&northSky[0]>northSky[2]+80,"native dual-paraboloid sky camera orientation");
        auto skyCoverage=readNativeImage(hwvulkan::sceneColor,96,96,8);DirectX::PackedVector::HALF skyAlpha;memcpy(&skyAlpha,skyCoverage.data()+(48*96+48)*8+6,2);require(DirectX::PackedVector::XMConvertHalfToFloat(skyAlpha)==0,"HDR mission sky never becomes foreground coverage");hwglDeleteTextures(1,&skyTexture);
        hwlegacyd3d12::setFrameGenerationGuidesEnabled(true,true);hwvulkan::beginFrame(96,96);
        hwglClearColor(0,0,0,.25f);hwglClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);hwglViewport(0,0,96,96);
        hwglMatrixMode(GL_PROJECTION);hwglLoadIdentity();hwglFrustum(-1,1,-1,1,1,1000);hwglMatrixMode(GL_MODELVIEW);hwglLoadIdentity();
        hwglDisable(GL_LIGHTING);hwglDisable(GL_TEXTURE_2D);hwglDisable(GL_CULL_FACE);hwglEnable(GL_DEPTH_TEST);hwglDepthFunc(GL_LEQUAL);hwglDepthMask(GL_FALSE);hwglEnable(GL_BLEND);hwglBlendFunc(GL_ONE,GL_ONE);hwglColor4f(.5f,.25f,.125f,1);
        hwglBegin(GL_QUADS);hwglVertex3f(-8,-8,-10);hwglVertex3f(8,-8,-10);hwglVertex3f(8,8,-10);hwglVertex3f(-8,8,-10);hwglEnd();
        require(!gCommands.empty()&&gCommands.back().effectGuidePerspective,"perspective effect recorder");gCommands.back().glowMotionValid=true;gCommands.back().glowMotion[0]=.25f;gCommands.back().glowMotion[1]=-.125f;
        hwglMarkSnapshot(HW_LEGACY_RASTER_WORLD);require(hwvulkan::present(),"native effects MRT frame");
        auto additiveScene=readNativeImage(hwvulkan::sceneColor,96,96,8);DirectX::PackedVector::HALF additiveAlpha;memcpy(&additiveAlpha,additiveScene.data()+(48*96+48)*8+6,2);require(std::abs(DirectX::PackedVector::XMConvertHalfToFloat(additiveAlpha)-.25f)<.001f,"additive effects preserve foreground coverage");
        auto effects=readNativeImage(hwvulkan::nativeEffectDepth,96,96,4);float effectZ=0;memcpy(&effectZ,effects.data()+(48*96+48)*4,4);require(std::abs(effectZ-10)<.01f,"native effect linear view depth preserves DirectX SV_Position.w");
        auto glow=readNativeImage(hwvulkan::nativeGlowMotion,96,96,8);DirectX::PackedVector::HALF glowValues[4];memcpy(glowValues,glow.data()+(48*96+48)*8,8);
        require(std::abs(DirectX::PackedVector::XMConvertHalfToFloat(glowValues[0])-.125f)<.005f&&std::abs(DirectX::PackedVector::XMConvertHalfToFloat(glowValues[2])-.5f)<.005f,"native engine glow weighted motion MRT");
        hwglDisable(GL_BLEND);hwglDepthMask(GL_TRUE);
        std::vector<unsigned char> backgroundCode(16+32+sizeof(hwvulkan::shaders::BackgroundTestPS));
        memcpy(backgroundCode.data(),"RMBC1\0\0\0",8);uint32_t dxSize=32,vkSize=sizeof(hwvulkan::shaders::BackgroundTestPS);
        memcpy(backgroundCode.data()+8,&dxSize,4);memcpy(backgroundCode.data()+12,&vkSize,4);memcpy(backgroundCode.data()+16,"DXBC",4);
        memcpy(backgroundCode.data()+48,hwvulkan::shaders::BackgroundTestPS,vkSize);
        auto backgroundProgram=hwglCreateBackgroundProgram(backgroundCode.data(),backgroundCode.size());require(backgroundProgram!=0,"dual native background program");
        HWBackgroundVertex backgroundTriangle[3]{};
        const float backgroundPositions[3][3]={{-1,-1,-2},{1,-1,-2},{0,1,-2}};
        for(unsigned i=0;i<3;++i){memcpy(backgroundTriangle[i].position,backgroundPositions[i],12);backgroundTriangle[i].normal[2]=1;}
        float backgroundParameters[512]{},backgroundTransform[16]{};backgroundTransform[0]=backgroundTransform[5]=backgroundTransform[10]=backgroundTransform[15]=1;
        unsigned backgroundTextures[10]{};
        hwvulkan::beginFrame(96,96);hwglClearColor(0,0,0,1);hwglClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        hwglMatrixMode(GL_PROJECTION);hwglLoadIdentity();hwglMatrixMode(GL_MODELVIEW);hwglLoadIdentity();
        require(hwglRecordBackgroundMesh(backgroundProgram,backgroundTextures,backgroundTriangle,3,backgroundParameters,backgroundTransform,0,0)!=0,"record native background mesh");
        auto &backgroundSlot=hwvulkan::frames[hwvulkan::frameIndex];require(hwvulkan::present(),"native background mesh frame");
        const auto backgroundPixel=static_cast<const unsigned char*>(backgroundSlot.readback.mapped)+(48*96+48)*4;
        const auto backgroundRed=backgroundPixel[hwvulkan::format==VK_FORMAT_B8G8R8A8_UNORM?2:0];
        require(backgroundPixel[1]>backgroundRed+40&&backgroundRed>60,"native background shader pixel");

        require(hwvulkan::raytracingSupported(),"native Vulkan ray-tracing capabilities");
        const float positions[]={-3,-3,-10,3,-3,-10,3,3,-10,-3,3,-10};const unsigned triangles[]={0,1,2,0,2,3};
        float surfaces[44]={};for(unsigned t=0;t<2;++t){surfaces[t*22]=.8f;surfaces[t*22+1]=.2f;surfaces[t*22+2]=.1f;surfaces[t*22+3]=1;}
        hwmodern::RaySceneSnapshot scene;hwmodern::RaySceneGeometry geometry;geometry.identity=positions;geometry.variantIdentity=surfaces;geometry.positions=positions;geometry.vertexCount=4;geometry.indices=triangles;geometry.indexCount=6;geometry.surfaces=surfaces;geometry.surfaceCount=2;geometry.transform[0]=geometry.transform[5]=geometry.transform[10]=1;scene.instances.push_back(geometry);
        hwmodern::ResolvedSceneLight light{};light.type=0;light.color[0]=light.color[1]=light.color[2]=1;light.intensity=1;scene.lights.push_back(light);
        auto f32=[&](unsigned word,float value){memcpy(scene.constants.data()+word*4,&value,4);};auto u32=[&](unsigned word,unsigned value){memcpy(scene.constants.data()+word*4,&value,4);};
        f32(0,.577350269f);f32(1,1);u32(2,1);f32(3,500000);u32(5,1);u32(6,1);f32(7,1);f32(8,.05f);f32(9,500000);u32(10,1);u32(11,1);f32(12,1);f32(13,1);f32(14,.65f);f32(15,1);f32(16,1);f32(17,.01f);f32(18,.01f);u32(20,1);u32(21,1);f32(23,500000);f32(28,1);f32(33,1);f32(38,1);f32(40,1);f32(45,1);f32(50,1);f32(54,.577350269f);f32(55,1);
        hwvulkan::testRayReadback=true;
        hwvulkan::beginFrame(96,96);hwvulkan::setRayScene(&scene,nullptr);require(hwvulkan::present(),"native ray tracing frame");
        auto rays=static_cast<const DirectX::PackedVector::HALF*>(hwvulkan::rayTestReadback.mapped);
        auto rayPixel=[&](unsigned x,unsigned y,unsigned c){return DirectX::PackedVector::XMConvertHalfToFloat(rays[(size_t(y)*hwvulkan::rayWidth+x)*4+c]);};
        require(hwvulkan::rayOutputValid&&rayPixel(48,48,3)>.9f&&rayPixel(1,1,3)<.1f,"native ray hit/miss masks");
        std::cout<<"Vulkan ray pixel: "<<rayPixel(48,48,0)<<','<<rayPixel(48,48,1)<<','<<rayPixel(48,48,2)<<" coverage "<<rayPixel(48,48,3)<<'\n';
        require(rayPixel(48,48,0)>.2f,"native path-traced illumination");
        hwvulkan::testRayReadbackImage=5;hwvulkan::beginFrame(96,96);hwvulkan::setRayScene(&scene,nullptr);require(hwvulkan::present(),"native material guide frame");rays=static_cast<const DirectX::PackedVector::HALF*>(hwvulkan::rayTestReadback.mapped);require(rayPixel(48,48,0)>.79f&&rayPixel(48,48,1)<.21f,"native path-traced material guide");hwvulkan::testRayReadbackImage=0;
        float movedPositions[12];memcpy(movedPositions,positions,sizeof(positions));for(unsigned i=0;i<4;++i)movedPositions[i*3]+=100;
        ++scene.cacheGeneration;scene.instances[0].positions=movedPositions;
        hwvulkan::beginFrame(96,96);hwvulkan::setRayScene(&scene,nullptr);require(hwvulkan::present(),"reused CPU cache identity frame");
        rays=static_cast<const DirectX::PackedVector::HALF*>(hwvulkan::rayTestReadback.mapped);require(rayPixel(48,48,3)<.1f,"cache generation replaces stale native geometry");
        ++scene.cacheGeneration;scene.instances[0].positions=positions;
        // Exercise the production bindless, four-layer material upload rather
        // than only untextured triangle surfaces.
        const auto savedSurfaces=std::vector<float>(std::begin(surfaces),std::end(surfaces));
        for(unsigned triangle=0;triangle<2;++triangle){const unsigned flag=0x80000000u,one=1;memcpy(surfaces+triangle*22+15,&one,4);memcpy(surfaces+triangle*22+16,&one,4);memcpy(surfaces+triangle*22+17,&flag,4);}
        scene.materialIndices={0};hwvulkan::testRayReadbackImage=5;
        hwvulkan::setRasterMaterialReader([](const void*,hwmodern::RayMaterialImage &image){image={};image.width=image.height=image.levels=1;image.materialIndex=0;const unsigned char pixels[4][4]={{0,255,0,255},{0,0,0,255},{128,128,255,255},{255,128,0,255}};for(unsigned layer=0;layer<4;++layer){hwmodern::RayMaterialMip mip;mip.width=mip.height=1;mip.layer=layer;mip.bytes.assign(pixels[layer],pixels[layer]+4);image.mips.push_back(std::move(mip));}return true;});
        const unsigned zeroEmission=0,sharedNormal=0xffff8080u,sharedOrm=0xff0080ffu;
        hwvulkan::registerMaterial(surfaces,"shared-synthetic|rm-material",1,1,nullptr,&zeroEmission,&sharedNormal,&sharedOrm);
        hwvulkan::beginFrame(96,96);hwvulkan::setRayScene(&scene,nullptr);hwglMatrixMode(GL_PROJECTION);hwglLoadIdentity();hwglMatrixMode(GL_MODELVIEW);hwglLoadIdentity();hwglDisable(GL_LIGHTING);hwglDisable(GL_TEXTURE_2D);hwglDisable(GL_DEPTH_TEST);hwglDisable(GL_BLEND);hwglSurfaceMaterial(surfaces);hwglColor4f(1,1,1,1);hwglBegin(GL_QUADS);hwglVertex2f(-.25f,-.25f);hwglVertex2f(.25f,-.25f);hwglVertex2f(.25f,.25f);hwglVertex2f(-.25f,.25f);hwglEnd();
        require(hwvulkan::present(),"native layered ray material frame");rays=static_cast<const DirectX::PackedVector::HALF*>(hwvulkan::rayTestReadback.mapped);
        require(rayPixel(48,48,1)>.1f&&rayPixel(48,48,0)<.02f,"native bindless diffuse material sample");
        {const auto shared=hwvulkan::materialImages(surfaces);require(shared.normal&&shared.orm&&shared.normal->owner==hwvulkan::rayMaterials.at(0)&&shared.orm->owner==shared.normal->owner,"raster and ray tracing share one physical material image");}
        hwglSurfaceMaterial(nullptr);hwvulkan::unregisterMaterial(surfaces);hwvulkan::setRasterMaterialReader(nullptr);
        std::copy(savedSurfaces.begin(),savedSurfaces.end(),surfaces);scene.materialIndices.clear();++scene.cacheGeneration;hwvulkan::testRayReadbackImage=0;
        hwvulkan::testRayReadback=false;
        hwmodern::CompositeSceneSnapshot composite;composite.width=composite.height=96;composite.antiAliasing=HW_MODERN_AA_FSR_NATIVE;composite.guideCameraValid=true;
        hwvulkan::NativePresenterConstants compositeConstants{};compositeConstants.displayControls=1000u|(1000u<<16);memcpy(composite.constants.data(),&compositeConstants,sizeof(compositeConstants));
        hwvulkan::beginFrame(96,96);hwvulkan::setCompositeScene(&composite);hwvulkan::setRayScene(&scene,nullptr);require(hwvulkan::present(),"native FSR reconstruction frame");require(hwvulkan::fidelityUpscaleReady&&hwvulkan::fidelityUpscaleDispatches>0,"native FSR dispatch success");

        composite.frameGeneration=HW_MODERN_FRAME_GENERATION_FSR_2X;
        compositeConstants.sceneCompositeEnabled=1;memcpy(composite.constants.data(),&compositeConstants,sizeof(compositeConstants));
        const auto generationStart=hwvulkan::generatedCallbacks;
        const auto generationPresentStart=hwvulkan::nativePresentCount;
        for(unsigned generated=0;generated<5;++generated){
            hwvulkan::beginFrame(96,96);hwvulkan::setCompositeScene(&composite);hwvulkan::setRayScene(&scene,nullptr);
            require(hwvulkan::present(),"native FSR frame generation present");
            require(hwvulkan::fidelityGenerationPrepared&&hwvulkan::fidelityGenerationEnabled,"native FSR generation prepare/configure");
        }
        require(hwvulkan::generatedCallbacks>=generationStart+5,"native FSR frame generation dispatch callbacks");
        require(hwvulkan::nativePresentCount>=generationPresentStart+8,"interpolated Vulkan frames reached presentation");
        std::cout<<"Vulkan FSR generation: "<<hwvulkan::generatedCallbacks-generationStart<<" dispatches, "<<hwvulkan::nativePresentCount-generationPresentStart<<" presented frames\n";
        const auto effectSlot=(hwvulkan::frameIndex+2)%3;
        require(readNativeImage(hwvulkan::effectFlights[effectSlot].depth,96,96,4)==readNativeImage(hwvulkan::rayImages[2],96,96,4,VK_IMAGE_LAYOUT_GENERAL),"FG merge preserves opaque depth exactly");
        require(readNativeImage(hwvulkan::effectFlights[effectSlot].motion,96,96,4)==readNativeImage(hwvulkan::rayImages[3],96,96,4,VK_IMAGE_LAYOUT_GENERAL),"FG merge preserves opaque pixel motion exactly");
        hwvulkan::beginFrame(96,96);hwvulkan::setCompositeScene(&composite);hwvulkan::setRayScene(&scene,nullptr);
        hwglClearColor(0,0,0,1);hwglClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);hwglViewport(0,0,96,96);
        hwglMatrixMode(GL_PROJECTION);hwglLoadIdentity();hwglFrustum(-.577350269,.577350269,-.577350269,.577350269,1,500000);hwglMatrixMode(GL_MODELVIEW);hwglLoadIdentity();
        hwglDisable(GL_LIGHTING);hwglDisable(GL_TEXTURE_2D);hwglDisable(GL_CULL_FACE);hwglEnable(GL_DEPTH_TEST);hwglDepthFunc(GL_LEQUAL);hwglDepthMask(GL_FALSE);hwglEnable(GL_BLEND);hwglBlendFunc(GL_ONE,GL_ONE);hwglColor4f(.5f,.25f,.125f,1);
        hwglBegin(GL_QUADS);hwglVertex3f(-2,-2,-5);hwglVertex3f(2,-2,-5);hwglVertex3f(2,2,-5);hwglVertex3f(-2,2,-5);hwglEnd();gCommands.back().engineTrail=true;hwglMarkSnapshot(HW_LEGACY_RASTER_WORLD);
        const auto coreSlot=hwvulkan::frameIndex;require(hwvulkan::present(),"foreground engine-core FG guides");
        auto mergedCore=readNativeImage(hwvulkan::effectFlights[coreSlot].depth,96,96,4);auto opaqueCore=readNativeImage(hwvulkan::rayImages[2],96,96,4,VK_IMAGE_LAYOUT_GENERAL);
        float mergedZ=0,opaqueZ=0;memcpy(&mergedZ,mergedCore.data()+(48*96+48)*4,4);memcpy(&opaqueZ,opaqueCore.data()+(48*96+48)*4,4);
        require(mergedZ+.001f<opaqueZ,"covering engine core retains foreground FG depth over opaque geometry");hwglDisable(GL_BLEND);hwglDepthMask(GL_TRUE);
        composite.frameGeneration=HW_MODERN_FRAME_GENERATION_OFF;
        hwvulkan::beginFrame(96,96);hwvulkan::setCompositeScene(&composite);hwvulkan::setRayScene(&scene,nullptr);require(hwvulkan::present(),"disable native frame generation");
        require(!hwvulkan::fidelityGenerationEnabled,"frame generation disabled");
        require(hwvulkan::nativeDlssSupported&&hwvulkan::nativeRrSupported,"native NVIDIA reconstruction capabilities on the verification GPU");
        composite.antiAliasing=HW_MODERN_AA_DLAA;composite.rayReconstruction=false;
        auto dlssStart=hwvulkan::nativeDlssDispatches;
        for(unsigned temporal=0;temporal<3;++temporal){hwvulkan::beginFrame(96,96);hwvulkan::setCompositeScene(&composite);hwvulkan::setRayScene(&scene,nullptr);require(hwvulkan::present(),"native DLAA frame");}
        require(hwvulkan::nativeDlssDispatches>=dlssStart+3,"native DLAA GPU dispatch");
        composite.antiAliasing=HW_MODERN_AA_DLSS_QUALITY;composite.rayReconstruction=true;
        auto rrStart=hwvulkan::nativeRrDispatches;
        for(unsigned temporal=0;temporal<3;++temporal){hwvulkan::beginFrame(96,96);hwvulkan::setCompositeScene(&composite);hwvulkan::setRayScene(&scene,nullptr);require(hwvulkan::present(),"native DLSS ray reconstruction frame");}
        require(hwvulkan::nativeRrDispatches>=rrStart+3,"native DLSS ray reconstruction GPU dispatch");
        require(hwvulkan::nativeXessSupported,"native XeSS Vulkan requirements");
        composite.antiAliasing=HW_MODERN_AA_XESS_AA;auto xessStart=hwvulkan::nativeXessDispatches;
        for(unsigned temporal=0;temporal<3;++temporal){hwvulkan::beginFrame(96,96);hwvulkan::setCompositeScene(&composite);hwvulkan::setRayScene(&scene,nullptr);require(hwvulkan::present(),"native XeSS AA frame");}
        require(hwvulkan::nativeXessDispatches>=xessStart+3,"native XeSS Vulkan GPU dispatch");

        composite.antiAliasing=HW_MODERN_AA_OFF;composite.frameGeneration=HW_MODERN_FRAME_GENERATION_OFF;
        compositeConstants.dustVolumeCount=1;compositeConstants.dustRenderEnabled=1;compositeConstants.presenterPadding[0]=8;
        compositeConstants.dustCameraPositionMaxDistance[3]=20000;
        const float ray00[]={-.577350269f,.577350269f,-1},ray10[]={.577350269f,.577350269f,-1},ray01[]={-.577350269f,-.577350269f,-1};
        memcpy(compositeConstants.dustRayUv00,ray00,12);memcpy(compositeConstants.dustRayUv10,ray10,12);memcpy(compositeConstants.dustRayUv01SunStrength,ray01,12);compositeConstants.dustRayUv01SunStrength[3]=1;
        compositeConstants.dustSunDirectionValid[1]=compositeConstants.dustSunDirectionValid[3]=1;
        for(unsigned axis=0;axis<3;++axis){compositeConstants.dustSunColor[axis]=1;compositeConstants.dustAmbientColorStrength[axis]=.25f;compositeConstants.dustGridMinWidth[axis]=-8000;compositeConstants.dustGridSizeHeight[axis]=16000;}
        compositeConstants.dustAmbientColorStrength[3]=1;compositeConstants.dustGridMinWidth[3]=compositeConstants.dustGridSizeHeight[3]=8;
        std::array<unsigned,44> cloudWords{};auto cloudFloat=[&](unsigned word,float value){memcpy(&cloudWords[word],&value,4);};
        cloudWords[0]=1;cloudWords[2]=42;cloudWords[3]=7u|(1u<<8)|(1u<<20);
        cloudFloat(6,-3500);cloudFloat(7,1);for(unsigned word=8;word<11;++word)cloudFloat(word,4000);cloudFloat(11,.7f);
        cloudFloat(12,1);cloudFloat(13,.4f);cloudFloat(14,.2f);cloudFloat(15,.5f);cloudFloat(16,.2f);cloudFloat(17,1);cloudFloat(18,.001f);cloudFloat(19,.5f);cloudFloat(20,.2f);
        cloudFloat(25,1);cloudFloat(27,1);cloudFloat(29,1);cloudFloat(32,.1f);cloudFloat(33,.2f);cloudFloat(34,.3f);cloudFloat(35,5200);cloudFloat(36,2);cloudFloat(37,1);cloudFloat(39,1);
        composite.tileMasks.assign(16*9*8,~0u);
        auto cloudFrame=[&](){
            if(composite.volumes.size()<176)composite.volumes.resize(176);memcpy(composite.volumes.data(),cloudWords.data(),176);memcpy(composite.constants.data(),&compositeConstants,sizeof(compositeConstants));
            hwvulkan::beginFrame(96,96);hwvulkan::setCompositeScene(&composite);hwvulkan::setRayScene(&scene,nullptr);hwglClearColor(0,0,0,1);hwglClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
            require(hwvulkan::present(),"native production cloud frame");return readNativeImage(hwvulkan::dustScreen,24,24,8);
        };
        auto cloudMetrics=[](const std::vector<unsigned char> &data){std::array<double,2> result{};for(size_t i=0;i<data.size();i+=8){DirectX::PackedVector::HALF values[4];memcpy(values,data.data()+i,8);
            for(unsigned channel=0;channel<4;++channel)require(std::isfinite(DirectX::PackedVector::XMConvertHalfToFloat(values[channel])),"finite native cloud output");
            result[0]+=DirectX::PackedVector::XMConvertHalfToFloat(values[0]);result[1]+=1-DirectX::PackedVector::XMConvertHalfToFloat(values[3]);}return result;};
        auto cloudBase=cloudFrame();auto cloudBaseMetrics=cloudMetrics(cloudBase);require(cloudBaseMetrics[0]>.01&&cloudBaseMetrics[1]>.01,"procedural cloud scattering and extinction");
        for(unsigned shape=1;shape<=3;++shape){cloudWords[1]=shape;auto pixels=cloudFrame();auto metrics=cloudMetrics(pixels);std::cout<<"Vulkan cloud shape "<<shape<<": "<<metrics[0]<<" / "<<metrics[1]<<std::endl;require(metrics[1]>.01,"native box/ellipsoid/rope volume extinction");}cloudWords[1]=0;
        const auto unrotatedWords=cloudWords;
        cloudWords[1]=1;cloudFloat(8,5000);cloudFloat(9,1500);cloudFloat(10,3000);auto unrotatedBox=cloudFrame();
        cloudFloat(28,1);cloudFloat(29,0);require(cloudFrame()!=unrotatedBox,"authored native cloud rotation");cloudWords=unrotatedWords;
        float localLight[16]={0,0,-3000,0,0,0,-1,12000,4,.25f,.1f,12,1,0,0,0};unsigned pointType=2;memcpy(localLight+3,&pointType,4);
        composite.lights.resize(64);memcpy(composite.lights.data(),localLight,64);compositeConstants.dustLightCount=1;
        require(cloudMetrics(cloudFrame())[0]>.01,"native cloud pass with local-light records");
        require(!memcmp(hwvulkan::compositeFlights[(hwvulkan::frameIndex+2)%3].lights.mapped,localLight,64),"native local-light record ABI");
        compositeConstants.dustLightCount=0;composite.lights.clear();
        cloudFloat(38,1);cloudFloat(40,120);auto animatedCloud=cloudFrame();require(animatedCloud!=cloudBase,"authored native cloud animation");cloudFloat(38,0);cloudFloat(40,0);
        composite.frameGeneration=HW_MODERN_FRAME_GENERATION_FSR_2X;auto guidedCloud=cloudFrame();require(hwvulkan::cloudEffectGuideValid,"native cloud centroid MRT");
        auto centroids=readNativeImage(hwvulkan::cloudEffectGuide,24,24,8);bool hasCentroid=false;for(size_t i=0;i<centroids.size();i+=8){float distance=0,opacity=0;memcpy(&distance,centroids.data()+i,4);memcpy(&opacity,centroids.data()+i+4,4);hasCentroid|=distance>0&&opacity>0;}require(hasCentroid,"native cloud extinction-weighted distance guide");
        auto guidedMetrics=cloudMetrics(guidedCloud);require(std::abs(guidedMetrics[0]-cloudBaseMetrics[0])<.05&&std::abs(guidedMetrics[1]-cloudBaseMetrics[1])<.05,"cloud guide capture preserves visible color and opacity");
        composite.frameGeneration=HW_MODERN_FRAME_GENERATION_OFF;composite.worldCache=true;require(cloudMetrics(cloudFrame())[1]>.01,"native density/geometry world cache");composite.worldCache=false;
        cloudWords[1]=4;cloudWords[2]=0;cloudFloat(41,1);composite.volumes.resize(256*176+17*17*17*4,0);float brickDensity=.5f;for(size_t i=256*176;i<composite.volumes.size();i+=4)memcpy(composite.volumes.data()+i,&brickDensity,4);
        require(cloudMetrics(cloudFrame())[1]>.01,"native imported particle-density brick");
        compositeConstants.godRays=.8f;compositeConstants.dustVolumeCount=0;compositeConstants.dustRenderEnabled=0;compositeConstants.godRaySourceExternal=1;compositeConstants.godRayCenter[0]=compositeConstants.godRayCenter[1]=.5f;
        compositeConstants.godRaySourceColor[0]=compositeConstants.godRaySourceColor[1]=compositeConstants.godRaySourceColor[2]=1;
        cloudFrame();auto shafts=readNativeImage(hwvulkan::godRayField,48,48,8);for(size_t i=0;i<shafts.size();i+=4){float value;memcpy(&value,shafts.data()+i,4);require(std::isfinite(value),"finite geometry god rays without dust volumes");}
        compositeConstants={};compositeConstants.sceneCompositeEnabled=1;compositeConstants.displayControls=1000u|(1000u<<16);
        auto postFrame=[&](){memcpy(composite.constants.data(),&compositeConstants,sizeof(compositeConstants));hwvulkan::beginFrame(96,96);hwvulkan::setCompositeScene(&composite);hwvulkan::setRayScene(&scene,nullptr);hwglClearColor(0,0,0,1);hwglClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);hwglMatrixMode(GL_PROJECTION);hwglLoadIdentity();hwglMatrixMode(GL_MODELVIEW);hwglLoadIdentity();hwglDisable(GL_LIGHTING);hwglDisable(GL_TEXTURE_2D);hwglDisable(GL_BLEND);hwglDisable(GL_CULL_FACE);hwglDisable(GL_DEPTH_TEST);auto postQuad=[](float edge,float color){hwglColor4f(color,color,color,1);hwglBegin(GL_QUADS);hwglVertex2f(-edge,-edge);hwglVertex2f(edge,-edge);hwglVertex2f(edge,edge);hwglVertex2f(-edge,edge);hwglEnd();};postQuad(.8f,.4f);postQuad(.25f,1);hwglMarkSnapshot(HW_LEGACY_RASTER_WORLD);auto &flight=hwvulkan::frames[hwvulkan::frameIndex];require(hwvulkan::present(),"native post-processing frame");auto first=static_cast<const unsigned char*>(flight.readback.mapped);return std::vector<unsigned char>(first,first+96*96*4);};
        auto postBase=postFrame();compositeConstants.filmGrain=.8f;require(postFrame()!=postBase,"native film grain");compositeConstants.filmGrain=0;
        compositeConstants.chromaticAberration=1;require(postFrame()!=postBase,"native chromatic aberration");compositeConstants.chromaticAberration=0;
        compositeConstants.bloom=1;require(postFrame()!=postBase,"native bloom");compositeConstants.bloom=0;
        compositeConstants.displayControls=1500u|(700u<<16);require(postFrame()!=postBase,"native gamma and brightness");compositeConstants.displayControls=1000u|(1000u<<16);
        // The current shared production shader retains this setting in its
        // ABI but applies no dither. Preserve its DirectX behavior exactly.
        compositeConstants.outputDither=1;require(postFrame()==postBase,"native parity for the existing output-dither control");compositeConstants.outputDither=0;
        compositeConstants.motionBlur=1;postFrame();
        std::cout<<"Vulkan cloud scattering/extinction: "<<cloudBaseMetrics[0]<<" / "<<cloudBaseMetrics[1]<<'\n';

        hwvulkan::testImageBudget=1;
        if(cycle==0){
            hwvulkan::beginFrame(96,96);GLuint failedTexture=0;hwglGenTextures(1,&failedTexture);hwglBindTexture(GL_TEXTURE_2D,failedTexture);unsigned pixel=~0u;hwglTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,&pixel);hwglEnable(GL_TEXTURE_2D);hwglBegin(GL_TRIANGLES);hwglVertex2f(-1,-1);hwglVertex2f(1,-1);hwglVertex2f(0,1);hwglEnd();
            require(!hwvulkan::present()&&!hwvulkan::active()&&strstr(hwvulkan::lastError(),"Vulkan result -2"),"unrecoverable image allocation exposes a graphics error instead of pretending to present");
        }else{
            hwvulkan::beginFrame(128,128);require(!hwvulkan::active()&&strstr(hwvulkan::lastError(),"Vulkan result -2"),"swapchain allocation failure exposes a graphics error");
        }
        hwvulkan::testImageBudget=0;
        hwvulkan::shutdown();require(hwvulkan::nativeImageBytes==0,"native GPU image lifetime accounting returns to zero");hwglResetAll();SetWindowPos(window,nullptr,0,0,64,64,SWP_NOACTIVATE|SWP_NOZORDER);
    }
    DestroyWindow(window);require(hwvulkan::validationErrors==0,"Vulkan validation errors");
    std::cout<<"PASS: native Vulkan raster, remastered background programs, ray tracing/material guides, FSR reconstruction/frame generation, resize, shutdown and reinitialization\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<'\n';hwvulkan::shutdown();return 1;}

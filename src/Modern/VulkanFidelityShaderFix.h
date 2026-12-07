#pragma once
#define SPV_ENABLE_UTILITY_CODE
#include <spirv/unified1/spirv.hpp>
#include <cstdint>
#include <cstddef>
#include <algorithm>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace hwvulkan {
inline std::vector<uint32_t> canonicalizeFidelityImageTypes(const std::vector<uint32_t> &code) {
    std::unordered_map<uint32_t,uint32_t> aliases;
    std::map<std::vector<uint32_t>,uint32_t> unique;
    auto canonical=[&](uint32_t id){while(aliases.count(id))id=aliases.at(id);return id;};
    // Legalizing different typed image formats can make their image/pointer
    // types identical. SPIR-V requires one declaration per nonaggregate type.
    for(size_t i=5;i<code.size();i+=code[i]>>16){
        const auto op=spv::Op(code[i]&0xffff);const auto count=code[i]>>16;
        if(op!=spv::OpTypeImage&&op!=spv::OpTypePointer)continue;
        std::vector<uint32_t> key(code.begin()+i+2,code.begin()+i+count);
        key.insert(key.begin(),uint32_t(op));
        if(op==spv::OpTypePointer)key[2]=canonical(key[2]);
        const auto found=unique.find(key);
        if(found==unique.end())unique.emplace(std::move(key),code[i+1]);else aliases[code[i+1]]=found->second;
    }
    if(aliases.empty())return code;
    std::vector<uint32_t> output(code.begin(),code.begin()+5);
    for(size_t i=5;i<code.size();i+=code[i]>>16){
        const auto op=spv::Op(code[i]&0xffff);const auto count=code[i]>>16;
        if(((op==spv::OpTypeImage||op==spv::OpTypePointer)||op==spv::OpName)&&aliases.count(code[i+1]))continue;
        const size_t start=output.size();output.insert(output.end(),code.begin()+i,code.begin()+i+count);
        bool result=false,type=false;spv::HasResultAndType(op,&result,&type);
        if(type)output[start+1]=canonical(output[start+1]);
        if(op==spv::OpTypePointer)output[start+3]=canonical(output[start+3]);
        if(op==spv::OpTypeArray||op==spv::OpTypeRuntimeArray||op==spv::OpTypeSampledImage)output[start+2]=canonical(output[start+2]);
        if(op==spv::OpTypeStruct||op==spv::OpTypeFunction)for(size_t j=2;j<count;++j)output[start+j]=canonical(output[start+j]);
        if(op==spv::OpDecorate||op==spv::OpDecorateId||op==spv::OpTypeForwardPointer)output[start+1]=canonical(output[start+1]);
    }
    return output;
}
// FidelityFX 2.4's Vulkan FG kernels emit float3 OpImageWrite texels for
// four-channel output images (VUID-OpImageWrite-08795). Preserve their exact
// RGB equations and explicitly write opaque alpha. Its kernels also declare
// float32 storage formats for resources the provider allocates as float16.
// Use formatless storage access (enabled on the device) for those float images,
// so the native image view controls conversion. Integer atomic images retain
// their required concrete formats. Signed runtime code stays untouched.
inline std::vector<uint32_t> legalizeFidelityImageWrites(const uint32_t *code, size_t words) {
    if(words<5||code[0]!=spv::MagicNumber)return {};
    struct VectorType {uint32_t scalar,count;};
    std::unordered_map<uint32_t,VectorType> vectors;
    std::unordered_map<uint32_t,uint32_t> types;
    std::unordered_map<uint32_t,uint32_t> floats;
    std::vector<size_t> writes;
    std::vector<size_t> formatOperands;
    std::vector<size_t> storageTypes;
    std::vector<uint32_t> atomicImages;
    std::unordered_map<uint32_t,uint32_t> pointees;
    bool readWithoutFormat=false,writeWithoutFormat=false;
    size_t declarations=words;
    for(size_t i=5;i<words;){
        const uint32_t count=code[i]>>16;const auto op=spv::Op(code[i]&0xffff);
        if(!count||count>words-i)return {};
        bool result=false,type=false;spv::HasResultAndType(op,&result,&type);
        if(result&&type&&count>=3)types[code[i+2]]=code[i+1];
        if(op==spv::OpTypeFloat&&count==3)floats[code[i+1]]=code[i+2];
        if(op==spv::OpCapability&&count==2){
            readWithoutFormat|=code[i+1]==spv::CapabilityStorageImageReadWithoutFormat;
            writeWithoutFormat|=code[i+1]==spv::CapabilityStorageImageWriteWithoutFormat;
        }
        if(op==spv::OpTypeImage&&count>=9&&code[i+7]==2&&code[i+8]!=spv::ImageFormatUnknown)storageTypes.push_back(i);
        if(op==spv::OpTypePointer&&count==4)pointees[code[i+1]]=code[i+3];
        if(op==spv::OpImageTexelPointer&&count==6)atomicImages.push_back(code[i+3]);
        if(op==spv::OpTypeVector&&count==4)vectors[code[i+1]]={code[i+2],code[i+3]};
        if(op==spv::OpFunction&&declarations==words)declarations=i;
        if(op==spv::OpImageWrite&&count>=4)writes.push_back(i);
        i+=count;
    }
    std::unordered_set<uint32_t> atomicTypes;
    for(auto image:atomicImages){auto type=types.find(image);if(type==types.end())continue;
        uint32_t id=type->second;while(pointees.count(id))id=pointees.at(id);atomicTypes.insert(id);}
    for(auto offset:storageTypes)if(!atomicTypes.count(code[offset+1]))formatOperands.push_back(offset+8);
    struct Padding {uint32_t type,one;};
    std::unordered_map<uint32_t,Padding> padding;
    std::unordered_map<size_t,uint32_t> patches;
    uint32_t bound=code[3];std::vector<uint32_t> extra;
    for(auto offset:writes){
        const auto typed=types.find(code[offset+3]);if(typed==types.end())continue;
        const auto vector=vectors.find(typed->second);if(vector==vectors.end()||vector->second.count!=3)continue;
        const uint32_t scalar=vector->second.scalar;
        if(floats[scalar]!=32)continue;
        if(!padding.count(scalar)){
            uint32_t four=0;for(const auto &v:vectors)if(v.second.scalar==scalar&&v.second.count==4){four=v.first;break;}
            if(!four){four=bound++;extra.insert(extra.end(),{(4u<<16)|spv::OpTypeVector,four,scalar,4});}
            const uint32_t one=bound++;extra.insert(extra.end(),{(4u<<16)|spv::OpConstant,scalar,one,0x3f800000u});
            padding[scalar]={four,one};
        }
        patches[offset]=scalar;
    }
    if((patches.empty()&&formatOperands.empty())||declarations==words)return {};
    std::vector<uint32_t> output(code,code+5);
    if(!formatOperands.empty()){
        if(!readWithoutFormat)output.insert(output.end(),{(2u<<16)|spv::OpCapability,spv::CapabilityStorageImageReadWithoutFormat});
        if(!writeWithoutFormat)output.insert(output.end(),{(2u<<16)|spv::OpCapability,spv::CapabilityStorageImageWriteWithoutFormat});
    }
    for(size_t i=5;i<words;){
        if(i==declarations)output.insert(output.end(),extra.begin(),extra.end());
        const uint32_t count=code[i]>>16;
        const auto patch=patches.find(i);
        if(patch!=patches.end()){
            const auto p=padding.at(patch->second);const uint32_t padded=bound++;
            output.insert(output.end(),{(5u<<16)|spv::OpCompositeConstruct,p.type,padded,code[i+3],p.one});
            const auto start=output.size();output.insert(output.end(),code+i,code+i+count);output[start+3]=padded;
        }else {
            const auto start=output.size();output.insert(output.end(),code+i,code+i+count);
            if(std::find(formatOperands.begin(),formatOperands.end(),i+8)!=formatOperands.end())output[start+8]=spv::ImageFormatUnknown;
        }
        i+=count;
    }
    output[3]=bound;return canonicalizeFidelityImageTypes(output);
}
}

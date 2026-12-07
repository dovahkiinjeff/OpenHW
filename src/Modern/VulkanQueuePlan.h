#pragma once
#include <vector>
#include <cstdint>

namespace hwvulkan {
struct QueueLocation {uint32_t family=0,index=0;};
struct QueuePlan {
    QueueLocation present,acquire,async;
    std::vector<uint32_t> counts;
    bool interpolation=false;
};
// FSR's WSI host requires four distinct queues. Families with only one or
// two graphics queues can provide the remaining work on compute/transfer
// families; the SDK performs the corresponding ownership transfers.
inline QueuePlan planQueues(const std::vector<VkQueueFamilyProperties> &families,
    const std::vector<VkBool32> &presentation,uint32_t game) {
    QueuePlan plan;plan.counts.resize(families.size());plan.counts.at(game)=1;
    auto take=[&](VkQueueFlags flags,bool present,QueueLocation &result){
        for(unsigned pass=0;pass<2;++pass)for(uint32_t i=0;i<families.size();++i){
            if((pass==0)!=(i==game)||plan.counts[i]>=families[i].queueCount)continue;
            if((families[i].queueFlags&flags)!=flags||(present&&!presentation[i]))continue;
            result={i,plan.counts[i]++};return true;
        }
        return false;
    };
    if(take(VK_QUEUE_TRANSFER_BIT,true,plan.present)&&take(VK_QUEUE_COMPUTE_BIT,false,plan.async)&&take(VK_QUEUE_TRANSFER_BIT,false,plan.acquire))plan.interpolation=true;
    else {plan.counts.assign(families.size(),0);plan.counts[game]=1;plan.present=plan.acquire=plan.async={game,0};}
    return plan;
}
}

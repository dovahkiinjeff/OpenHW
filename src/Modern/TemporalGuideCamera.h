#pragma once
namespace hwmodern {
struct FGEffectGuideCamera {
    float position[3]={};
    float right[3]={1,0,0},up[3]={0,1,0},forward[3]={0,0,-1};
    float verticalFovRadians=1.0471975512f,aspect=1;
    unsigned long long frameId=0;
};
}

#pragma once
#include "core.h"

// Format-2 spec layout derived from the MIT-licensed DirtTownTrainer 1.7.3.
// Validation includes its documented engine/speed multipliers.
namespace bridge {
template<class Reader> bool powered_mod_vehicle(std::uintptr_t machine, Reader read) {
    std::uintptr_t spec=0;unsigned char ready=0,road=255;
    if(!read(machine+0x1d70,spec)||spec<0x10000||spec>0x7fffffff0000ull||spec%8||
       !read(spec+0x1fc0,ready)||ready!=1||!read(spec+0x1038,road)||road>1)return false;
    float power=0,top=0;
    if(!road){
        float rated=0,idle=0,pull=0;
        return read(spec+0x104,rated)&&read(spec+0x108,idle)&&read(spec+0x10c,pull)&&
            read(spec+0x110,power)&&read(spec+0x114,top)&&
            std::isfinite(rated)&&std::isfinite(idle)&&std::isfinite(pull)&&std::isfinite(power)&&std::isfinite(top)&&
            idle>=100&&rated>idle&&rated<=10000&&pull>=1000&&pull<=4e7f&&power>=1000&&power<=4e7f&&top>=0.1f&&top<=600;
    }
    float steer=0,rate=0,brake=0,diff=0,ratio=0,peak=0;
    return read(spec+0xff8,steer)&&read(spec+0xffc,rate)&&read(spec+0x100,power)&&
        read(spec+0x1000,brake)&&read(spec+0x1004,top)&&read(spec+0x1f0,diff)&&
        read(spec+0x1f4,ratio)&&read(spec+0x1020,peak)&&
        std::isfinite(steer)&&std::isfinite(rate)&&std::isfinite(power)&&std::isfinite(brake)&&
        std::isfinite(top)&&std::isfinite(diff)&&std::isfinite(ratio)&&std::isfinite(peak)&&
        steer>0&&steer<=90&&rate>0&&rate<=20&&power>=50&&power<=2e7f&&
        brake>0&&brake<=2e6f&&top>0&&top<=600&&diff>0&&diff<=200&&ratio>=0&&ratio<=10&&peak>0&&peak<1;
}
}

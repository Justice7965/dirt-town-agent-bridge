#pragma once
#include "../vendor/nlohmann/json.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <regex>
#include <stdexcept>
#include <string>
#include <vector>

namespace bridge {
using Json=nlohmann::json;
inline constexpr const char* version="0.5.1";
inline constexpr std::size_t input_size=0xE4;

inline bool valid_id(const std::string& value) {
    if(value.empty()||value.size()>96)return false;
    return std::all_of(value.begin(),value.end(),[](unsigned char c){return std::isalnum(c)||c=='_'||c=='-'||c=='.';}) && value.find("..") == std::string::npos;
}
inline double number(const Json& object,const char* key,double low,double high,double fallback=0) {
    double value=object.value(key,fallback);
    if(!std::isfinite(value)||value<low||value>high)throw std::runtime_error(std::string("Out of range: ")+key);
    return value;
}
inline void validate(const Json& command,const std::string& session,std::uint64_t now) {
    if(!command.is_object()||command.value("session","")!=session)throw std::runtime_error("Session mismatch; refresh state first.");
    if(!valid_id(command.value("id","")))throw std::runtime_error("Invalid command id.");
    auto expires=command.at("expires_unix_ms").get<std::uint64_t>();
    if(expires<=now||expires-now>10000)throw std::runtime_error("Command expired or expiry exceeds 10 seconds.");
    const std::string op=command.value("op","");
    static const std::regex allowed("^(snapshot|catalog|capabilities|connections|order|capture_controls|control_trace|operate|drive|stop|clear_state|machine_action|move|spawn|remove|ground|materials|inspect_cells|pave_cells|mod_inventory|set_setting|dozer_assists)$");
    if(!std::regex_match(op,allowed))throw std::runtime_error("Unsupported operation.");
}
struct Drive {
    std::string machine;
    float throttle=0,steering=0,brake=0,max_speed=2;
    std::uint64_t until=0,release_at=0;
    bool allow_unoccupied=false,unoccupied_only=false,yield_on_player_input=false,active=false;
    std::array<std::size_t,3> mod_drive_offsets{0x50,0x54,0x58};
};
inline Drive parse_drive(const Json& command,std::uint64_t now) {
    Drive result;
    result.machine=command.at("machine").get<std::string>();
    if(!valid_id(result.machine))throw std::runtime_error("Invalid machine name.");
    result.throttle=static_cast<float>(number(command,"throttle",-1,1));
    result.steering=static_cast<float>(number(command,"steering",-1,1));
    result.brake=static_cast<float>(number(command,"brake",0,1));
    result.max_speed=static_cast<float>(number(command,"max_speed_mps",0.1,10,2));
    auto duration=static_cast<std::uint64_t>(number(command,"duration_ms",50,1500,250));
    result.until=now+duration;result.release_at=result.until+1500;
    result.allow_unoccupied=command.value("allow_unoccupied",false);
    result.unoccupied_only=command.value("unoccupied_only",result.allow_unoccupied);
    result.yield_on_player_input=command.value("yield_on_player_input",false);
    if(result.unoccupied_only&&!result.allow_unoccupied)throw std::runtime_error("Assistant driving requires allow_unoccupied.");
    if(result.yield_on_player_input&&!result.allow_unoccupied)throw std::runtime_error("Ride-along yield requires allow_unoccupied.");
    result.active=true;
    return result;
}
inline bool drive_target_allowed(const Drive& drive,bool player_controls_target,bool player_yielded=false) {
    if(drive.yield_on_player_input)return !player_yielded;
    return drive.unoccupied_only ? !player_controls_target : (drive.allow_unoccupied||player_controls_target);
}
struct InputChannel {
    std::size_t offset=0;
    unsigned width=4,mask=255;
};
inline bool player_input_active(const unsigned char* record,int adapter,const std::array<std::size_t,3>& mod_drive_offsets,const std::vector<InputChannel>& work_channels={},const unsigned char* baseline=nullptr,float deadzone=0.05f,float delta_threshold=0.03f) {
    auto read_f=[&](const unsigned char* buf,std::size_t off)->float{
        float v=0;if(buf&&off+4<=input_size)std::memcpy(&v,buf+off,4);
        return std::isfinite(v)?v:0.0f;
    };
    auto active_float=[&](std::size_t off,bool delta_only=false)->bool{
        if(off+4>input_size)return false;
        float v=read_f(record,off);
        if(baseline){
            float b=read_f(baseline,off);
            if(std::abs(v-b)>delta_threshold)return true;
            if(delta_only)return false;
        }
        return std::abs(v)>deadzone;
    };
    if(adapter==2){
        if(active_float(mod_drive_offsets[0],false))return true;
        if(active_float(mod_drive_offsets[1],baseline!=nullptr))return true;
        if(active_float(mod_drive_offsets[2],false))return true;
    }else{
        if(active_float(0x00,false)||active_float(0x04,baseline!=nullptr)||active_float(0x10,false))return true;
        if(adapter==1&&(active_float(0x30,false)||active_float(0x34,false)))return true;
    }
    for(const auto& ch:work_channels){
        if(ch.width==4){
            if(active_float(ch.offset,false))return true;
        }else if(ch.width==1&&ch.offset<input_size){
            unsigned char cur=record[ch.offset]&ch.mask;
            unsigned char base=baseline?(baseline[ch.offset]&ch.mask):0;
            if(cur!=0&&cur!=base)return true;
            if(!baseline&&cur!=0)return true;
        }
    }
    return false;
}
inline bool drive_controls(const Drive& drive,std::uint64_t now,double speed,float& gas,float& steering,float& brake) {
    if(!drive.active||now>=drive.release_at)return false;
    bool expired=now>=drive.until;
    bool too_fast=!std::isfinite(speed)||speed>drive.max_speed;
    gas=(expired||too_fast)?0:drive.throttle;
    steering=expired?0:drive.steering;
    brake=(expired||too_fast)?1:drive.brake;
    return true;
}
inline bool supported_drive_class(const std::string& cls) {
    static const std::regex classes("^(hauler|compactor|large_loader|medium_loader|loader|dozer|excavator|hooklift|truck|tractor|bandvagn|dirtbike|snowmobile)$");
    return std::regex_match(cls,classes);
}
inline bool fixture(const std::string& name) {
    return name=="feeder"||name=="truck_forward_station"||name=="hooklift"||name=="hooklift_2"||name=="hooklift_tipper"||name=="hooklift_2_tipper";
}
inline void write_drive_record(unsigned char* record,float gas,float steering,float brake) {
    // Verified public-build load-out control writes: gas/steer at +0/+4, brake at +0x10.
    std::memcpy(record,&gas,4);std::memcpy(record+4,&steering,4);std::memcpy(record+0x10,&brake,4);
}
inline void write_track_record(unsigned char* record,float gas,float steering,float brake) {
    // Verified stock keyboard travel writes two independent track demands.
    float left=brake>0.5f?0:std::clamp(gas-steering,-1.0f,1.0f);
    float right=brake>0.5f?0:std::clamp(gas+steering,-1.0f,1.0f);
    std::memcpy(record+0x30,&left,4);std::memcpy(record+0x34,&right,4);
    std::memcpy(record+0x10,&brake,4);
}
inline void write_mod_record(unsigned char* record,float gas,float steering,float brake,const std::array<std::size_t,3>& offsets={0x50,0x54,0x58}) {
    // Format-2 drive/steer/brake validated against D11's native player inputs.
    std::memcpy(record+offsets[0],&gas,4);std::memcpy(record+offsets[1],&steering,4);std::memcpy(record+offsets[2],&brake,4);
}
inline bool pave_cell_record(const unsigned char in[32],unsigned char out[32],int material_id,float target_y,float gravel_m,float max_delta_m,int compaction_u16,std::array<double,32>& mat_delta_m) {
    if(material_id<0||material_id>31||!std::isfinite(target_y)||!std::isfinite(gravel_m)||!std::isfinite(max_delta_m))return false;
    float base_y=0;std::memcpy(&base_y,in,4);
    if(!std::isfinite(base_y)||std::abs(base_y)>1e5f)return false;
    struct Layer{unsigned char mat;float th;};
    std::vector<Layer> layers;layers.reserve(5);
    float old_top=base_y;
    for(int i=0;i<4;++i){
        float th=0;std::memcpy(&th,in+16+i*4,4);
        if(std::isfinite(th)&&th>1e-5f){
            layers.push_back({in[12+i],th});
            old_top+=th;
        }
    }
    float clamped_max=std::clamp(max_delta_m,0.05f,2.0f);
    float desired_top=std::clamp(target_y,old_top-clamped_max,old_top+clamped_max);
    float add_m=std::clamp(gravel_m,0.02f,0.80f);
    float sub_top=desired_top-add_m;
    if(old_top>sub_top){
        float to_cut=old_top-sub_top;
        for(int i=static_cast<int>(layers.size())-1;i>=0&&to_cut>1e-5f;--i){
            float cut=std::min(layers[i].th,to_cut);
            layers[i].th-=cut;to_cut-=cut;
            mat_delta_m[layers[i].mat&0x1Fu]-=cut;
        }
        layers.erase(std::remove_if(layers.begin(),layers.end(),[](const Layer& l){return l.th<=1e-5f;}),layers.end());
        if(to_cut>1e-5f)base_y-=to_cut;
    } else if(old_top<sub_top){
        add_m+=(sub_top-old_top);
    }
    const unsigned char mat_byte=static_cast<unsigned char>(material_id&0x1F);
    mat_delta_m[mat_byte]+=add_m;
    if(!layers.empty()&&(layers.back().mat&0x1Fu)==mat_byte){
        layers.back().th+=add_m;
    } else if(layers.size()<4){
        layers.push_back({mat_byte,add_m});
    } else {
        base_y+=layers[0].th;
        mat_delta_m[layers[0].mat&0x1Fu]-=layers[0].th;
        layers.erase(layers.begin());
        layers.push_back({mat_byte,add_m});
    }
    std::memcpy(out,in,32);
    std::memcpy(out,&base_y,4);
    if(compaction_u16>=0){
        auto c=static_cast<std::uint16_t>(std::clamp(compaction_u16,0,65535));
        std::memcpy(out+8,&c,2);
    }
    unsigned char ids[4]{};float ths[4]{};
    for(std::size_t i=0;i<layers.size()&&i<4;++i){ids[i]=layers[i].mat;ths[i]=layers[i].th;}
    std::memcpy(out+12,ids,4);
    std::memcpy(out+16,ths,16);
    return true;
}
}

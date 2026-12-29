#pragma once
#include "core.h"
#include <algorithm>
#include <vector>

namespace bridge {
struct WorkField {
    std::string name,kind;
    std::size_t offset=0;
    unsigned width=4,mask=255;
    float value=0;
};
inline std::vector<WorkField> parse_work(const Json& controls,const Json& profile) {
    if(!controls.is_object()||controls.empty()||controls.size()>37)throw std::runtime_error("Provide one to 37 named work controls.");
    std::vector<WorkField> result;
    for(auto it=controls.begin();it!=controls.end();++it){
        if(!profile.contains(it.key()))throw std::runtime_error("Unsupported work control: "+it.key());
        const auto& spec=profile.at(it.key());WorkField field;
        field.name=it.key();field.kind=spec.at("kind").get<std::string>();
        field.offset=spec.at("offset").get<std::size_t>();field.width=spec.value("width",4u);field.mask=spec.value("mask",255u);
        if(field.kind!="axis"&&field.kind!="hold"&&field.kind!="press"&&field.kind!="state")throw std::runtime_error("Invalid work-control kind.");
        if(!((field.width==4&&field.offset%4==0&&field.offset<=0xdc)||(field.width==1&&field.offset<input_size&&field.mask>0&&field.mask<=255)))throw std::runtime_error("Invalid work-control layout.");
        double value=it.value().is_boolean()?(it.value().get<bool>()?1:0):it.value().get<double>();
        double low=spec.value("min",field.kind=="axis"?-1.0:0.0),high=spec.value("max",1.0);
        if(!std::isfinite(value)||low < -1||high>1||value<low||value>high)throw std::runtime_error("Work control is out of range: "+field.name);
        field.value=static_cast<float>(value);result.push_back(field);
    }
    return result;
}
inline void apply_work_field(unsigned char* record,const WorkField& field,float value) {
    if(field.width==4)std::memcpy(record+field.offset,&value,4);
    else record[field.offset]=static_cast<unsigned char>((record[field.offset]&~field.mask)|(value>0.5f?field.mask:0));
}
inline void write_work_record(unsigned char* record,const std::vector<WorkField>& fields,bool expired,bool pulse_sent) {
    for(const auto& field:fields){
        if(expired&&field.kind=="state")continue;
        float value=expired||(field.kind=="press"&&pulse_sent)?0:field.value;
        apply_work_field(record,field,value);
    }
}
inline void update_latched_states(std::vector<WorkField>& latched,const std::vector<WorkField>& incoming) {
    for(const auto& field:incoming){
        if(field.kind!="state")continue;
        latched.erase(std::remove_if(latched.begin(),latched.end(),[&](const WorkField& existing){
            return existing.name==field.name||(existing.offset==field.offset&&existing.width==field.width&&existing.mask==field.mask);
        }),latched.end());
        if(std::abs(field.value)>1e-6f)latched.push_back(field);
    }
}
inline void write_latched_states(unsigned char* record,const std::vector<WorkField>& latched) {
    for(const auto& field:latched){
        if(field.kind=="state")apply_work_field(record,field,field.value);
    }
}
inline std::vector<InputChannel> extract_active_input_channels(const Json& profile) {
    std::vector<InputChannel> channels;
    if(!profile.is_object())return channels;
    for(auto it=profile.begin();it!=profile.end();++it){
        const auto& spec=it.value();
        if(!spec.is_object())continue;
        auto kind=spec.value("kind",std::string());
        if(kind!="axis"&&kind!="hold"&&kind!="press")continue;
        if(!spec.contains("offset"))continue;
        auto offset=spec.at("offset").get<std::size_t>();
        auto width=spec.value("width",4u);
        auto mask=spec.value("mask",255u);
        if(!((width==4&&offset%4==0&&offset<=0xdc)||(width==1&&offset<input_size&&mask>0&&mask<=255)))continue;
        channels.push_back({offset,width,mask});
    }
    return channels;
}
}

#include "core.h"
#include "vehicle_support.h"
#include "work_controls.h"
#include <map>
#include <array>
#include <iostream>
#include <limits>

static void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
template<class F> static void rejects(F action){bool failed=false;try{action();}catch(const std::exception&){failed=true;}require(failed,"Expected rejection.");}
int main(){
    using namespace bridge;
    Json command{{"id","drive-1"},{"session","test"},{"expires_unix_ms",2000},{"op","drive"},{"machine","hauler_2"},{"duration_ms",250},{"throttle",0.2},{"steering",-0.4},{"brake",0.0},{"max_speed_mps",1.0}};
    validate(command,"test",1000);
    rejects([&]{validate(command,"other",1000);});
    rejects([&]{validate(command,"test",2000);});
    auto altered=command;altered["expires_unix_ms"]=12000;rejects([&]{validate(altered,"test",1000);});
    altered=command;altered["op"]="eval";rejects([&]{validate(altered,"test",1000);});
    for(const auto& name:{"../trainer","a/b","a\\b","","two words"})require(!valid_id(name),"Unsafe identifier accepted.");
    auto lease=parse_drive(command,1000);float gas=0,steer=0,brake=0;
    require(drive_target_allowed(lease,true)&&!drive_target_allowed(lease,false),"Selected-vehicle lease did not follow player ownership.");
    altered=command;altered["allow_unoccupied"]=true;
    auto assistant=parse_drive(altered,1000);
    require(assistant.unoccupied_only,"Unoccupied driving did not default to assistant ownership.");
    require(drive_target_allowed(assistant,false)&&!drive_target_allowed(assistant,true),"Assistant takeover guard failed.");
    altered=command;altered["unoccupied_only"]=true;rejects([&]{parse_drive(altered,1000);});
    require(drive_controls(lease,1100,0.5,gas,steer,brake)&&gas>0&&steer<0&&brake==0,"Active controls unavailable.");
    require(drive_controls(lease,1100,1.1,gas,steer,brake)&&gas==0&&brake==1,"Speed cap did not brake.");
    require(drive_controls(lease,1250,0.5,gas,steer,brake)&&gas==0&&steer==0&&brake==1,"Expired lease did not stop.");
    require(!drive_controls(lease,2750,0,gas,steer,brake),"Lease did not release after braking.");
    for(double value:{-2.0,2.0,std::numeric_limits<double>::infinity()}){altered=command;altered["throttle"]=value;rejects([&]{parse_drive(altered,1000);});}
    altered=command;altered["duration_ms"]=1501;rejects([&]{parse_drive(altered,1000);});
    altered=command;altered["max_speed_mps"]=0;rejects([&]{parse_drive(altered,1000);});
    std::array<unsigned char,input_size> record;record.fill(0xaa);auto original=record;
    write_drive_record(record.data(),0.2f,-0.5f,1.0f);
    for(std::size_t i=0;i<record.size();++i)if(i>=8&&(i<0x10||i>=0x14))require(record[i]==original[i],"Unrelated control field changed.");
    require(fixture("hooklift")&&!fixture("delivered_hooklift"),"Protected fixture handling failed.");
    require(supported_drive_class("hauler")&&!supported_drive_class("excavator_bucket"),"Unsupported machine class accepted.");
    require(supported_drive_class("dozer")&&supported_drive_class("excavator"),"Tracked stock classes missing.");
    record.fill(0xaa);original=record;write_track_record(record.data(),0.2f,0.4f,0);
    float left=0,right=0;std::memcpy(&left,record.data()+0x30,4);std::memcpy(&right,record.data()+0x34,4);
    require(std::abs(left+0.2f)<1e-6&&std::abs(right-0.6f)<1e-6,"Differential track mixing failed.");
    for(std::size_t i=0;i<record.size();++i)if(!((i>=0x30&&i<0x38)||(i>=0x10&&i<0x14)))require(record[i]==original[i],"Tracked drive modified work-tool controls.");
    write_track_record(record.data(),1,1,1);std::memcpy(&left,record.data()+0x30,4);std::memcpy(&right,record.data()+0x34,4);require(left==0&&right==0,"Tracked braking failed.");
    record.fill(0xaa);original=record;write_mod_record(record.data(),0.4f,-0.3f,1);
    for(std::size_t i=0;i<record.size();++i)if(i<0x50||i>=0x5c)require(record[i]==original[i],"Mod drive modified work-tool controls.");
    std::memcpy(&left,record.data()+0x50,4);std::memcpy(&right,record.data()+0x54,4);require(left==0.4f&&right==-0.3f,"Mod drive mapping failed.");
    std::map<std::uintptr_t,double> fields{{0x11d70,0x20000},{0x21fc0,1},{0x21038,0},{0x20104,2000},{0x20108,800},{0x2010c,3000000},{0x20110,6000000},{0x20114,5}};
    auto reader=[&](std::uintptr_t address,auto& value){auto it=fields.find(address);if(it==fields.end())return false;value=static_cast<std::remove_reference_t<decltype(value)>>(it->second);return true;};
    require(powered_mod_vehicle(0x10000,reader),"Powered tracked mod with Trainer boost not recognized.");
    fields[0x2010c]=0;require(!powered_mod_vehicle(0x10000,reader),"Unpowered attachment accepted.");
    fields[0x2010c]=3000000;fields[0x21fc0]=0;require(!powered_mod_vehicle(0x10000,reader),"Unready mod accepted.");
    Json profile{{"boom",{{"offset",32},{"kind","axis"}}},{"attach",{{"offset",224},{"width",1},{"mask",4},{"kind","press"}}},{"range",{{"offset",92},{"kind","state"}}}};
    auto work=parse_work(Json{{"boom",0.4},{"attach",true}},profile);
    record.fill(0xaa);original=record;write_work_record(record.data(),work,false,false);
    float boom=0;std::memcpy(&boom,record.data()+32,4);require(boom==0.4f&&(record[224]&4),"Named work controls not written.");
    for(std::size_t i=0;i<record.size();++i)if(!(i>=32&&i<36)&&i!=224)require(record[i]==original[i],"Work control changed unrelated input.");
    write_work_record(record.data(),work,false,true);require(!(record[224]&4),"Press repeated across ticks.");
    write_work_record(record.data(),work,true,true);std::memcpy(&boom,record.data()+32,4);require(boom==0,"Expired work control did not neutralize.");
    rejects([&]{parse_work(Json{{"unmapped",1}},profile);});rejects([&]{parse_work(Json{{"boom",2}},profile);});
    auto bad=profile;bad["boom"]["offset"]=228;rejects([&]{parse_work(Json{{"boom",1}},bad);});
    bad=profile;bad["boom"]["offset"]=std::numeric_limits<std::size_t>::max()-3;rejects([&]{parse_work(Json{{"boom",1}},bad);});
    record.fill(0xaa);original=record;write_mod_record(record.data(),0.2f,0.3f,0.4f,{0x54,0x58,0x6c});
    std::memcpy(&left,record.data()+0x54,4);require(left==0.2f,"Reordered mod drive profile ignored.");
    // Test latched state persistence, replacement, JSON serialization, and explicit clearing.
    std::vector<WorkField> latched;
    auto st_on=parse_work(Json{{"range",0.75},{"boom",0.2}},profile);
    update_latched_states(latched,st_on);
    require(latched.size()==1&&latched[0].name=="range"&&std::abs(latched[0].value-0.75f)<1e-6,"Latched state not recorded.");
    Json latched_json=Json::object();
    for(const auto& f:latched)latched_json[f.name]=f.width==1?Json(f.value>0.5f):Json(f.value);
    require(std::abs(latched_json.at("range").get<double>()-0.75)<1e-6,"Latched state JSON serialization failed.");
    record.fill(0);write_latched_states(record.data(),latched);
    float range_val=0;std::memcpy(&range_val,record.data()+92,4);require(std::abs(range_val-0.75f)<1e-6,"Latched state not reapplied.");
    auto st_off=parse_work(Json{{"range",0.0}},profile);
    update_latched_states(latched,st_off);
    require(latched.empty(),"Latched state did not clear on zero.");
    auto ma_cmd=command;ma_cmd["op"]="machine_action";validate(ma_cmd,"test",1000);
    auto cs_cmd=command;cs_cmd["op"]="clear_state";validate(cs_cmd,"test",1000);
    // Test opt-in ride-along yield-on-player-input mode.
    altered=command;altered["yield_on_player_input"]=true;rejects([&]{parse_drive(altered,1000);});
    altered["allow_unoccupied"]=true;altered["unoccupied_only"]=true;
    auto ride=parse_drive(altered,1000);
    require(ride.yield_on_player_input&&ride.unoccupied_only,"Ride-along flag did not parse.");
    require(drive_target_allowed(ride,false,false),"Ride-along rejected unoccupied machine.");
    require(drive_target_allowed(ride,true,false),"Ride-along rejected passive passenger.");
    require(!drive_target_allowed(ride,true,true),"Ride-along did not block after player manual input.");
    auto channels=extract_active_input_channels(profile);
    require(channels.size()==2,"extract_active_input_channels should include axis/press and skip state.");
    record.fill(0);
    float range_idle=0.85f;std::memcpy(record.data()+92,&range_idle,4);
    float tiny_noise=0.02f;std::memcpy(record.data()+0,&tiny_noise,4);
    require(!player_input_active(record.data(),0,{0x50,0x54,0x58},channels),"Passive state or sub-deadzone noise falsely triggered yield.");
    float steer_in=0.25f;std::memcpy(record.data()+4,&steer_in,4);
    require(player_input_active(record.data(),0,{0x50,0x54,0x58},channels),"Steering input failed to trigger yield.");
    record.fill(0);
    float track_in=-0.3f;std::memcpy(record.data()+0x34,&track_in,4);
    require(player_input_active(record.data(),1,{0x50,0x54,0x58},channels),"Track input failed to trigger yield.");
    record.fill(0);
    float mod_brake=0.5f;std::memcpy(record.data()+0x58,&mod_brake,4);
    require(player_input_active(record.data(),2,{0x50,0x54,0x58},channels),"Mod brake input failed to trigger yield.");
    record.fill(0);
    float boom_in=0.2f;std::memcpy(record.data()+32,&boom_in,4);
    require(player_input_active(record.data(),1,{0x50,0x54,0x58},channels),"Work axis input failed to trigger yield.");
    record.fill(0);
    record[224]=4;
    require(player_input_active(record.data(),0,{0x50,0x54,0x58},channels),"Work press input failed to trigger yield.");
    // Articulated vehicles hold a non-zero steering angle when idle: baseline delta must not false-trigger,
    // while steering change > 0.03 from baseline must trigger immediately.
    std::array<unsigned char,input_size> base_rec{};
    float held_steer=-0.1028f;std::memcpy(base_rec.data()+4,&held_steer,4);
    record=base_rec;
    require(!player_input_active(record.data(),0,{0x50,0x54,0x58},channels,base_rec.data()),"Held articulated steering angle falsely triggered yield.");
    float nudged_steer=-0.145f;std::memcpy(record.data()+4,&nudged_steer,4);
    require(player_input_active(record.data(),0,{0x50,0x54,0x58},channels,base_rec.data()),"Steering change from held baseline failed to trigger yield.");
    // Test terrain pave_cell_record (grading + gravel layering + compaction + safety clamp).
    unsigned char cin[32]{},cout[32]{};
    float init_base=10.0f,init_th=0.5f;
    std::memcpy(cin,&init_base,4);
    cin[12]=9;std::memcpy(cin+16,&init_th,4); // 0.5m of mat 9 -> old_top = 10.50m
    std::array<double,32> deltas{};
    require(pave_cell_record(cin,cout,4,10.60f,0.20f,0.60f,65535,deltas),"pave_cell_record failed.");
    float out_base=0,t0=0,t1=0;std::uint16_t out_comp=0;
    std::memcpy(&out_base,cout,4);std::memcpy(&out_comp,cout+8,2);std::memcpy(&t0,cout+16,4);std::memcpy(&t1,cout+20,4);
    require(out_comp==65535,"Compaction u16 not written.");
    require((cout[12]&0x1F)==9&&(cout[13]&0x1F)==4,"Gravel layer not placed on top of dirt.");
    require(std::abs((out_base+t0+t1)-10.60f)<1e-4f&&std::abs(t1-0.20f)<1e-4f,"Paved top height or gravel thickness wrong.");
    // Verify max_delta_m clamp prevents extreme elevation jumps.
    deltas.fill(0);
    require(pave_cell_record(cin,cout,4,15.0f,0.20f,0.50f,60000,deltas),"Clamped pave failed.");
    std::memcpy(&out_base,cout,4);std::memcpy(&t0,cout+16,4);std::memcpy(&t1,cout+20,4);
    require(std::abs((out_base+t0+t1)-11.00f)<1e-4f,"max_delta_m safety clamp failed.");
    auto pav_cmd=command;pav_cmd["op"]="pave_cells";validate(pav_cmd,"test",1000);
    auto rm_cmd=command;rm_cmd["op"]="remove";validate(rm_cmd,"test",1000);
    std::cout<<"Session, expiry, validation, lease braking, speed cap, record isolation, latched states, ride-along yield, terrain paving, machine removal, player handoff and class tests passed.\n";
}

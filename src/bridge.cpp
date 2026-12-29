#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "../vendor/modloader/modloader.h"
#include "core.h"
#include "game_layout.h"
#include "vehicle_support.h"
#include "work_controls.h"
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <vector>

// Object layouts and guarded game calls are based on veilednet's MIT-licensed
// Mod Loader 4.1.6 and Trainer 1.7.3 plus exact-build analysis of 8bc760ee0dcf.
// See THIRD_PARTY.md and licenses/.
namespace {
using bridge::Json;
namespace fs=std::filesystem;
constexpr const char* mod="agent_bridge";
const MLApi* ml=nullptr;
using Step=void(*)(std::uintptr_t);
Step original_step=nullptr;
fs::path game_dir,io_dir;
bool initialized=false,layout_ok=false,hook_ok=false;
std::string session,last_id,last_error;
std::uint64_t last_poll=0,last_snapshot=0,last_tick_time=0;
std::uintptr_t last_site=0;
bridge::Drive drive;
std::vector<bridge::WorkField> work_fields;
std::vector<bridge::InputChannel> drive_work_channels;
bool work_pulse_sent=false;
std::map<std::string,std::vector<bridge::WorkField>> latched_states;
std::set<std::string> player_yielded_machines;
bool have_baseline_player_record=false;
std::string baseline_player_machine;
std::array<unsigned char,bridge::input_size> baseline_player_record{};
Json work_schema;
std::string schema_text;
std::string capture_machine;
std::uint64_t capture_until=0;
std::vector<std::array<unsigned char,bridge::input_size>> capture_records;
double drive_previous[3]={};
std::uint64_t drive_previous_time=0;
double drive_speed=0;
struct Previous {std::array<double,3> position;std::uint32_t tick;};
std::map<std::string,Previous> previous_positions;

std::uint64_t epoch_ms() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
}
bool copy_in(std::uintptr_t address,void* output,std::size_t size) {
    if(!address||!output)return false;
    __try {std::memcpy(output,reinterpret_cast<void*>(address),size);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
template<class T> T read(std::uintptr_t address,T fallback={}) {T value{};return copy_in(address,&value,sizeof value)?value:fallback;}
bool store_flag(std::uintptr_t address,unsigned char value) {
    __try {*reinterpret_cast<unsigned char*>(address)=value;return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool store_u16(std::uintptr_t address,std::uint16_t value) {
    __try {*reinterpret_cast<std::uint16_t*>(address)=value;return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool store_i32(std::uintptr_t address,std::int32_t value) {
    __try {*reinterpret_cast<std::int32_t*>(address)=value;return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool increment_u32(std::uintptr_t address) {
    __try {*reinterpret_cast<std::uint32_t*>(address)+=1;return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
template<std::size_t N> bool guard(std::uint32_t rva,const std::array<unsigned char,N>& expected) {
    std::array<unsigned char,N> actual{};
    return copy_in(reinterpret_cast<std::uintptr_t>(ml->game)+rva,actual.data(),N)&&actual==expected;
}
std::string game_string(std::uintptr_t address,std::size_t limit=512) {
    auto pointer=read<std::uintptr_t>(address);auto size=read<std::uint64_t>(address+8);
    if(!pointer||!size||size>limit)return {};
    std::string result(static_cast<std::size_t>(size),'\0');
    return copy_in(pointer,result.data(),result.size())?result:std::string();
}
std::string c_string(std::uintptr_t address) {
    char value[256]{};
    for(std::size_t i=0;i<sizeof(value)-1;++i){if(!copy_in(address+i,value+i,1))return {};if(!value[i])return value;}
    return {};
}
std::uint64_t machine_count(std::uintptr_t site) {auto n=read<std::uint64_t>(site+0x15768);return n<=4096?n:0;}
std::uintptr_t machine_at(std::uintptr_t site,std::uint64_t index) {
    if(index>=machine_count(site))return 0;
    return read<std::uintptr_t>(read<std::uintptr_t>(site+0x15760)+index*8);
}
std::string machine_name(std::uintptr_t machine) {
    char name[128]{};return machine&&ml->MachineName(machine,name,sizeof name)>0?name:"";
}
std::string machine_class(std::uintptr_t site,std::uint64_t index) {
    if(index>=read<std::uint64_t>(site+0x15780))return {};
    return game_string(read<std::uintptr_t>(read<std::uintptr_t>(site+0x15778)+index*8),128);
}
bool try_find_machine(std::uintptr_t site,const std::string& name,std::uint64_t& out) {
    for(std::uint64_t i=0,n=machine_count(site);i<n;++i){if(machine_name(machine_at(site,i))==name){out=i;return true;}}
    return false;
}
std::uint64_t find_machine(std::uintptr_t site,const std::string& name) {
    std::uint64_t index=0;
    if(try_find_machine(site,name,index))return index;
    throw std::runtime_error("Machine not found: "+name);
}
bool find_machine_ptr(std::uintptr_t site,std::uintptr_t ptr,std::uint64_t& out) {
    if(!ptr)return false;
    for(std::uint64_t i=0,n=machine_count(site);i<n;++i){if(machine_at(site,i)==ptr){out=i;return true;}}
    return false;
}
std::string drive_adapter(std::uintptr_t site,std::uint64_t index) {
    auto machine=machine_at(site,index);auto cls=machine_class(site,index);
    if(!machine||bridge::fixture(machine_name(machine)))return {};
    if(bridge::supported_drive_class(cls))return (cls=="excavator"||cls=="dozer")?"stock_tracks":"stock_common";
    if(bridge::powered_mod_vehicle(machine,[](std::uintptr_t address,auto& value){return copy_in(address,&value,sizeof value);}))return "format2_powered";
    return {};
}
bool position(std::uintptr_t machine,double out[3]) {
    alignas(32) double value[4]{};
    __try {
        auto table=*reinterpret_cast<void***>(machine);
        reinterpret_cast<void*(*)(double*,std::uintptr_t)>(table[30])(value,machine);
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    for(int i=0;i<3;++i){if(!std::isfinite(value[i])||std::abs(value[i])>1e7)return false;out[i]=value[i];}
    return true;
}
bool rotation(std::uintptr_t machine,double* yaw) {
    // Public-build virtual slot 31 returns a body frame: float4 basis columns,
    // padding to +0x40, then double4 translation. Figure::Rotation is not a
    // polymorphic vehicle getter and returns misleading zero headings here.
    alignas(32) unsigned char frame[128]{};
    __try {
        auto table=*reinterpret_cast<void***>(machine);
        reinterpret_cast<void*(*)(void*,std::uintptr_t)>(table[31])(frame,machine);
    }
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    float basis[12]{};std::memcpy(basis,frame,sizeof basis);
    for(int i=0;i<3;++i){double norm=0;for(int j=0;j<3;++j){double value=basis[i*4+j];if(!std::isfinite(value))return false;norm+=value*value;}if(norm<0.8||norm>1.2)return false;}
    double x=basis[8],z=basis[10];
    if(x*x+z*z<0.1)return false;
    *yaw=std::atan2(x,z)*57.295779513;
    return std::isfinite(*yaw);
}
// Exact-build vtable capability probes verified from 0xd2c410, 0xd2c1c0, 0xd2c340, 0xd2f060.
bool has_warning_light(std::uintptr_t machine) {
    __try {
        auto table=*reinterpret_cast<void***>(machine);
        auto cfg=reinterpret_cast<std::uintptr_t(*)(std::uintptr_t)>(table[0x28/8])(machine);
        return cfg&&*reinterpret_cast<std::uint64_t*>(cfg+0x278)!=0;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool has_grade_hold(std::uintptr_t machine) {
    __try {
        auto table=*reinterpret_cast<void***>(machine);
        return reinterpret_cast<std::uintptr_t(*)(std::uintptr_t)>(table[0x270/8])(machine)!=0;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool has_tilt_lock(std::uintptr_t machine) {
    if(!has_grade_hold(machine))return false;
    __try {
        auto table=*reinterpret_cast<void***>(machine);
        return reinterpret_cast<unsigned char(*)(std::uintptr_t)>(table[0x288/8])(machine)!=0;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool has_outlets(std::uintptr_t machine) {
    __try {
        auto table=*reinterpret_cast<void***>(machine);
        return reinterpret_cast<unsigned char(*)(std::uintptr_t)>(table[0x2B0/8])(machine)!=0;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
int engage_grade_hold(std::uintptr_t site,std::uintptr_t machine) {
    __try {return reinterpret_cast<int(*)(std::uintptr_t,std::uintptr_t)>(ml->game+layout::hold_grade_engage)(site,machine);}
    __except(EXCEPTION_EXECUTE_HANDLER){return -1;}
}
bool run_outlets(std::uintptr_t site,std::uintptr_t machine) {
    __try {
        auto hitch=reinterpret_cast<std::uintptr_t(*)(std::uintptr_t,std::uintptr_t)>(ml->game+layout::hitch_lookup)(site,machine);
        if(!hitch)return false;
        reinterpret_cast<void(*)(std::uintptr_t)>(ml->game+layout::outlets_run)(hitch);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool call_detach_tiltrotator(std::uintptr_t site,std::uint64_t index,const char** refusal) {
    *refusal=nullptr;
    __try {
        *refusal=reinterpret_cast<const char*(*)(std::uintptr_t,std::uint64_t)>(ml->game+layout::detach_tiltrotator)(site,index);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
std::string site_path(std::uintptr_t site) {
    for(int delta: {0,8,-8,16,-16,24,-24,32,-32,40,-40,48,-48,56,-56,64,-64}) {
        auto value=game_string(site+0x5D20+delta);
        if(value.size()>=6&&value.compare(value.size()-5,5,".toml")==0)return value;
    }
    return {};
}
bool in_world(std::uintptr_t site) {
    auto path=site_path(site);auto name=fs::path(path).filename().string();
    return site&&!path.empty()&&name!="start.toml";
}
std::array<double,4> map_bounds(std::uintptr_t site) {
    int blocks[4]{};float metres=read<float>(site+0x3A24);
    if(!copy_in(site+0x2C20,blocks,sizeof blocks)||!std::isfinite(metres)||metres<=0||metres>1000)throw std::runtime_error("Map bounds unavailable.");
    std::array<double,4> bounds{blocks[0]*double(metres),blocks[1]*double(metres),(blocks[0]+blocks[2])*double(metres),(blocks[1]+blocks[3])*double(metres)};
    if(!(bounds[2]>bounds[0]&&bounds[3]>bounds[1]))throw std::runtime_error("Invalid map bounds.");
    return bounds;
}
void check_point(std::uintptr_t site,double x,double z) {
    auto bounds=map_bounds(site);
    if(!std::isfinite(x)||!std::isfinite(z)||x<bounds[0]+2||x>bounds[2]-2||z<bounds[1]+2||z>bounds[3]-2)throw std::runtime_error("Point is outside the playable map.");
}
bool ground(std::uintptr_t site,float x,float z,float* height) {
    __try {*height=reinterpret_cast<float(*)(std::uintptr_t,float,float)>(ml->game+layout::ground_height)(site,x,z);}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    return std::isfinite(*height)&&std::abs(*height)<1e5;
}
struct GroundGrid {
    std::uintptr_t ground=0;
    std::uint32_t w=0,d=0,bw=0;
    std::int32_t origin_x=0,origin_z=0;
    float cell_m=0.25f;
};
GroundGrid read_ground_grid(std::uintptr_t site) {
    GroundGrid g;
    g.ground=site+0x3978;
    g.w=read<std::uint32_t>(g.ground+0x9C);
    g.d=read<std::uint32_t>(g.ground+0xA0);
    g.bw=read<std::uint32_t>(g.ground+0xA4);
    g.cell_m=read<float>(site+0x3A24);
    g.origin_x=read<std::int32_t>(site+0x3A34);
    g.origin_z=read<std::int32_t>(site+0x3A38);
    if(!g.w||!g.d||!g.bw||g.w>16384||g.d>16384||!std::isfinite(g.cell_m)||g.cell_m<=0.01f||g.cell_m>10.0f)throw std::runtime_error("Ground grid layout unavailable.");
    return g;
}
bool read_top_cell(const GroundGrid& g,double world_x,double world_z,std::int32_t out_at[3],unsigned char out_cell[32],float* out_top_y,int* out_cx,int* out_cz) {
    int cx=static_cast<int>(std::floor(static_cast<float>(world_x)/g.cell_m))-g.origin_x;
    int cz=static_cast<int>(std::floor(static_cast<float>(world_z)/g.cell_m))-g.origin_z;
    if(cx<0||cz<0||cx>=static_cast<int>(g.w)||cz>=static_cast<int>(g.d))return false;
    std::uint32_t col=static_cast<std::uint32_t>(cz)*g.w+static_cast<std::uint32_t>(cx);
    if(out_cx)*out_cx=cx;
    if(out_cz)*out_cz=cz;
    __try {
        float top_y=reinterpret_cast<float(*)(std::uintptr_t,std::int32_t,std::int32_t)>(ml->game+layout::cell_height)(g.ground,cx,cz);
        if(!std::isfinite(top_y))return false;
        if(out_top_y)*out_top_y=top_y;
        reinterpret_cast<std::int32_t*(*)(std::int32_t*,std::uintptr_t,std::uint32_t,float)>(ml->game+layout::top_cell_handle)(out_at,g.ground,col,top_y);
        const unsigned char* src=nullptr;
        if(out_at[1]<0){
            src=reinterpret_cast<const unsigned char*(*)(std::uintptr_t,std::uint32_t)>(ml->game+layout::cell_at)(g.ground,col);
        } else {
            auto levels=*reinterpret_cast<std::uintptr_t*>(g.ground+0x238);
            auto pool=*reinterpret_cast<std::uintptr_t*>(g.ground+0x270);
            if(!levels||!pool)return false;
            std::uintptr_t blk=(std::uintptr_t(cz>>5)*g.bw)+(cx>>5);
            const auto* chunks=*reinterpret_cast<const std::uint32_t* const*>(levels+blk*24);
            auto count=*reinterpret_cast<const std::uint64_t*>(levels+blk*24+8);
            if(!chunks||static_cast<std::uint64_t>(out_at[1])>=count)return false;
            src=reinterpret_cast<const unsigned char*>(pool+((std::uintptr_t(chunks[out_at[1]])<<10)+std::uintptr_t(out_at[2]))*32);
        }
        if(!src)return false;
        std::memcpy(out_cell,src,32);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool write_cell(const GroundGrid& g,const std::int32_t at[3],const unsigned char cell[32]) {
    __try {
        reinterpret_cast<void(*)(std::uintptr_t,const std::int32_t*,const unsigned char*)>(ml->game+layout::put_cell)(g.ground,at,cell);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
Json list_materials(std::uintptr_t site) {
    auto base=read<std::uintptr_t>(site+0x31B8);
    auto count=read<std::uint64_t>(site+0x31C0);
    if(!base||count>256)throw std::runtime_error("Material table unavailable.");
    auto tally_base=read<std::uintptr_t>(site+0x1DB20);
    auto tally_count=read<std::uint64_t>(site+0x1DB28);
    Json rows=Json::array();
    for(std::uint64_t i=0;i<count;++i){
        auto entry=base+i*0x178;
        Json row{{"id",i},{"name",game_string(entry,128)}};
        if(tally_base&&i<tally_count&&tally_count<=256){
            double m3=read<double>(tally_base+i*8,0.0);
            if(std::isfinite(m3))row["tally_m3"]=m3;
        }
        rows.push_back(row);
    }
    auto g=read_ground_grid(site);
    return {{"materials",rows},{"grid",{{"w",g.w},{"d",g.d},{"bw",g.bw},{"origin_x",g.origin_x},{"origin_z",g.origin_z},{"cell_m",g.cell_m}}}};
}
bool update_material_tallies(std::uintptr_t site,const std::array<double,32>& delta_m,double cell_area) {
    auto tally_base=read<std::uintptr_t>(site+0x1DB20);
    auto tally_count=read<std::uint64_t>(site+0x1DB28);
    if(!tally_base||tally_count>256)return false;
    __try {
        for(std::size_t i=0;i<32&&i<tally_count;++i){
            if(std::abs(delta_m[i])<1e-9)continue;
            double* slot=reinterpret_cast<double*>(tally_base+i*8);
            if(std::isfinite(*slot))*slot=std::max(0.0,*slot+delta_m[i]*cell_area);
        }
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool place(std::uintptr_t site,std::uint64_t index,float x,float z,float yaw) {
    float target[3]{x,z,yaw*0.0174532925199f};
    __try {return reinterpret_cast<bool(*)(std::uintptr_t,std::uint64_t,std::uint64_t,const float*,int)>(ml->game+layout::place_machine)(site,index,0,target,1);}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool remove_machine_slot(std::uintptr_t site,std::uint64_t index) {
    __try {
        reinterpret_cast<void(*)(std::uintptr_t,std::uint64_t)>(ml->game+layout::remove_machine)(site,index);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
struct Span {std::uintptr_t first;std::uint64_t count;};
bool catalog_span(Span* span) {
    __try {reinterpret_cast<void(*)(Span*)>(ml->game+layout::catalog)(span);return span->first&&span->count<=4096;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
Json catalog() {
    Span span{};Json rows=Json::array();if(!catalog_span(&span))return rows;
    for(std::uint64_t i=0;i<span.count;++i){auto row=span.first+i*0x20;auto id=c_string(read<std::uintptr_t>(row));if(!id.empty())rows.push_back({{"id",id},{"name",c_string(read<std::uintptr_t>(row+8))},{"type",read<std::uint64_t>(row+0x18)&0xffff}});}
    return rows;
}
struct NativeString {const char* pointer;std::uint64_t size;char local[16];};
int spawn(std::uintptr_t site,const char* item) {
    NativeString row{};row.size=std::strlen(item);row.pointer=item;
    if(row.size<sizeof row.local){std::memcpy(row.local,item,row.size+1);row.pointer=row.local;}
    __try {return reinterpret_cast<int(*)(std::uintptr_t,const NativeString*,void*,std::uint32_t)>(ml->game+layout::spawn_beside)(site,&row,nullptr,0);}
    __except(EXCEPTION_EXECUTE_HANDLER){return -1;}
}
bool order_item(std::uintptr_t site,const char* item,const char* wearing,bool station,bool with_tiltrotator,bool with_thumb,bool with_tailgate,std::int32_t machine_index,bool is_new) {
    alignas(16) unsigned char row[0x50]{};
    *reinterpret_cast<const char**>(row)=item;*reinterpret_cast<std::uint64_t*>(row+8)=std::strlen(item);
    *reinterpret_cast<const char**>(row+0x20)=wearing?*wearing?wearing:reinterpret_cast<const char*>(row+0x30):reinterpret_cast<const char*>(row+0x30);
    *reinterpret_cast<std::uint64_t*>(row+0x28)=wearing?std::strlen(wearing):0;
    row[0x40]=1; // bring / order
    row[0x41]=with_tiltrotator?1:0;
    row[0x42]=station?1:0;
    row[0x43]=with_thumb?1:0;
    row[0x44]=with_tailgate?1:0;
    *reinterpret_cast<std::int32_t*>(row+0x48)=machine_index;
    row[0x4C]=is_new?1:0;
    __try{reinterpret_cast<void(*)(std::uintptr_t,void*)>(ml->game+layout::shop_order)(site,row);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void atomic_json(const fs::path& target,const Json& value) {
    auto temporary=target;temporary+=L".tmp";
    {std::ofstream output(temporary,std::ios::binary|std::ios::trunc);output<<value.dump(2);if(!output)throw std::runtime_error("Cannot write bridge response.");}
    if(!MoveFileExW(temporary.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Cannot publish bridge response.");
}
std::string read_text(const fs::path& file,std::size_t limit) {
    if(!fs::is_regular_file(file)||fs::file_size(file)>limit)return {};
    std::ifstream input(file,std::ios::binary);return std::string(std::istreambuf_iterator<char>(input),{});
}
Json mod_inventory() {
    Json result=Json::array();
    for(const auto& entry:fs::directory_iterator(game_dir/L"mods")) {
        if(!entry.is_directory()||entry.is_symlink())continue;
        auto id=entry.path().filename().string();if(!bridge::valid_id(id)||id[0]=='_'||id[0]=='.')continue;
        auto manifest=read_text(entry.path()/L"mod.toml",256*1024);if(manifest.empty())continue;
        result.push_back({{"id",id},{"manifest",manifest},{"settings",read_text(game_dir/L"mod_configs"/(id+".ini"),256*1024)}});
    }
    return result;
}
// Exact-build native coupling graph verified from 0x3195ae (quick-coupler), 0x5a27dd (hitch), and 0xd2fb67 (hooklift body).
struct ParentLink {std::uintptr_t parent=0;std::uint64_t index=0;const char* link_type="";};
ParentLink attached_parent(std::uintptr_t site,std::uintptr_t child) {
    if(!child)return {};
    auto candidate=read<std::uintptr_t>(child+0x1050);
    std::uint64_t pidx=0;
    if(candidate&&candidate!=child&&find_machine_ptr(site,candidate,pidx))return {candidate,pidx,"attachment_parent_ptr"};
    for(std::uint64_t i=0,n=machine_count(site);i<n;++i){
        auto other=machine_at(site,i);
        if(!other||other==child)continue;
        if(machine_class(site,i)=="hooklift"&&read<std::uintptr_t>(other+0x1220)==child)return {other,i,"hooklift_body"};
    }
    return {};
}
std::uintptr_t coupling_root(std::uintptr_t site,std::uintptr_t machine) {
    auto cur=machine;
    for(int depth=0;depth<4;++depth){
        auto link=attached_parent(site,cur);
        if(!link.parent||link.parent==machine)break;
        cur=link.parent;
    }
    return cur;
}
Json connections(std::uintptr_t site,std::uintptr_t machine) {
    Json rows=Json::array();
    std::set<std::uintptr_t> seen;
    auto parent=attached_parent(site,machine);
    if(parent.parent){
        seen.insert(parent.parent);
        rows.push_back({{"name",machine_name(parent.parent)},{"class",machine_class(site,parent.index)},{"role","parent"},{"link_type",parent.link_type}});
    }
    for(std::uint64_t i=0,n=machine_count(site);i<n;++i){
        auto other=machine_at(site,i);
        if(!other||other==machine||seen.count(other))continue;
        auto link=attached_parent(site,other);
        if(link.parent==machine){
            seen.insert(other);
            rows.push_back({{"name",machine_name(other)},{"class",machine_class(site,i)},{"role","child"},{"link_type",link.link_type}});
        }
    }
    return rows;
}
bool player_owns_target(std::uintptr_t site,std::uintptr_t machine) {
    auto controlled=ml->Controlled(site);
    if(!controlled||!machine)return false;
    if(controlled==machine)return true;
    if(machine_name(controlled).find("walker")==0)return false;
    return coupling_root(site,machine)==coupling_root(site,controlled);
}
Json available_actions(std::uintptr_t site,std::uint64_t index,std::uintptr_t machine,const std::string& cls,bool walker) {
    Json actions=Json::array();
    if(walker||!machine)return actions;
    if(has_warning_light(machine))actions.push_back("warning_light");
    if(has_grade_hold(machine))actions.push_back("hold_grade");
    if(has_tilt_lock(machine))actions.push_back("tilt_lock");
    if(has_outlets(machine))actions.push_back("rear_hydraulics");
    if(index<read<std::uint64_t>(site+0x15DA0)&&read<std::uintptr_t>(site+0x15D98)!=0)actions.push_back("horn");
    if(cls=="hooklift"){
        actions.push_back("lift_axle");
        auto tipper=read<std::uintptr_t>(machine+0x1220);
        if(tipper&&read<unsigned char>(tipper+0x1420)==1)actions.push_back("tailgate_lock");
    } else if(read<unsigned char>(machine+0x1420)==1){
        actions.push_back("tailgate_lock");
    }
    if(cls=="excavator"&&read<unsigned char>(machine+0x15A9)==1)actions.push_back("detach_tiltrotator");
    return actions;
}
Json work_profile(std::uintptr_t site,std::uint64_t index) {
    auto text=read_text(game_dir/L"mods/agent_bridge/control_profiles.json",1024*1024);
    if(text!=schema_text){auto parsed=Json::parse(text);if(parsed.at("game_id")!=layout::game_id)throw std::runtime_error("Work schema does not match this game build.");work_schema=std::move(parsed);schema_text=text;}
    auto cls=machine_class(site,index);
    return work_schema.value("profiles",Json::object()).value(cls,Json::object()).value("controls",Json::object());
}
bool store_work(std::uintptr_t site,std::uint64_t index,bool expired) {
    __try {
        auto count=*reinterpret_cast<std::uint64_t*>(site+0x15960);auto base=*reinterpret_cast<std::uintptr_t*>(site+0x15958);
        if(!base||index>=count||count>4096)return false;
        bridge::write_work_record(reinterpret_cast<unsigned char*>(base+index*bridge::input_size),work_fields,expired,work_pulse_sent);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool store_latched(std::uintptr_t site,std::uint64_t index,const std::vector<bridge::WorkField>& fields) {
    __try {
        auto count=*reinterpret_cast<std::uint64_t*>(site+0x15960);auto base=*reinterpret_cast<std::uintptr_t*>(site+0x15958);
        if(!base||index>=count||count>4096)return false;
        bridge::write_latched_states(reinterpret_cast<unsigned char*>(base+index*bridge::input_size),fields);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool read_input_record(std::uintptr_t site,std::uint64_t index,std::array<unsigned char,bridge::input_size>& out) {
    auto count=read<std::uint64_t>(site+0x15960);auto base=read<std::uintptr_t>(site+0x15958);
    if(!base||index>=count||count>4096)return false;
    return copy_in(base+index*bridge::input_size,out.data(),out.size());
}
void clear_saved_player_record() {
    have_baseline_player_record=false;
    baseline_player_machine.clear();
}
int adapter_code(const std::string& adapter) {
    return adapter=="stock_tracks"?1:adapter=="format2_powered"?2:0;
}
Json snapshot(std::uintptr_t site) {
    auto now=GetTickCount64();auto tick=read<std::uint32_t>(site+0x174BC);
    if(site!=last_site){previous_positions.clear();drive={};work_fields.clear();drive_work_channels.clear();latched_states.clear();player_yielded_machines.clear();clear_saved_player_record();last_site=site;drive_previous_time=0;}
    Json result{{"bridge_version",bridge::version},{"session",session},{"generated_unix_ms",epoch_ms()},{"game_id",ml->game_id},{"loader_version",ml->loader_version},{"layout_verified",layout_ok},{"control_hook",hook_ok},{"site_path",site_path(site)},{"in_world",in_world(site)},{"tick",tick},{"drive_active",drive.active},{"drive_machine",drive.machine},{"last_error",last_error}};
    int player=0;result["multiplayer"]=ml->Session(&player)!=0;
    result["controlled"]=machine_name(ml->Controlled(site));
    result["drive_mode"]=drive.active?(drive.yield_on_player_input?"assistant_ride_along":(drive.unoccupied_only?"assistant":"selected_vehicle")):"idle";
    result["player_yielded_machines"]=Json(player_yielded_machines);
    result["order_in_progress"]=in_world(site)&&(read<unsigned char>(site+0x11458)!=0);
    double player_position[3]{};if(ml->PlayerPos(site,player_position))result["player_position"]=player_position;
    result["machines"]=Json::array();
    auto control_base=read<std::uintptr_t>(site+0x15958);auto control_count=read<std::uint64_t>(site+0x15960);
    for(std::uint64_t i=0,count=machine_count(site);i<count;++i) {
        auto machine=machine_at(site,i);if(!machine)continue;
        auto name=machine_name(machine);auto cls=machine_class(site,i);double xyz[3]{};double yaw=0;
        bool walker=cls=="walker"||name.find("walker")!=std::string::npos;
        bool have_position=walker?copy_in(machine+0x1140,xyz,sizeof xyz):position(machine,xyz);
        auto adapter=drive_adapter(site,i);
        Json row{{"index",i},{"name",name},{"class",cls},{"drive_supported",!adapter.empty()},{"drive_adapter",adapter}};
        if(have_position){
            row["position"]=xyz;
            auto previous=previous_positions.find(name);
            if(previous!=previous_positions.end()&&tick>previous->second.tick&&tick-previous->second.tick<600){double dt=(tick-previous->second.tick)/60.0;auto& p=previous->second.position;row["speed_mps"]=std::hypot(xyz[0]-p[0],xyz[2]-p[2])/dt;}
            previous_positions[name]={{xyz[0],xyz[1],xyz[2]},tick};
        }
        if(!walker&&rotation(machine,&yaw)){row["yaw_degrees"]=yaw;row["yaw_source"]="body_frame";}
        if(!walker){
            auto parent=attached_parent(site,machine);
            if(parent.parent)row["coupled_parent"]=machine_name(parent.parent);
            if(has_warning_light(machine))row["warning_light"]=read<unsigned char>(machine+0x5E8)!=0;
            if(has_grade_hold(machine))row["hold_grade"]=read<unsigned char>(machine+0x5EC)!=0;
            if(has_tilt_lock(machine))row["tilt_lock"]=read<unsigned char>(machine+0x5FC)!=0;
            if(cls=="dozer")row["auto_tilt"]=read<unsigned char>(machine+0x5FC)!=0;
            if(cls=="hooklift")row["lift_axle"]=read<unsigned char>(machine+0x1212)!=0;
            if(read<unsigned char>(machine+0x1420)==1)row["tailgate_locked"]=read<unsigned char>(machine+0x166C)!=0;
            if(cls=="excavator"){
                row["has_tiltrotator"]=read<unsigned char>(machine+0x15A9)!=0;
                row["engine_state"]=read<unsigned char>(machine+0xCD4);
                float arm[5]{};
                if(copy_in(machine+0x1864,arm,sizeof arm)){
                    row["arm_rad"]={{"slew",arm[0]},{"boom",arm[1]},{"stick",arm[2]},{"bucket",arm[3]},{"thumb",arm[4]}};
                }
            }
        }
        auto latched_it=latched_states.find(name);
        Json latched_json=Json::object();
        if(latched_it!=latched_states.end())for(const auto& f:latched_it->second)latched_json[f.name]=f.width==1?Json(f.value>0.5f):Json(f.value);
        row["latched_states"]=latched_json;
        if(control_base&&i<control_count&&control_count<=4096){auto record=control_base+i*bridge::input_size;row["input"]={{"throttle",read<float>(record)},{"steering",read<float>(record+4)},{"brake",read<float>(record+0x10)}};row["control_values"]=Json::array();for(int offset=0;offset<0xe0;offset+=4)row["control_values"].push_back(read<float>(record+offset));}
        row["control_bytes"]=Json::array();if(control_base&&i<control_count&&control_count<=4096)for(std::size_t b=0;b<bridge::input_size;++b)row["control_bytes"].push_back(read<unsigned char>(control_base+i*bridge::input_size+b));
        row["work_controls"]=work_profile(site,i);
        row["work_values"]=Json::object();
        if(control_base&&i<control_count&&control_count<=4096){auto record=control_base+i*bridge::input_size;for(auto it=row["work_controls"].begin();it!=row["work_controls"].end();++it){auto offset=it.value().at("offset").get<std::size_t>();auto width=it.value().value("width",4u);if(offset>=bridge::input_size||width>bridge::input_size-offset)continue;if(width==4)row["work_values"][it.key()]=read<float>(record+offset);else if(width==1)row["work_values"][it.key()]=(read<unsigned char>(record+offset)&it.value().value("mask",255u))!=0;}}
        result["machines"].push_back(row);
    }
    result["tick_recent"]=last_tick_time&&now-last_tick_time<1000;
    return result;
}
void require_world(std::uintptr_t site) {
    int player=0;
    if(!layout_ok||!in_world(site))throw std::runtime_error("Load the existing world before issuing game commands.");
    if(ml->Session(&player))throw std::runtime_error("Bridge mutations are disabled in multiplayer sessions.");
}
void check_assistant_ownership(std::uintptr_t site,std::uintptr_t machine,const Json& command) {
    bool allow_unoccupied=command.value("allow_unoccupied",false);
    bool unoccupied_only=command.value("unoccupied_only",allow_unoccupied);
    if(unoccupied_only&&!allow_unoccupied)throw std::runtime_error("Assistant actions require allow_unoccupied.");
    bool owned=player_owns_target(site,machine);
    bool allowed=unoccupied_only?!owned:(allow_unoccupied||owned);
    if(!allowed)throw std::runtime_error(unoccupied_only?"Assistant mode cannot act on the player's current vehicle.":"Select the controlled vehicle or explicitly allow unoccupied actions.");
}
Json execute(std::uintptr_t site,const Json& command) {
    std::string op=command.at("op");
    if(op=="snapshot")return snapshot(site);
    if(op=="catalog")return catalog();
    if(op=="mod_inventory")return mod_inventory();
    if(op=="control_trace"){Json rows=Json::array();for(const auto& row:capture_records)rows.push_back(row);return {{"machine",capture_machine},{"records",rows},{"recording",GetTickCount64()<capture_until}};}
    if(op=="stop"){
        if(drive.active){drive.until=GetTickCount64();drive.release_at=drive.until+1500;}
        bool cleared=command.value("clear_states",false);
        if(cleared)latched_states.clear();
        return {{"stopping",drive.machine},{"cleared_states",cleared}};
    }
    if(op=="clear_state"){
        if(command.contains("machine")&&!command["machine"].is_null()){
            auto m=command.at("machine").get<std::string>();if(!bridge::valid_id(m))throw std::runtime_error("Invalid machine name.");
            latched_states.erase(m);return {{"cleared",m}};
        }
        latched_states.clear();return {{"cleared","all"}};
    }
    if(op=="set_setting"){
        auto id=command.at("mod").get<std::string>(),key=command.at("key").get<std::string>(),value=command.at("value").get<std::string>();
        if(!bridge::valid_id(id)||key.empty()||key.size()>100||value.size()>128||key.find_first_of("\r\n=")!=std::string::npos||value.find_first_of("\r\n")!=std::string::npos)throw std::runtime_error("Invalid setting.");
        char old[256]{};if(!ml->Setting(id.c_str(),key.c_str(),old,sizeof old))throw std::runtime_error("Setting is not registered with Mod Loader.");
        if(!ml->SetSetting(id.c_str(),key.c_str(),value.c_str()))throw std::runtime_error("Mod Loader rejected the setting.");
        return {{"mod",id},{"key",key},{"previous",old},{"value",value}};
    }
    require_world(site);
    if(op=="ground"){
        auto points=command.at("points");if(!points.is_array()||points.size()>121)throw std::runtime_error("Ground requests allow at most 121 points.");
        Json result=Json::array();for(const auto& point:points){double x=point.at(0),z=point.at(1);check_point(site,x,z);float y=0;if(!ground(site,float(x),float(z),&y))throw std::runtime_error("Ground height unavailable.");result.push_back({x,y,z});}return result;
    }
    if(op=="materials")return list_materials(site);
    if(op=="inspect_cells"){
        auto points=command.at("points");if(!points.is_array()||points.size()>64)throw std::runtime_error("inspect_cells allows at most 64 points.");
        auto g=read_ground_grid(site);
        Json rows=Json::array();
        for(const auto& pt:points){
            double x=pt.at(0),z=pt.at(1);check_point(site,x,z);
            std::int32_t at[3]{};unsigned char cell[32]{};float top_y=0;int cx=0,cz=0;
            if(!read_top_cell(g,x,z,at,cell,&top_y,&cx,&cz)){rows.push_back({{"x",x},{"z",z},{"ok",false}});continue;}
            float base_y=0;std::uint32_t u32_4=0;std::uint16_t comp=0,u16_a=0;
            std::memcpy(&base_y,cell,4);std::memcpy(&u32_4,cell+4,4);std::memcpy(&comp,cell+8,2);std::memcpy(&u16_a,cell+10,2);
            Json layers=Json::array();
            for(int i=0;i<4;++i){
                float th=0;std::memcpy(&th,cell+16+i*4,4);
                layers.push_back({{"mat_id",cell[12+i]&0x1Fu},{"mat_flags",cell[12+i]>>5},{"thickness",th}});
            }
            std::ostringstream hex;hex<<std::hex;
            for(int i=0;i<32;++i){if(cell[i]<16)hex<<'0';hex<<int(cell[i]);}
            rows.push_back({{"x",x},{"z",z},{"ok",true},{"cx",cx},{"cz",cz},{"col",at[0]},{"level",at[1]},{"local",at[2]},{"top_y",top_y},{"base_y",base_y},{"u32_4",u32_4},{"compaction_u16",comp},{"u16_a",u16_a},{"layers",layers},{"raw_hex",hex.str()}});
        }
        return rows;
    }
    if(op=="pave_cells"){
        auto mat_count=read<std::uint64_t>(site+0x31C0);
        int mat_id=static_cast<int>(bridge::number(command,"material_id",0,31));
        if(static_cast<std::uint64_t>(mat_id)>=mat_count)throw std::runtime_error("material_id exceeds site materials.");
        int comp_u16=static_cast<int>(bridge::number(command,"compaction_u16",-1,65535,-1));
        float max_delta=static_cast<float>(bridge::number(command,"max_delta_m",0.05,2.0,0.60));
        auto cells=command.at("cells");
        if(!cells.is_array()||cells.empty()||cells.size()>2048)throw std::runtime_error("pave_cells requires 1 to 2048 cells.");
        auto g=read_ground_grid(site);
        std::array<double,32> mat_delta_m{};
        std::size_t updated=0,skipped=0;
        for(const auto& item:cells){
            double x=item.at(0),z=item.at(1);
            float target_y=item.at(2).get<float>(),gravel_m=item.at(3).get<float>();
            check_point(site,x,z);
            std::int32_t at[3]{};unsigned char in_cell[32]{},out_cell[32]{};
            if(!read_top_cell(g,x,z,at,in_cell,nullptr,nullptr,nullptr)){++skipped;continue;}
            if(!bridge::pave_cell_record(in_cell,out_cell,mat_id,target_y,gravel_m,max_delta,comp_u16,mat_delta_m)){++skipped;continue;}
            if(!write_cell(g,at,out_cell)){++skipped;continue;}
            ++updated;
        }
        double cell_area=double(g.cell_m)*double(g.cell_m);
        update_material_tallies(site,mat_delta_m,cell_area);
        return {{"updated",updated},{"skipped",skipped},{"material_id",mat_id},{"added_m3",mat_delta_m[mat_id]*cell_area}};
    }
    if(op=="order"){
        auto item=command.at("item").get<std::string>();bool known=false;
        if(!bridge::valid_id(item))throw std::runtime_error("Invalid catalog item.");
        if(read<unsigned char>(site+0x11458,1)!=0)throw std::runtime_error("Another station order is already in progress.");
        for(const auto& row:catalog())if(row["id"]==item)known=true;
        std::string wearing=command.value("wearing",std::string());
        if(!wearing.empty()&&!bridge::valid_id(wearing))throw std::runtime_error("Invalid wearing attachment item.");
        std::int32_t machine_index=-1;
        if(command.contains("machine")&&!command["machine"].is_null()){
            auto mname=command.at("machine").get<std::string>();
            if(!bridge::valid_id(mname)||bridge::fixture(mname))throw std::runtime_error("Invalid target machine for order.");
            auto idx=find_machine(site,mname);
            check_assistant_ownership(site,machine_at(site,idx),command);
            machine_index=static_cast<std::int32_t>(idx);
        }
        bool at_station=command.value("at_station",false);
        bool with_tiltrotator=command.value("with_tiltrotator",false);
        bool with_thumb=command.value("with_thumb",true);
        bool with_tailgate=command.value("with_tailgate",true);
        bool is_new=command.value("is_new",false);
        if(!known||!order_item(site,item.c_str(),wearing.c_str(),at_station,with_tiltrotator,with_thumb,with_tailgate,machine_index,is_new))throw std::runtime_error("The game rejected the catalog request.");
        return {{"queued",true},{"item",item},{"machine_index",machine_index},{"order_in_progress",read<unsigned char>(site+0x11458)!=0},{"note","Check game log and snapshot state to confirm purchase or delivery."}};
    }
    if(op=="spawn"){
        auto item=command.at("item").get<std::string>();if(!bridge::valid_id(item))throw std::runtime_error("Invalid catalog item.");
        bool known=false;for(const auto& row:catalog())if(row["id"]==item&&(row["type"]==0x100||row["type"]==0x101||row["type"]==0x102))known=true;
        if(!known)throw std::runtime_error("Item is not a deliverable vehicle, attachment or trailer in the current catalog.");
        int index=spawn(site,item.c_str());if(index<0)throw std::runtime_error("The game refused the delivery; check its log and vehicle limit.");
        return {{"index",index},{"machine",machine_name(machine_at(site,static_cast<std::uint64_t>(index)))},{"item",item}};
    }
    auto name=command.at("machine").get<std::string>();if(!bridge::valid_id(name)||bridge::fixture(name))throw std::runtime_error("This target is invalid or a protected load-out fixture.");
    auto index=find_machine(site,name);auto machine=machine_at(site,index);auto cls=machine_class(site,index);
    bool walker=cls=="walker"||name.find("walker")!=std::string::npos;
    if(op=="connections"){
        Json out{{"machine",name},{"class",cls},{"related",connections(site,machine)},{"method","native_parent_pointer_and_hooklift_body"}};
        if(cls=="excavator")out["has_tiltrotator"]=read<unsigned char>(machine+0x15A9)!=0;
        return out;
    }
    if(op=="capture_controls"){
        if(drive.active)throw std::runtime_error("Stop the control lease before recording native input.");
        capture_machine=name;capture_records.clear();capture_until=GetTickCount64()+static_cast<std::uint64_t>(bridge::number(command,"duration_ms",100,2000,1000));
        return {{"recording",name}};
    }
    if(op=="capabilities")return {{"machine",name},{"class",cls},{"drive_adapter",drive_adapter(site,index)},{"controls",work_profile(site,index)},{"machine_actions",available_actions(site,index,machine,cls,walker)}};
    if(op=="dozer_assists"){
        if(cls!="dozer")throw std::runtime_error("Dozer assist control is restricted to the stock dozer class.");
        unsigned char old=read<unsigned char>(machine+0x5FC,255);
        if(old>1)throw std::runtime_error("Dozer assist flag validation failed.");
        unsigned char enabled=command.at("auto_tilt").get<bool>()?1:0;
        if(!store_flag(machine+0x5FC,enabled))throw std::runtime_error("Cannot update dozer assist.");
        return {{"machine",name},{"previous_auto_tilt",old!=0},{"auto_tilt",enabled!=0}};
    }
    if(op=="machine_action"){
        if(walker)throw std::runtime_error("Machine actions cannot target a walker.");
        check_assistant_ownership(site,machine,command);
        auto action=command.at("action").get<std::string>();
        if(action=="warning_light"){
            if(!has_warning_light(machine))throw std::runtime_error("Machine has no warning light.");
            unsigned char old=read<unsigned char>(machine+0x5E8,255);
            if(old>1)throw std::runtime_error("Warning light state validation failed.");
            unsigned char enabled=command.at("enabled").get<bool>()?1:0;
            if(!store_flag(machine+0x5E8,enabled))throw std::runtime_error("Cannot update warning light.");
            return {{"machine",name},{"action",action},{"previous",old!=0},{"enabled",enabled!=0}};
        }
        if(action=="tilt_lock"){
            if(!has_tilt_lock(machine))throw std::runtime_error("Machine does not support tilt lock.");
            unsigned char old=read<unsigned char>(machine+0x5FC,255);
            if(old>1)throw std::runtime_error("Tilt lock state validation failed.");
            unsigned char enabled=command.at("enabled").get<bool>()?1:0;
            if(!store_flag(machine+0x5FC,enabled))throw std::runtime_error("Cannot update tilt lock.");
            return {{"machine",name},{"action",action},{"previous",old!=0},{"enabled",enabled!=0}};
        }
        if(action=="hold_grade"){
            if(!has_grade_hold(machine))throw std::runtime_error("Machine does not support grade hold.");
            unsigned char old=read<unsigned char>(machine+0x5EC,255);
            if(old>1)throw std::runtime_error("Grade hold state validation failed.");
            bool enabled=command.at("enabled").get<bool>();
            int code=0;
            if(!enabled){
                if(!store_flag(machine+0x5EC,0)||!store_u16(machine+0x5F5,0))throw std::runtime_error("Cannot release grade hold.");
            } else if(old==0){
                code=engage_grade_hold(site,machine);
                if(code<0)throw std::runtime_error("Grade hold engagement failed.");
            }
            bool now_on=read<unsigned char>(machine+0x5EC,0)!=0;
            return {{"machine",name},{"action",action},{"previous",old!=0},{"enabled",now_on},{"status_code",code}};
        }
        if(action=="tailgate_lock"){
            std::uintptr_t target=cls=="hooklift"?read<std::uintptr_t>(machine+0x1220):machine;
            if(!target||read<unsigned char>(target+0x1420,0)!=1)throw std::runtime_error("Machine has no lockable tailgate.");
            unsigned char old=read<unsigned char>(target+0x166C,255);
            if(old>1)throw std::runtime_error("Tailgate lock state validation failed.");
            unsigned char enabled=command.at("enabled").get<bool>()?1:0;
            if(!store_flag(target+0x166C,enabled))throw std::runtime_error("Cannot update tailgate lock.");
            return {{"machine",name},{"target",machine_name(target)},{"action",action},{"previous",old!=0},{"enabled",enabled!=0}};
        }
        if(action=="lift_axle"){
            if(cls!="hooklift")throw std::runtime_error("Lift axle is only supported on hooklift.");
            unsigned char old=read<unsigned char>(machine+0x1212,255);
            if(old>1)throw std::runtime_error("Lift axle state validation failed.");
            unsigned char enabled=command.at("enabled").get<bool>()?1:0;
            if(!store_flag(machine+0x1212,enabled))throw std::runtime_error("Cannot update lift axle.");
            return {{"machine",name},{"action",action},{"previous",old!=0},{"enabled",enabled!=0}};
        }
        if(action=="horn"){
            auto count=read<std::uint64_t>(site+0x15DA0);auto base=read<std::uintptr_t>(site+0x15D98);
            if(!base||index>=count||count>4096)throw std::runtime_error("Horn table unavailable.");
            if(!store_i32(site+0x1EE34,15)||!increment_u32(base+index*4))throw std::runtime_error("Cannot trigger horn.");
            return {{"machine",name},{"action",action},{"triggered",true},{"horn_count",read<std::uint32_t>(base+index*4)}};
        }
        if(action=="rear_hydraulics"){
            if(!has_outlets(machine))throw std::runtime_error("Machine does not support rear hydraulic outlets.");
            if(!run_outlets(site,machine))throw std::runtime_error("Machine has no active hitch for rear hydraulic outlets.");
            return {{"machine",name},{"action",action},{"triggered",true}};
        }
        if(action=="detach_tiltrotator"){
            if(cls!="excavator")throw std::runtime_error("Detach tiltrotator is restricted to stock excavators.");
            if(read<unsigned char>(machine+0x15A9,0)==0)throw std::runtime_error("Excavator has no tiltrotator fitted.");
            const char* refusal=nullptr;
            if(!call_detach_tiltrotator(site,index,&refusal))throw std::runtime_error("Detach tiltrotator call failed.");
            bool still_fitted=read<unsigned char>(machine+0x15A9,0)!=0;
            return {{"machine",name},{"action",action},{"detached",!still_fitted},{"refusal",refusal?std::string(refusal):std::string()}};
        }
        throw std::runtime_error("Unsupported machine action: "+action);
    }
    if(op=="move"){
        if(drive.active)throw std::runtime_error("Stop the current drive lease before moving equipment.");
        double x=bridge::number(command,"x",-1e5,1e5),z=bridge::number(command,"z",-1e5,1e5),yaw=bridge::number(command,"yaw_degrees",-360,360);
        check_point(site,x,z);if(!place(site,index,float(x),float(z),float(yaw)))throw std::runtime_error("The game refused the placement.");
        return {{"machine",name},{"x",x},{"z",z},{"yaw_degrees",yaw}};
    }
    if(op=="remove"){
        if(drive.active)throw std::runtime_error("Stop the current drive lease before removing equipment.");
        if(walker)throw std::runtime_error("Cannot remove a walker.");
        if(!command.value("allow_unoccupied",false)||!command.value("unoccupied_only",false))throw std::runtime_error("Removing equipment requires allow_unoccupied=true and unoccupied_only=true.");
        check_assistant_ownership(site,machine,command);
        if(!remove_machine_slot(site,index))throw std::runtime_error("The game refused machine removal.");
        latched_states.erase(name);
        player_yielded_machines.erase(name);
        std::uint64_t remaining_idx=0;
        bool gone=!try_find_machine(site,name,remaining_idx);
        return {{"machine",name},{"removed",gone}};
    }
    if(op=="drive"||op=="operate"){
        if(!hook_ok)throw std::runtime_error("The control hook is unavailable.");
        auto adapter=drive_adapter(site,index);
        if(op=="drive"&&adapter.empty())throw std::runtime_error("The target has no recognized powered drive; stationary fixtures and unpowered attachments cannot drive independently.");
        auto next=bridge::parse_drive(command,GetTickCount64());
        auto profile=work_profile(site,index);
        if(adapter=="format2_powered"){
            auto definition=work_schema.at("profiles").at(cls).at("drive");
            const char* keys[]{"throttle","steer","brake"};
            for(int k=0;k<3;++k){auto offset=definition.at(keys[k]).get<std::size_t>();if(offset<0x50||offset>=0xd0||offset%4)throw std::runtime_error("Invalid mod drive mapping.");next.mod_drive_offsets[k]=offset;}
        }
        auto next_work=op=="operate"?bridge::parse_work(command.at("controls"),profile):std::vector<bridge::WorkField>{};
        auto next_channels=bridge::extract_active_input_channels(profile);
        bool owned=player_owns_target(site,machine);
        if(!owned)player_yielded_machines.erase(name);
        bool yielded=player_yielded_machines.count(name)>0;
        if(!bridge::drive_target_allowed(next,owned,yielded)){
            if(next.yield_on_player_input&&yielded)throw std::runtime_error("Player took manual control of this vehicle; exit the vehicle before assistant can resume.");
            throw std::runtime_error(next.unoccupied_only?"Assistant mode cannot drive the player's current vehicle.":"Select the controlled vehicle or explicitly allow unoccupied driving.");
        }
        if(drive.active&&drive.machine!=name)throw std::runtime_error("Stop the previous vehicle before switching targets.");
        if(!drive.active||drive.machine!=name){drive_previous_time=0;drive_speed=0;clear_saved_player_record();}
        if(drive.active&&!work_fields.empty())store_work(site,index,true);
        if(op=="operate"){
            auto& slot=latched_states[name];
            bridge::update_latched_states(slot,next_work);
            if(slot.empty())latched_states.erase(name);
        }
        work_fields=std::move(next_work);drive_work_channels=std::move(next_channels);work_pulse_sent=false;
        drive=next;return {{"machine",name},{"lease_ms",drive.until-GetTickCount64()},{"max_speed_mps",drive.max_speed},{"mode",drive.yield_on_player_input?"assistant_ride_along":(drive.unoccupied_only?"assistant":"selected_vehicle")}};
    }
    throw std::runtime_error("Operation not implemented.");
}
bool store_controls(std::uintptr_t site,std::uint64_t index,float gas,float steering,float brake,int adapter) {
    __try {
        auto count=*reinterpret_cast<std::uint64_t*>(site+0x15960);auto base=*reinterpret_cast<std::uintptr_t*>(site+0x15958);
        if(!base||index>=count||count>4096)return false;
        auto record=reinterpret_cast<unsigned char*>(base+index*bridge::input_size);
        if(adapter==1)bridge::write_track_record(record,gas,steering,brake);
        else if(adapter==2)bridge::write_mod_record(record,gas,steering,brake,drive.mod_drive_offsets);
        else bridge::write_drive_record(record,gas,steering,brake);
        auto engines=*reinterpret_cast<std::uintptr_t*>(site+0x15E60);auto engine_count=*reinterpret_cast<std::uint64_t*>(site+0x15E68);
        if(engines&&index<engine_count&&engine_count<=4096)*reinterpret_cast<unsigned char*>(engines+index)=1;
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void apply_controls(std::uintptr_t site) {
    last_tick_time=GetTickCount64();
    int player=0;
    if(site!=last_site||ml->Session(&player)){drive={};work_fields.clear();drive_work_channels.clear();latched_states.clear();player_yielded_machines.clear();clear_saved_player_record();return;}
    // Clear player manual-takeover latch as soon as the player leaves that vehicle.
    for(auto it=player_yielded_machines.begin();it!=player_yielded_machines.end();){
        std::uint64_t idx=0;
        if(!try_find_machine(site,*it,idx)||!player_owns_target(site,machine_at(site,idx)))it=player_yielded_machines.erase(it);
        else ++it;
    }
    // Check active lease ownership and ride-along manual-input yield BEFORE writing any
    // latched states or drive controls so the player's own input takes effect immediately.
    if(drive.active){
        try {
            auto index=find_machine(site,drive.machine);auto machine=machine_at(site,index);
            bool owned=player_owns_target(site,machine);
            if(!owned){
                clear_saved_player_record();
            } else if(drive.yield_on_player_input){
                std::array<unsigned char,bridge::input_size> rec{};
                auto adapter=drive_adapter(site,index);
                if(read_input_record(site,index,rec)){
                    if(!have_baseline_player_record||baseline_player_machine!=drive.machine){
                        baseline_player_record=rec;
                        baseline_player_machine=drive.machine;
                        have_baseline_player_record=true;
                    }
                    if(bridge::player_input_active(rec.data(),adapter_code(adapter),drive.mod_drive_offsets,drive_work_channels,baseline_player_record.data())){
                        player_yielded_machines.insert(drive.machine);
                    }
                }
            }
            bool yielded=player_yielded_machines.count(drive.machine)>0;
            if(!bridge::drive_target_allowed(drive,owned,yielded)){
                last_error=(drive.yield_on_player_input&&yielded)?"Drive lease released because player took manual control.":"Drive lease released because vehicle ownership changed.";
                latched_states.erase(drive.machine);
                work_fields.clear();drive_work_channels.clear();clear_saved_player_record();
                drive={};
            }
        }catch(const std::exception& error){last_error=error.what();work_fields.clear();drive_work_channels.clear();clear_saved_player_record();drive={};ml->Log(mod,"%s",last_error.c_str());}
    } else {
        clear_saved_player_record();
    }
    // Reapply explicitly latched input-channel states (float, range, format-2 toggles)
    // because the game's input gatherer zeroes unoccupied records every tick.
    // Release immediately if the player takes over (unless passively riding along).
    for(auto it=latched_states.begin();it!=latched_states.end();){
        std::uint64_t idx=0;
        if(!try_find_machine(site,it->first,idx)){it=latched_states.erase(it);continue;}
        auto target=machine_at(site,idx);
        bool ride_along_active=drive.active&&drive.yield_on_player_input&&drive.machine==it->first;
        if(!target||(player_owns_target(site,target)&&!ride_along_active)){it=latched_states.erase(it);continue;}
        if(!store_latched(site,idx,it->second)){it=latched_states.erase(it);continue;}
        ++it;
    }
    if(!drive.active)return;
    try {
        auto index=find_machine(site,drive.machine);auto machine=machine_at(site,index);
        double p[3]{};if(!position(machine,p))throw std::runtime_error("Vehicle position unavailable; releasing control.");
        auto now=GetTickCount64();
        if(drive_previous_time&&now>drive_previous_time&&now-drive_previous_time<1000)drive_speed=std::hypot(p[0]-drive_previous[0],p[2]-drive_previous[2])/((now-drive_previous_time)/1000.0);
        std::memcpy(drive_previous,p,sizeof p);drive_previous_time=now;
        float gas=0,steering=0,brake=0;
        if(!bridge::drive_controls(drive,now,drive_speed,gas,steering,brake)){work_fields.clear();drive_work_channels.clear();clear_saved_player_record();drive={};return;}
        auto adapter=drive_adapter(site,index);
        if(adapter.empty()&&work_fields.empty())throw std::runtime_error("Drive capability disappeared; releasing control.");
        if(!store_work(site,index,now>=drive.until))throw std::runtime_error("Work input validation failed; releasing control.");
        work_pulse_sent=true;
        if(!adapter.empty()&&!store_controls(site,index,gas,steering,brake,adapter_code(adapter)))throw std::runtime_error("Input record validation failed; releasing control.");
    }catch(const std::exception& error){last_error=error.what();work_fields.clear();drive_work_channels.clear();clear_saved_player_record();drive={};ml->Log(mod,"%s",last_error.c_str());}
}
void control_step(std::uintptr_t site){
    original_step(site);
    if(GetTickCount64()<capture_until&&capture_records.size()<120){
        try{auto index=find_machine(site,capture_machine);auto count=read<std::uint64_t>(site+0x15960);auto base=read<std::uintptr_t>(site+0x15958);std::array<unsigned char,bridge::input_size> row{};if(base&&index<count&&copy_in(base+index*bridge::input_size,row.data(),row.size()))capture_records.push_back(row);}catch(...){capture_until=0;}
    }
    apply_controls(site);
}
void on_tick(std::uintptr_t){last_tick_time=GetTickCount64();}
void on_frame(std::uintptr_t site) {
    try {
        if(!initialized){
            std::vector<wchar_t> path(32768);GetModuleFileNameW(nullptr,path.data(),static_cast<DWORD>(path.size()));
            game_dir=fs::path(path.data()).parent_path();io_dir=game_dir/L"mods/agent_bridge/io";fs::create_directories(io_dir);
            session=std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64());initialized=true;
        }
        auto now=GetTickCount64();
        if(now-last_poll>=50){
            last_poll=now;auto text=read_text(io_dir/L"request.json",512*1024);
            if(!text.empty()){
                auto command=Json::parse(text);auto id=command.value("id","");
                if(id!=last_id){
                    last_id=id;Json response{{"id",id},{"session",session},{"processed_unix_ms",epoch_ms()}};
                    try{bridge::validate(command,session,epoch_ms());response["result"]=execute(site,command);response["ok"]=true;}
                    catch(const std::exception& error){response["ok"]=false;response["error"]=error.what();last_error=error.what();}
                    atomic_json(io_dir/L"response.json",response);
                }
            }
        }
        if(now-last_snapshot>=250){last_snapshot=now;atomic_json(io_dir/L"state.json",snapshot(site));}
    }catch(const std::exception& error){last_error=error.what();ml->Log(mod,"Bridge I/O: %s",last_error.c_str());}
}
}

BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason!=DLL_PROCESS_ATTACH)return TRUE;
    ml=MLBind();if(!ml||ml->version<5||!ml->game_id||std::strcmp(ml->game_id,layout::game_id)||!ml->engine)return TRUE;
    layout_ok=guard(layout::control_step,layout::control_step_head)&&guard(layout::ground_height,layout::ground_height_head)&&guard(layout::place_machine,layout::place_machine_head)&&guard(layout::rotation,layout::rotation_head)&&guard(layout::catalog,layout::catalog_head)&&guard(layout::spawn_beside,layout::spawn_beside_head)&&guard(layout::shop_order,layout::shop_order_head)&&guard(layout::hold_grade_engage,layout::hold_grade_engage_head)&&guard(layout::hitch_lookup,layout::hitch_lookup_head)&&guard(layout::outlets_run,layout::outlets_run_head)&&guard(layout::detach_tiltrotator,layout::detach_tiltrotator_head)&&guard(layout::cell_at,layout::cell_at_head)&&guard(layout::put_cell,layout::put_cell_head)&&guard(layout::cell_height,layout::cell_height_head)&&guard(layout::top_cell_handle,layout::top_cell_handle_head)&&guard(layout::remove_machine,layout::remove_machine_head);
    if(!layout_ok){ml->Log(mod,"Exact-build function checks failed; bridge disabled.");return TRUE;}
    hook_ok=ml->HookCall(mod,0x11B3F90,layout::control_step,reinterpret_cast<void*>(&control_step),reinterpret_cast<void**>(&original_step))!=0;
    ml->Subscribe(mod,ML_TICK,reinterpret_cast<void*>(&on_tick));
    int frames=ml->Subscribe(mod,ML_FRAME,reinterpret_cast<void*>(&on_frame));
    ml->Log(mod,"Agent Bridge %s on %s: telemetry %s, vehicle control %s; local files only, timed drive leases.",bridge::version,ml->game_id,frames?"ready":"unavailable",hook_ok?"ready":"unavailable");
    return TRUE;
}

#include "InventoryProbe.hpp"
#include "../core/Hunger.hpp"
#include <levibatone/sdk/Signatures.hpp>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <limits>
namespace levibatone::bot::v13 {
namespace {
// Layout from BedrockTools src/core/InventoryAccess.cpp and offsets/Inventory.hpp.
// Readable mappings and object shape checks reduce risk but do not prove ABI compatibility.
struct Range {uintptr_t lo,hi; bool read,exec,minecraft;};
struct Maps {
 std::vector<Range> ranges;
 Maps(){FILE* f=std::fopen("/proc/self/maps","r"); if(!f)return;
 char line[1024]; while(std::fgets(line,sizeof line,f)){
 unsigned long long a=0,b=0;char perms[5]={};
 if(std::sscanf(line,"%llx-%llx %4s",&a,&b,perms)==3)
 ranges.push_back({uintptr_t(a),uintptr_t(b),perms[0]=='r',perms[2]=='x',std::strstr(line,"libminecraftpe.so")!=nullptr});
 }std::fclose(f);}
 static uintptr_t strip(uintptr_t p){return p & UINT64_C(0x00ffffffffffffff);}
 bool readable(uintptr_t p,size_t n)const{p=strip(p);if(!p||!n)return false;for(auto& r:ranges)if(r.read&&p>=r.lo&&p<r.hi&&n<=r.hi-p)return true;return false;}
 bool code(uintptr_t p)const{p=strip(p);for(auto& r:ranges)if(r.exec&&r.minecraft&&p>=r.lo&&p<r.hi)return true;return false;}
 template<class T> bool get(uintptr_t p,T& val)const{if(!readable(p,sizeof(T)))return false;std::memcpy(&val,reinterpret_cast<const void*>(p),sizeof(T));return true;}
};
bool validName(const std::string& s){if(s.empty()||s.size()>128)return false;for(unsigned char c:s)if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'||c==':'||c=='.'||c=='/'||c=='-'))return false;return true;}
}
static bool decodeStack(const void* value,Slot& out,bool preview,std::string& diagnostic){
 out={};diagnostic.clear();
 auto fail=[&](const std::string& why){diagnostic=why;return false;};
 if(!value)return fail("null stack");
 Maps m;auto stack=reinterpret_cast<uintptr_t>(value);
 uint8_t count=0,valid=0;uintptr_t counter=0,item=0,vt=0,desc=0;
 if(!m.get(stack+0x22,count)||!m.get(stack+0x23,valid))return fail("flags unreadable");
 const auto flags="flag="+std::to_string(valid)+" count="+std::to_string(count);
 if(valid>1||(!preview&&(valid!=1||!count)))return fail(flags);
 if(!m.get(stack+8,counter)||!counter)return fail("empty counter; "+flags);
 if(!m.get(counter,item)||!item)return fail("empty item; "+flags);
 if(!m.get(item,vt)||!vt||!m.get(vt+5*sizeof(uintptr_t),desc)||!m.code(desc))return fail("item layout rejected; "+flags);
 auto address=memory::resolve(memory::SignatureId::V13ItemStackRawName);
 if(!m.code(address))return fail("raw-name signature unavailable");
 using NameFn=std::string(*)(void*);
 auto name=reinterpret_cast<NameFn>(address)(const_cast<void*>(value));
 if(!validName(name))return fail("invalid identifier");
 name=v12::normalize(name);
 if(name=="air")return fail("air preview");
 // Count 1 is a recipe-display sentinel. Actual stock still uses strict reads.
 out={name,preview?1:count};diagnostic=flags;return true;
}
bool readStack(const void* value,Slot& out){
 std::string diagnostic;return decodeStack(value,out,false,diagnostic);
}
StackState readStackState(const void* value,Slot& out){
 if(readStack(value,out))return StackState::Present;
 if(!value)return StackState::Unknown;
 const auto stack=reinterpret_cast<uintptr_t>(value);
 Maps maps;uint8_t count=0,valid=0;
 if(maps.get(stack+0x22,count)&&maps.get(stack+0x23,valid)&&count==0&&valid<=1)
    return StackState::Empty;
 return StackState::Unknown;
}
bool readRecipeStack(const void* value,Slot& out,std::string& diagnostic){
 return decodeStack(value,out,true,diagnostic);
}

bool snapshot(const void* player,Snapshot& out,std::string& error){
 out={}; Maps m; uintptr_t proxy=0,container=0,begin=0,end=0,cap=0;
 auto fail=[&](const char* why){out={};error=why;return false;};
 if(!player||!m.get(reinterpret_cast<uintptr_t>(player)+0x590,proxy)||!proxy)return fail("player inventory pointer unavailable");
 if(!m.get(proxy+0xb8,container)||!container)return fail("container pointer unavailable");
 if(!m.get(container+0x140,begin)||!m.get(container+0x148,end)||!m.get(container+0x150,cap))return fail("slot vector unreadable");
 if(!begin||end<begin||cap<end||begin%8||(end-begin)%0x98||(cap-begin)%0x98)return fail("invalid slot vector");
 auto size=(end-begin)/0x98;
 if(size!=36|| (cap-begin)/0x98>64 || !m.readable(begin,size*0x98))return fail("unexpected inventory layout (expected 36 slots)");
 auto address=memory::resolve(memory::SignatureId::V13ItemStackRawName);
 if(!m.code(address))return fail("raw name signature unavailable");
 using NameFn=std::string(*)(void*);auto nameFn=reinterpret_cast<NameFn>(address);
 out.size=36;
 // RC3 saves SelectedInventorySlot and SelectedContainerId from this inventory proxy.
 int selected = -1;
 signed char containerId = -1;
 if(core::supportedMinecraftBase() && m.get(proxy+0x10,selected) && m.get(proxy+0xb0,containerId)
    && (containerId==0 || containerId==122) && selected>=0 && selected<9)
     out.selectedSlot=selected;
 for(size_t i=0;i<size;++i){uintptr_t stack=begin+i*0x98;uint8_t valid=0,count=0;
 if(!m.get(stack+0x22,count)||!m.get(stack+0x23,valid)||valid>1)return fail("invalid stack flags");
 if(!valid||!count)continue;
 uintptr_t counter=0,item=0,vt=0,desc=0;
 if(!m.get(stack+8,counter)||!counter||!m.get(counter,item)||!item||!m.get(item,vt)||!vt||!m.get(vt+5*sizeof(uintptr_t),desc)||!m.code(desc))return fail("item pointer validation failed");
 auto name=nameFn(reinterpret_cast<void*>(stack));
 if(!validName(name))return fail("unexpected item identifier");
 name=v12::normalize(name); if(name=="air")return fail("nonempty air stack");
 out.slots[i]={name,count};out.stock[name]+=count;if(i<9)out.hotbar[i]=name;
 }
 error.clear();return true;
}
}

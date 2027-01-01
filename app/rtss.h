#pragma once
#include <Windows.h>
#include <cstring>

// Optional RTSS v2.16+ client. Only publish to an owned extended text slot.
// The server, its process monitoring and per-game configuration are external.
namespace Rtss {
struct Header {
    DWORD magic,version,appBytes,apps,count,slotBytes,slots,capacity;
    LONG serial,lock;
    DWORD capture[6],foreground,pid;
};
static_assert(sizeof(Header)==72);
struct Rate { unsigned fps=~0u,us=~0u; };
inline bool fits(size_t size,DWORD offset,DWORD stride,DWORD count,DWORD minSize){
    return offset>=sizeof(Header) && offset<=size && stride>=minSize && count &&
        count<=(size-offset)/stride;
}
inline bool publish(void* ptr,size_t size,const char* line,Rate& rate){
    if(!ptr || size<sizeof(Header))return false;
    auto base=static_cast<char*>(ptr);
    auto shared=static_cast<Header*>(ptr);
    if(shared->magic!=0x52545353 || shared->version<0x20010 || shared->version>=0x30000 ||
       InterlockedCompareExchange(&shared->lock,1,0)!=0)return false;
    Header h=*shared;
    bool ok=false;
    if(h.magic==0x52545353 && h.version>=0x20010 && h.version<0x30000 &&
       fits(size,h.slots,h.slotBytes,h.capacity,4608) && h.capacity<=256 &&
       fits(size,h.apps,h.appBytes,h.count,284) &&
       (h.slots+size_t(h.capacity)*h.slotBytes<=h.apps || h.apps+size_t(h.count)*h.appBytes<=h.slots)){
        if(h.foreground<h.count && h.pid){
            DWORD fields[71]{};
            memcpy(fields,base+h.apps+size_t(h.appBytes)*h.foreground,sizeof(fields));
            unsigned dt=fields[68]-fields[67];
            if(fields[0]==h.pid && fields[67] && dt && dt<=10000 && fields[69]<=50000 &&
               GetTickCount()-fields[68]<5000){
                rate.fps=unsigned(fields[69]*1000ull/dt);rate.us=fields[70];
            }
        }
        constexpr char name[]="UnifiedTuner.41";
        char* freeSlot=nullptr;
        char* mine=nullptr;
        for(DWORD i=1;i<h.capacity;i++){
            auto p=base+h.slots+size_t(i)*h.slotBytes;
            if(!memcmp(p+256,name,sizeof(name))){mine=p;break;}
            if(!freeSlot && !p[256])freeSlot=p;
        }
        if(!mine && line && freeSlot){mine=freeSlot;memcpy(mine+256,name,sizeof(name));}
        if(mine){
            mine[0]=0;
            if(h.version>=0x20014 && h.slotBytes>=299520)mine[266752]=0;
            if(line)strncpy_s(mine+512,4096,line,_TRUNCATE);
            else {mine[512]=0;mine[256]=0;}
            InterlockedIncrement(&shared->serial);ok=true;
        }else if(!line)ok=true;
    }
    InterlockedExchange(&shared->lock,0);
    return ok;
}
inline bool update(const char* line,Rate& rate){
    auto file=OpenFileMappingW(FILE_MAP_WRITE,FALSE,L"RTSSSharedMemoryV2");
    if(!file)return false;
    auto view=MapViewOfFile(file,FILE_MAP_WRITE,0,0,0);
    MEMORY_BASIC_INFORMATION info{};
    bool ok=view && VirtualQuery(view,&info,sizeof(info))==sizeof(info) &&
        info.State==MEM_COMMIT && publish(view,info.RegionSize,line,rate);
    if(view)UnmapViewOfFile(view);CloseHandle(file);
    return ok;
}
}

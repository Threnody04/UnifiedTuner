#define NOMINMAX
#include <Windows.h>
#include <atlbase.h>
#include <atlcomcli.h>
#include <wbemidl.h>
#include <sstream>
#include "user_power.h"

#pragma comment(lib,"wbemuuid.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"oleaut32.lib")

namespace UserPower {
namespace {
struct GpuUse { unsigned gpu, memory; };
struct PciInfo {
    char legacy[16];unsigned domain,bus,device,vendorDevice,subsystem;char location[32];
};
static_assert(sizeof(PciInfo)==68);
struct Nvml {
    HMODULE lib=nullptr;
    void* device=nullptr;
    bool started=false;
    std::wstring selected;
    static HMODULE load(){
        if(auto sys=LoadLibraryExW(L"nvml.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32))return sys;
        // Older NVSMI packages install under Program Files. Never search the application directory or PATH.
        wchar_t folder[MAX_PATH]{};DWORD bytes=sizeof(folder);
        if(RegGetValueW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion",L"ProgramFilesDir",
            RRF_RT_REG_SZ,nullptr,folder,&bytes)!=ERROR_SUCCESS || !folder[0])return nullptr;
        const auto path=std::wstring(folder)+L"\\NVIDIA Corporation\\NVSMI\\nvml.dll";
        return LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    }

    template<typename... A> int call(const char* name,A... args) const {
        if(!lib) return -1;
        using Fn=int(__cdecl*)(A...);
        Fn fn=nullptr;
        auto proc=GetProcAddress(lib,name);
        static_assert(sizeof(fn)==sizeof(proc));
        memcpy(&fn,&proc,sizeof(fn));
        return fn ? fn(args...) : -1;
    }
    unsigned read(const char* name) const {
        unsigned v=NA;
        return device && !call(name,device,&v) ? v : NA;
    }
    unsigned field(unsigned id) const {
        FieldValue f{};f.id=id;
        if(!device || call("nvmlDeviceGetFieldValues",device,1,&f))return NA;
        return f.wattsMw(id);
    }
    static bool unavailable(int rc){return rc==3 || rc==-1;}
    unsigned getLimit(const char* name,unsigned id,int& rc) const {
        unsigned v=NA;
        rc=device?call(name,device,&v):-1;
        return rc==0?v:unavailable(rc)?field(id):NA;
    }
    bool limits(unsigned& lo,unsigned& hi,int& rc) const {
        rc=device?call("nvmlDeviceGetPowerManagementLimitConstraints",device,&lo,&hi):-1;
        if(unavailable(rc)){lo=field(187);hi=field(188);}
        else if(rc)return false;
        return lo && lo<=hi && hi!=NA;
    }
    void stop() {
        if(started) call("nvmlShutdown");
        if(lib) FreeLibrary(lib);
        *this={};
    }
    bool connect(Reading& r) {
        if(!started) {
            if(!lib)lib=load();
            started=call("nvmlInit_v2")==0;
        }
        device=nullptr;
        unsigned count=0;
        if(!started || call("nvmlDeviceGetCount_v2",&count)!=0 || !count || count>128){
            r.nvStatus=L"NVML unavailable or no NVIDIA GPU";
            return false;
        }
        char driver[96]{};
        if(!call("nvmlSystemGetDriverVersion",driver,unsigned(sizeof(driver))) && !driver[95])
            r.driver.assign(driver,driver+strlen(driver));
        std::vector<void*> handles(count);
        for(unsigned index=0;index<count;index++){
            Adapter a;a.index=index;
            void* h=nullptr;
            if(!call("nvmlDeviceGetHandleByIndex_v2",index,&h) && h){
                char name[128]{},uuid[128]{};
                if(!call("nvmlDeviceGetName",h,name,unsigned(sizeof(name))) && name[0] && !name[127]){
                    a.name.assign(name,name+strlen(name));handles[index]=h;
                    if(!call("nvmlDeviceGetUUID",h,uuid,unsigned(sizeof(uuid))) && uuid[0] && !uuid[127])
                        a.uuid.assign(uuid,uuid+strlen(uuid));
                }
            }
            r.adapters.push_back(a);
        }
        const unsigned pick=resolveAdapter(r.adapters,selected);
        if(pick==NA || !handles[pick]){
            r.nvStatus=selected.empty()?L"Choose an NVIDIA GPU":L"Selected GPU unavailable. Select again.";
            return false;
        }
        r.adapter=pick;
        const auto& current=r.adapters[pick];
        device=handles[pick];r.gpu=current.name;
        if(!current.uuid.empty() && !r.driver.empty()){
            selected=current.uuid;
            r.identity=r.driver+L"/"+current.uuid;
        }
        PciInfo pci{};
        if(call("nvmlDeviceGetPciInfo_v3",device,&pci)==0){
            r.pciDevice=pci.vendorDevice;r.pciSubsystem=pci.subsystem;
        }
        char bios[128]{};
        if(!call("nvmlDeviceGetVbiosVersion",device,bios,unsigned(sizeof(bios))) && bios[0] && !bios[127])
            r.vbios.assign(bios,bios+strlen(bios));
        unsigned low=0,high=0;
        int rc=0,def=0,query=0;
        if(limits(low,high,rc)) { r.minMw=low; r.maxMw=high; }
        r.defaultMw=getLimit("nvmlDeviceGetPowerManagementDefaultLimit",189,def);
        r.setter=GetProcAddress(lib,"nvmlDeviceSetPowerManagementLimit")!=nullptr;
        // 192 reports the client request. 190 is the enforced limit and cannot be restored as a request.
        r.request=getLimit("nvmlDeviceGetPowerManagementLimit",192,query);
        r.nvStatus=L"NVML  range rc="+std::to_wstring(rc)+L"   default rc="+std::to_wstring(def)+L"   request rc="+std::to_wstring(query);
        if(rc && r.maxMw!=NA)r.nvStatus+=L"  [187/188]";
        if(def && r.defaultMw!=NA)r.nvStatus+=L"  [189]";
        if(query && r.request!=NA)r.nvStatus+=L"  [192]";
        return true;
    }
};
Nvml nv;

static Host readHost(){
    auto field=[](const wchar_t* name)->std::wstring{
        wchar_t buf[256]{};DWORD bytes=sizeof(buf);
        if(RegGetValueW(HKEY_LOCAL_MACHINE,L"HARDWARE\\DESCRIPTION\\System\\BIOS",
            name,RRF_RT_REG_SZ,nullptr,buf,&bytes)!=ERROR_SUCCESS)return {};
        std::wstring value=buf;
        auto start=value.find_first_not_of(L" \t\r\n");
        if(start==std::wstring::npos)return {};
        return value.substr(start,value.find_last_not_of(L" \t\r\n")-start+1);
    };
    return {field(L"SystemManufacturer"),field(L"BaseBoardProduct"),field(L"BIOSVersion")};
}
bool hpBoard(){return readHost().omen();}

HRESULT putBytes(IWbemClassObject* obj,const wchar_t* key,const BYTE (&data)[4]) {
    CComVariant v;
    v.parray=SafeArrayCreateVector(VT_UI1,0,4);
    if(!v.parray) return E_OUTOFMEMORY;
    v.vt=VT_UI1|VT_ARRAY;
    for(LONG i=0;i<4;++i) {
        BYTE value=data[i];
        HRESULT hr=SafeArrayPutElement(v.parray,&i,&value);
        if(FAILED(hr)) return hr;
    }
    return obj->Put(key,0,&v,0);
}
bool onAC();
HRESULT hpTransfer(bool set,HpProfile& profile,bool& attempted) {
    if(!hpBoard()) return E_INVALIDARG;
    CComPtr<IWbemLocator> locator;
    CComPtr<IWbemServices> svc;
    CComPtr<IEnumWbemClassObject> instances;
    CComPtr<IWbemClassObject> instance,klass,signature,args,inputType,input,out;
    CComVariant path,embedded,reply,code,data;
    CComBSTR method(set?L"hpqBIOSInt0":L"hpqBIOSInt4");
    CComBSTR className(L"hpqBIntM");
    ULONG returned=0;
#define HP_TRY(expr) do { HRESULT hr_=(expr); if(FAILED(hr_)) return hr_; } while(0)
    HP_TRY(locator.CoCreateInstance(CLSID_WbemLocator));
    HP_TRY(locator->ConnectServer(CComBSTR(L"ROOT\\WMI"),nullptr,nullptr,nullptr,
        WBEM_FLAG_CONNECT_USE_MAX_WAIT,nullptr,nullptr,&svc));
    HP_TRY(CoSetProxyBlanket(svc,RPC_C_AUTHN_WINNT,RPC_C_AUTHZ_NONE,nullptr,
        RPC_C_AUTHN_LEVEL_CALL,RPC_C_IMP_LEVEL_IMPERSONATE,nullptr,EOAC_NONE));
    HP_TRY(svc->CreateInstanceEnum(className,WBEM_FLAG_FORWARD_ONLY,nullptr,&instances));
    HP_TRY(instances->Next(2000,1,&instance,&returned));
    if(returned!=1 || !instance) return WBEM_E_NOT_FOUND;
    HP_TRY(instance->Get(L"__RELPATH",0,&path,nullptr,nullptr));
    if(path.vt!=VT_BSTR || !path.bstrVal) return E_UNEXPECTED;
    HP_TRY(svc->GetObject(className,0,nullptr,&klass,nullptr));
    HP_TRY(klass->GetMethod(method,0,&signature,nullptr));
    if(!signature) return E_UNEXPECTED;
    HP_TRY(signature->SpawnInstance(0,&args));
    HP_TRY(svc->GetObject(CComBSTR(L"hpqBDataIn"),0,nullptr,&inputType,nullptr));
    HP_TRY(inputType->SpawnInstance(0,&input));
    CComVariant cmd(0x20008L),op(set?0x22L:0x21L),size(4L);
    HP_TRY(input->Put(L"Command",0,&cmd,0));
    HP_TRY(input->Put(L"CommandType",0,&op,0));
    HP_TRY(input->Put(L"Size",0,&size,0));
    const BYTE sign[4]={'S','E','C','U'};
    HP_TRY(putBytes(input,L"Sign",sign));
    HP_TRY(putBytes(input,L"hpqBData",profile.bytes));
    embedded=static_cast<IUnknown*>(input.p);
    HP_TRY(args->Put(L"InData",0,&embedded,0));
    if(set) {
        if(!onAC()) return E_ABORT;
        attempted=true;
    }
    HP_TRY(svc->ExecMethod(path.bstrVal,method,0,nullptr,args,&out,nullptr));
    if(!out) return E_UNEXPECTED;
    HP_TRY(out->Get(L"OutData",0,&reply,nullptr,nullptr));
    if(reply.vt!=VT_UNKNOWN || !reply.punkVal) return E_UNEXPECTED;
    CComQIPtr<IWbemClassObject> response(reply.punkVal);
    if(!response) return E_NOINTERFACE;
    HP_TRY(response->Get(L"rwReturnCode",0,&code,nullptr,nullptr));
    if(code.vt!=VT_I4 && code.vt!=VT_UI4 && code.vt!=VT_I2 && code.vt!=VT_UI1) return E_UNEXPECTED;
    HP_TRY(code.ChangeType(VT_I4));
    if(code.lVal) return E_ACCESSDENIED;
    if(set) return S_OK;
    HP_TRY(response->Get(L"Data",0,&data,nullptr,nullptr));
    if(data.vt!=(VT_ARRAY|VT_UI1) || !data.parray || SafeArrayGetDim(data.parray)!=1) return E_UNEXPECTED;
    LONG low=0,high=0;
    HP_TRY(SafeArrayGetLBound(data.parray,1,&low));
    HP_TRY(SafeArrayGetUBound(data.parray,1,&high));
    if(low!=0 || high!=3) return E_UNEXPECTED;
    for(LONG i=0;i<4;++i)
        HP_TRY(SafeArrayGetElement(data.parray,&i,&profile.bytes[i]));
    return S_OK;
#undef HP_TRY
}
HRESULT hp(HpProfile& profile,bool& attempted,unsigned expected=NA,unsigned desired=NA) {
    HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    if(FAILED(hr)) return hr;
    try {
        hr=hpTransfer(false,profile,attempted);
        if(SUCCEEDED(hr) && desired!=NA) {
            if(!PrepareHpChange(profile,expected,desired,onAC())) hr=E_ABORT;
            else hr=hpTransfer(true,profile,attempted);
        }
    } catch(...) { hr=E_OUTOFMEMORY; }
    CoUninitialize();
    return hr;
}
bool onAC() {
    SYSTEM_POWER_STATUS s{};
    return GetSystemPowerStatus(&s) && s.ACLineStatus==1;
}
}

std::wstring ProcessorName(){
    wchar_t buf[192]{}; DWORD n=sizeof(buf);
    if(RegGetValueW(HKEY_LOCAL_MACHINE,L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
       L"ProcessorNameString",RRF_RT_REG_SZ,nullptr,buf,&n)!=ERROR_SUCCESS)return {};
    return buf;
}
bool CpuModelSupported(){
    const auto host=readHost();
    return host.omen() && !_wcsicmp(host.bios.c_str(),L"F.06") &&
           ProcessorName()==L"Intel(R) Core(TM) Ultra 9 290HX Plus";
}
bool sameLimits(const Reading& r) {
    unsigned lo=0,hi=0;
    return nv.device && !nv.call("nvmlDeviceGetPowerManagementLimitConstraints",nv.device,&lo,&hi) &&
        lo==r.minMw && hi==r.maxMw;
}
void Sample(Reading& r) {
    r.ac=onAC();
    r.draw=nv.read("nvmlDeviceGetPowerUsage");
    r.enforced=nv.read("nvmlDeviceGetEnforcedPowerLimit");
    GpuUse use{};
    unsigned temp=0;
    r.utilization=nv.device && !nv.call("nvmlDeviceGetUtilizationRates",nv.device,&use)?use.gpu:NA;
    r.temperature=nv.device && !nv.call("nvmlDeviceGetTemperature",nv.device,0u,&temp)?temp:NA;
    int events=nv.device?nv.call("nvmlDeviceGetCurrentClocksEventReasons",nv.device,&r.reasons):-1;
    if(nv.device && Nvml::unavailable(events) && !r.omenGpu())
        events=nv.call("nvmlDeviceGetCurrentClocksThrottleReasons",nv.device,&r.reasons);
    r.events=events==0;
    if(nv.device && !r.omenGpu() && r.enforced==NA)r.enforced=nv.field(190);
}
void SampleClocks(Reading& r) {
    unsigned mhz=0;
    auto clock=[&](unsigned domain){
        return nv.device && !nv.call("nvmlDeviceGetClockInfo",nv.device,domain,&mhz)?mhz:NA;
    };
    r.graphicsMHz=clock(0);
    r.memoryMHz=clock(2);
    r.fanPct=nv.read("nvmlDeviceGetFanSpeed");
    int rc=0;
    r.request=nv.getLimit("nvmlDeviceGetPowerManagementLimit",192,rc);
}
Reading Probe() {
    Reading r;
    r.host=readHost();
    if(nv.connect(r) && r.omenGpu() && !r.identity.empty()) {
        HpProfile profile{};
        bool attempted=false;
        HRESULT hr=hp(profile,attempted);
        std::wstringstream message;
        message<<L"HP 8E9A  WMI  0x"<<std::hex<<unsigned(hr);
        if(SUCCEEDED(hr)) {
            r.hp=profile.level();
            if(r.hp==NA) message<<L"  Read only, CTGP="<<std::dec<<unsigned(profile.bytes[0])
                                <<L" DTGP="<<unsigned(profile.bytes[1]);
        }
        r.hpStatus=message.str();
    }
    Sample(r);
    return r;
}
bool ChooseAdapter(const Reading& displayed,unsigned index){
    if(index>=displayed.adapters.size())return false;
    const auto& id=displayed.adapters[index].uuid;
    if(id.empty() || resolveAdapter(displayed.adapters,id)!=index)return false;
    nv.selected=id;nv.device=nullptr;
    return true;
}
void Shutdown() { nv.stop(); }

bool Change(Session& session,const Reading& displayed,Target t,std::wstring& message,bool restoring) {
    return RunChange(session,displayed,t,message,Probe,[](Target target,Target before) {
        if(target.path==Path::HP) {
            bool attempted=false;
            HpProfile profile{};
            HRESULT hr=hp(profile,attempted,before.value,target.value);
            return WriteOutcome{attempted,int(hr)};
        }
        if(!onAC()) return WriteOutcome{false,int(E_ABORT)};
        return WriteOutcome{true,nv.call("nvmlDeviceSetPowerManagementLimit",nv.device,target.value)};
    },[] { Sleep(150); },restoring);
}
}

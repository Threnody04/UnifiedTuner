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
struct Nvml {
    HMODULE lib=nullptr;
    void* device=nullptr;
    bool started=false;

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
    void stop() {
        if(started) call("nvmlShutdown");
        if(lib) FreeLibrary(lib);
        *this={};
    }
    bool connect(Reading& r) {
        if(!started) {
            if(!lib) lib=LoadLibraryExW(L"nvml.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
            started=call("nvmlInit_v2")==0;
        }
        device=nullptr;
        unsigned count=0;
        if(!started || call("nvmlDeviceGetCount_v2",&count)!=0 || count!=1 ||
            call("nvmlDeviceGetHandleByIndex_v2",0u,&device)!=0 || !device) {
            device=nullptr;
            r.nvStatus=L"NVML unavailable or NVIDIA device count != 1";
            return false;
        }
        char name[128]{}, driver[96]{};
        if(!call("nvmlSystemGetDriverVersion",driver,unsigned(sizeof(driver)))) r.driver.assign(driver,driver+strlen(driver));
        if(call("nvmlDeviceGetName",device,name,unsigned(sizeof(name))) || !name[0]) {
            device=nullptr;
            r.nvStatus=L"GPU identity unavailable";
            return false;
        }
        r.gpu.assign(name,name+strlen(name));
        char uuid[128]{};
        if(!call("nvmlDeviceGetUUID",device,uuid,unsigned(sizeof(uuid))) && uuid[0])
            r.identity=r.driver+L"/"+std::wstring(uuid,uuid+strlen(uuid));
        unsigned low=0,high=0;
        int rc=call("nvmlDeviceGetPowerManagementLimitConstraints",device,&low,&high);
        if(!rc) { r.minMw=low; r.maxMw=high; }
        r.defaultMw=read("nvmlDeviceGetPowerManagementDefaultLimit");
        r.setter=GetProcAddress(lib,"nvmlDeviceSetPowerManagementLimit")!=nullptr;
        unsigned request=NA;
        int query=call("nvmlDeviceGetPowerManagementLimit",device,&request);
        if(!query) r.request=request;
        r.nvStatus=L"NVML  range rc="+std::to_wstring(rc)+L"   request rc="+std::to_wstring(query);
        return true;
    }
};
Nvml nv;

bool hpBoard() {
    auto matches=[](const wchar_t* field,const wchar_t* expected) {
        wchar_t text[128]{};
        DWORD bytes=sizeof(text);
        return RegGetValueW(HKEY_LOCAL_MACHINE,L"HARDWARE\\DESCRIPTION\\System\\BIOS",
            field,RRF_RT_REG_SZ,nullptr,text,&bytes)==ERROR_SUCCESS && !_wcsicmp(text,expected);
    };
    return matches(L"SystemManufacturer",L"HP") && matches(L"BaseBoardProduct",L"8E9A");
}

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
    r.events=nv.device && !nv.call("nvmlDeviceGetCurrentClocksEventReasons",nv.device,&r.reasons);
}
void SampleClocks(Reading& r) {
    unsigned mhz=0;
    auto clock=[&](unsigned domain){
        return nv.device && !nv.call("nvmlDeviceGetClockInfo",nv.device,domain,&mhz)?mhz:NA;
    };
    r.graphicsMHz=clock(0);
    r.memoryMHz=clock(2);
    r.fanPct=nv.read("nvmlDeviceGetFanSpeed");
    r.request=nv.read("nvmlDeviceGetPowerManagementLimit");
}
Reading Probe() {
    Reading r;
    if(nv.connect(r) && hpBoard() && r.gpu.find(L"RTX 5090 Laptop")!=std::wstring::npos) {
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
void Shutdown() { nv.stop(); }

bool Change(Session& session,const Reading& displayed,Target t,std::wstring& message) {
    return RunChange(session,displayed,t,message,Probe,[](Target target,Target before) {
        if(target.path==Path::HP) {
            bool attempted=false;
            HpProfile profile{};
            HRESULT hr=hp(profile,attempted,before.value,target.value);
            return WriteOutcome{attempted,int(hr)};
        }
        if(!onAC()) return WriteOutcome{false,int(E_ABORT)};
        return WriteOutcome{true,nv.call("nvmlDeviceSetPowerManagementLimit",nv.device,target.value)};
    },[] { Sleep(150); });
}
}

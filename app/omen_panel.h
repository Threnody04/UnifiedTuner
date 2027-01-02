#pragma once
#include <atlbase.h>
#include <UIAutomation.h>
#include <appmodel.h>
#include <thread>
#include <array>
#include <cmath>
#include "user_power.h"
#pragma comment(lib,"oleaut32.lib")
#pragma comment(lib,"ole32.lib")

// Only use the public Windows accessibility patterns of the pinned HP package.
// A verified UI submission does not imply the firmware adopted these values.
namespace OmenPanel {
using UserPower::CpuLimits;
enum class Status { Missing, Mode, Layout, Pending, Ready, Conflict, Partial, Submitted, Unconfirmed };
struct Snapshot {
    Status status=Status::Missing;
    CpuLimits cpu;
    DWORD pid=0;
    std::array<double,5> aux{};
    bool sdk=false;
    bool clean()const{return status==Status::Ready && cpu.valid(sdk);}
    bool same(const Snapshot& v)const{return sdk==v.sdk && pid==v.pid && aux==v.aux && cpu==v.cpu;}
};
inline bool trusted(HWND wnd,DWORD& pid){
    if(!IsWindow(wnd) || !GetWindowThreadProcessId(wnd,&pid))return false;
    HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!p)return false;
    wchar_t pkg[PACKAGE_FULL_NAME_MAX_LENGTH+1]{},path[1024]{};
    UINT32 n=_countof(pkg);DWORD len=_countof(path);
    bool ok=GetPackageFullName(p,&n,pkg)==ERROR_SUCCESS &&
        !_wcsicmp(pkg,L"AD2F1837.OMENCommandCenter_1101.2612.3.0_x64__v10z8vjag6ke6") &&
        QueryFullProcessImageNameW(p,0,path,&len);
    CloseHandle(p);
    const wchar_t* file=wcsrchr(path,L'\\');
    return ok && file && !_wcsicmp(file,L"\\HP.Omen.OmenCommandCenter.exe");
}
struct Lookup {HWND hwnd=nullptr;int count=0;};
inline BOOL CALLBACK findWindow(HWND h,LPARAM p){
    DWORD owner=0;
    // GetWindowText sends WM_GETTEXT to windows in this process. Our UI thread
    // is waiting for the MTA worker, so never query our own window.
    if(!IsWindowVisible(h) || !GetWindowThreadProcessId(h,&owner) || owner==GetCurrentProcessId())return TRUE;
    wchar_t title[64]{};
    if(GetWindowTextW(h,title,64) && !wcscmp(title,L"OMEN Gaming Hub")){
        DWORD pid=0;
        if(trusted(h,pid)){auto& a=*reinterpret_cast<Lookup*>(p);a.hwnd=h;++a.count;}
    }
    return TRUE;
}
template<typename T> bool pattern(IUIAutomationElement* e,PATTERNID id,CComPtr<T>& out){
    return e && SUCCEEDED(e->GetCurrentPatternAs(id,__uuidof(T),reinterpret_cast<void**>(&out))) && out;
}
struct Panel {
    HWND hwnd=nullptr;
    CComPtr<IUIAutomation> api;
    CComPtr<IUIAutomationElement> button;
    CComPtr<IUIAutomationSelectionItemPattern> mode;
    CComPtr<IUIAutomationRangeValuePattern> sliders[9];
    CComPtr<IUIAutomationInvokePattern> apply;
    DWORD pid=0;
    bool read(Snapshot& s){
        BOOL selected=FALSE,dirty=FALSE;
        DWORD process=0;
        if(!trusted(hwnd,process) || process!=pid || FAILED(mode->get_CurrentIsSelected(&selected)) || !selected ||
           FAILED(button->get_CurrentIsEnabled(&dirty)))return false;
        s.pid=pid;
        for(int j=0;j<9;++j){
            auto& r=sliders[j];double n=0;
            if(!r || FAILED(r->get_CurrentValue(&n)) || !std::isfinite(n))return false;
            if(j>=1 && j<=4){
                int i=j-1;
                BOOL ro=TRUE;double lo=0,hi=0;
                if(FAILED(r->get_CurrentIsReadOnly(&ro)) || ro ||
                   FAILED(r->get_CurrentMinimum(&lo)) || FAILED(r->get_CurrentMaximum(&hi)) ||
                   lo!=CpuLimits::low[i] || hi!=CpuLimits::high[i] || n<lo || n>hi || n!=std::floor(n))return false;
                s.cpu.at(i)=unsigned(n);
            }else s.aux[j?j-4:0]=n;
        }
        if(s.aux[0]!=1 || !s.cpu.valid())return false;
        s.status=dirty?Status::Pending:Status::Ready;
        return true;
    }
    Snapshot connect(){
        Snapshot s;
        Lookup hit;
        EnumWindows(findWindow,reinterpret_cast<LPARAM>(&hit));
        hwnd=hit.hwnd;
        if(hit.count!=1 || !trusted(hwnd,pid))return s;
        s.status=Status::Layout;
        CComPtr<IUIAutomationElement> root;
        CComPtr<IUIAutomationCondition> cond;
        CComPtr<IUIAutomationElementArray> controls;
        int count=0;
        if(FAILED(api.CoCreateInstance(__uuidof(CUIAutomation),nullptr,CLSCTX_INPROC_SERVER)) ||
           FAILED(api->ElementFromHandle(hwnd,&root)) || !root || FAILED(api->CreateTrueCondition(&cond)) ||
           FAILED(root->FindAll(TreeScope_Descendants,cond,&controls)) || !controls ||
           FAILED(controls->get_Length(&count)) || count<1 || count>1200)return s;
        const wchar_t* anchors[]={L"PerformancecontrolPowerLimit1TipButton",L"PerformancecontrolPowerLimit2TipButton",
            L"PerformancecontrolPowerLimit4TipButton",L"PerformancecontrolIccMaxTipButton"};
        int slider=0,anchor=0;
        for(int j=0;j<count;j++){
            CComPtr<IUIAutomationElement> e;
            CONTROLTYPEID kind{};
            if(FAILED(controls->GetElement(j,&e)) || !e || FAILED(e->get_CurrentControlType(&kind)))return s;
            if(kind==UIA_SliderControlTypeId){
                if(slider>=9 || !pattern(e,UIA_RangeValuePatternId,sliders[slider]))return s;
                if(slider>=1 && slider<=4){
                    BOOL enabled=FALSE;
                    if(anchor!=slider || FAILED(e->get_CurrentIsEnabled(&enabled)) || !enabled)return s;
                }
                ++slider;
            }else if(kind==UIA_ButtonControlTypeId || kind==UIA_RadioButtonControlTypeId){
                CComBSTR id;
                if(FAILED(e->get_CurrentAutomationId(&id)) || !id.m_str)continue;
                if(!wcscmp(id,L"PerformancecontrolPowerUnleashedButton")){
                    if(mode || !pattern(e,UIA_SelectionItemPatternId,mode))return s;
                    BOOL active=FALSE;
                    if(FAILED(mode->get_CurrentIsSelected(&active)) || !active){s.status=Status::Mode;return s;}
                }else if(!wcscmp(id,L"PerformancecontrolApplyPowerSettingsButton")){
                    if(button || !pattern(e,UIA_InvokePatternId,apply))return s;
                    button=e;
                }else if(anchor<4 && !wcscmp(id,anchors[anchor])){
                    if(slider!=anchor+1)return s;
                    ++anchor;
                }
            }
        }
        if(!mode || !apply || anchor!=4 || slider!=9 || !read(s))s.status=Status::Layout;
        return s;
    }
    bool set(int i,unsigned n){return SUCCEEDED(sliders[i+1]->SetValue(n));}
    bool invoke(){return SUCCEEDED(apply->Invoke());}
    bool power(){
        SYSTEM_POWER_STATUS line{};
        return UserPower::CpuModelSupported() && GetSystemPowerStatus(&line) && line.ACLineStatus==1;
    }
    void wait(){Sleep(50);}
};
// Lower PL1 first when reducing, raise PL4 first when increasing. Never replay
// an unchanged slider, reset the complete OEM page or accept another dialog.
template<class Adapter> Status submit(Adapter& a,const Snapshot& base,CpuLimits target){
    if(base.sdk || !base.clean() || !target.valid() || base.cpu==target || !a.power())return Status::Conflict;
    Snapshot s,expected=base;
    if(!a.read(s) || !s.clean() || !base.same(s))return Status::Conflict;
    bool touched=false;
    for(int k=0;k<7;k++){
        const int i=k<3?k:6-k;
        const unsigned n=target.at(i),v=expected.cpu.at(i);
        if(n==v || (k<3 && n>v))continue;
        if(!a.read(s) || !expected.same(s) || !a.power() || (!touched && !s.clean()))
            return touched?Status::Partial:Status::Conflict;
        auto next=expected.cpu;next.at(i)=n;
        if(!next.valid() || !a.set(i,n))return Status::Partial;
        touched=true;expected.cpu=next;
        if(!a.read(s) || !expected.same(s))return Status::Partial;
    }
    for(int k=0;k<12 && s.clean();k++){
        a.wait();if(!a.read(s) || !expected.same(s))return Status::Partial;
    }
    if(!touched || expected.cpu!=target || !a.power() || !a.read(s) || !expected.same(s) || s.status!=Status::Pending)
        return Status::Partial;
    // Invoke at most once, even if the provider drops the response.
    if(!a.invoke())return Status::Unconfirmed;
    for(int k=0;k<30;k++){
        a.wait();
        if(!a.read(s) || !expected.same(s))return Status::Unconfirmed;
        if(s.clean())return Status::Submitted;
    }
    return Status::Unconfirmed;
}
inline Snapshot run(const Snapshot* base=nullptr,CpuLimits target={}){
    Snapshot result;
    try{
        std::thread worker([&](){
            if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return;
            try{
                Panel panel;
                result=panel.connect();
                if(base && result.clean()){
                    if(!result.same(*base))result.status=Status::Conflict;
                    else result.status=submit(panel,*base,target);
                }
            }catch(...){result.status=base?Status::Unconfirmed:Status::Missing;}
            CoUninitialize();
        });
        worker.join();
    }catch(...){result.status=Status::Missing;}
    return result;
}
}

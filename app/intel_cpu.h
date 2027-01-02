#pragma once
#include <string>
#include "user_power.h"
namespace IntelCpu {
using UserPower::CpuLimits;
using std::wstring;
static bool decode(DWORD result,CpuLimits& now){
    if((result>>24)!=0x4b)return false;
    CpuLimits current{result&255u,(result>>8)&255u,0,199u+((result>>16)&255u)};
    if(!current.valid(true))return false;
    now=current;return true;
}
static wstring values(CpuLimits v){
    return std::to_wstring(v.sustained)+L" "+std::to_wstring(v.burst)+L" "+std::to_wstring(v.amps);
}
static wstring error(DWORD n){
    const bool zh=UiIsChinese();
    switch(n){
    case 11:return zh?L"需要管理员身份及已适配的 CPU / BIOS。":L"Check elevation and CPU / BIOS.";
    case 12:case 13:return zh?L"请检查 Intel XTU 10.0.1.248 客户端和服务。":L"Check Intel XTU 10.0.1.248 and its service.";
    case 14:return zh?L"XTU 正忙。请先保存草稿并关闭 XTU 主窗口。":L"Close XTU after saving your work.";
    case 15:return zh?L"SDK 初始化失败，请检查 XTU 服务及权限。":L"Check SDK, XTU service and permissions.";
    case 16:return zh?L"SDK 未开放该值，或读数超出本机范围。":L"Unsupported setting or value outside model limits.";
    case 17:case 18:return zh?L"值已变化或 XTU 提案不匹配。请重新读取。":L"Stale values or SDK proposal rejected. Refresh.";
    case 19:return zh?L"读回不符，可能已被覆盖。未重试。":L"Readback mismatch. No retry.";
    case 21:return zh?L"HP 未接受 PL4 请求。":L"HP rejected PL4.";
    case 22:return zh?L"请接通交流电源。":L"Connect AC power.";
    case 24:return zh?L"缺少 CpuSdk.exe，请完整解压发行包。":L"Missing CpuSdk.exe. Extract the complete release.";
    default:return zh?L"SDK 超时或结果未知。请重新读取。":L"SDK timeout or result unknown. Refresh.";
    }
}
static DWORD run(const wstring& args){
    wchar_t path[32768]{};
    DWORD len=GetModuleFileNameW(nullptr,path,_countof(path));
    if(!len || len>=_countof(path))return 24;
    wstring dir(path,len);
    dir.resize(dir.find_last_of(L'\\'));
    wstring exe=dir+L"\\CpuSdk.exe",cmd=L"\""+exe+L"\" "+args;
    STARTUPINFOW si{};si.cb=sizeof(si);
    PROCESS_INFORMATION pi{};
    if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,dir.c_str(),&si,&pi))return 24;
    CloseHandle(pi.hThread);
    const ULONGLONG start=GetTickCount64();
    DWORD code=20;
    HCURSOR old=SetCursor(LoadCursorW(nullptr,IDC_WAIT));
    for(;;){
        DWORD wait=WaitForSingleObject(pi.hProcess,200);
        if(wait==WAIT_OBJECT_0){GetExitCodeProcess(pi.hProcess,&code);break;}
        if(wait!=WAIT_TIMEOUT || GetTickCount64()-start>15000){
            // Kill only this invocation. Never restart the service or retry a write.
            TerminateProcess(pi.hProcess,20);WaitForSingleObject(pi.hProcess,500);break;
        }
        if(PowerView::busy())PowerView::tick();
        MSG m{};
        while(PeekMessageW(&m,nullptr,WM_PAINT,WM_PAINT,PM_REMOVE)){
            if(m.message==WM_QUIT){PostQuitMessage(int(m.wParam));break;}
            DispatchMessageW(&m);
        }
    }
    SetCursor(old);CloseHandle(pi.hProcess);
    return code;
}
}

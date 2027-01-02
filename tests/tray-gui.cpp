// Compile only with the isolated UI test project. No PCF worker or setter linked.
#include "main.cpp"
#include <fstream>
namespace Pcf {
static View simulated{Active,None,225,0};
static int stops=0, polls=0;
bool startMw(const Reading&,unsigned,unsigned){return false;}
bool inspect(const Reading&){return false;}
bool activeSnapshot(const Reading&,unsigned target,View& v){
    v=simulated;return v.state==Active && v.target()==target;
}
void stop(){++stops;simulated.state=Returning;}
void close(){}
View poll(){++polls;return simulated;}
int child(const wchar_t*){return 1;}
}
int wmain(){
    std::ofstream out("check-tray.log");
#define VERIFY(x) do{if(!(x)){out<<"Failed line "<<__LINE__<<" "<<#x<<std::endl;return 1;}}while(0)
    EnablePerMonitorDpiV2();UiInit();
    INITCOMMONCONTROLSEX icc{sizeof(icc),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);
    WNDCLASSW wc{};wc.lpfnWndProc=WndProc;wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=L"NvpwrTrayTest";
    wc.hIcon=LoadIconW(wc.hInstance,MAKEINTRESOURCEW(101));
    VERIFY(wc.hIcon && RegisterClassW(&wc));
    HWND win=CreateWindowExW(WS_EX_TOOLWINDOW,wc.lpszClassName,L"Tray test",WS_OVERLAPPEDWINDOW,
        -16000,-16000,1080,812,nullptr,nullptr,wc.hInstance,nullptr);
    VERIFY(win && Tray::recreated);
    SetWindowTextW(g_wEdit,L"225");
    SetWindowTextW(g_guardEdit[0],L"25");
    SetWindowTextW(g_guardEdit[1],L"81");
    PowerView::guard=Pcf::simulated;
    PowerView::render();
    PowerView::setWatts(Pcf::stockW);
    VERIFY(!Pcf::stops && Pcf::simulated.state==Pcf::Active);
    for(unsigned tab:{1u,3u,4u,5u}){
        Navigate(win,tab);
        VERIFY(g_page==tab && !GetDlgItem(win,1306) && (GetWindowLongPtrW(g_refresh,GWL_STYLE)&WS_VISIBLE));
        VERIFY(!(GetWindowLongPtrW(g_restore,GWL_STYLE)&WS_VISIBLE));
        SendMessageW(win,WM_COMMAND,1306,0);
        VERIFY(!Pcf::stops);
    }
    VERIFY(!IsWindowEnabled(g_restartNvidia));
    Navigate(win,0);
    VERIFY(GetWindowLongPtrW(g_restore,GWL_STYLE)&WS_VISIBLE);
    VERIFY(Studio::input(g_restore)==PowerView::restoreLabel());
    SendMessageW(g_restore,BM_CLICK,0,0);
    VERIFY(Pcf::stops==1 && Pcf::simulated.state==Pcf::Returning && !IsWindowEnabled(g_restore));
    VERIFY(PowerView::watts()==Pcf::stockW && Studio::input(g_guardEdit[0])==L"0" && Studio::input(g_guardEdit[1])==L"0");
    SendMessageW(win,WM_COMMAND,1003,0);
    VERIFY(Pcf::stops==1);
    Pcf::simulated.state=Pcf::Restored;PowerView::tick();
    VERIFY(!Changes::Plan{}.power && !IsWindowEnabled(g_restore));
    Pcf::stops=0;Pcf::simulated.state=Pcf::Active;
    SetWindowTextW(g_wEdit,L"225");PowerView::guard=Pcf::simulated;PowerView::render();
    out<<"Power page only, immediate PCF release, stale target cleared, duplicate blocked PASS"<<std::endl;
    auto minimize=[&](){
        ShowWindow(win,SW_MINIMIZE);
        return Tray::added && !IsWindowVisible(win) && IsIconic(win);
    };
    auto tick=[&](){SendMessageW(win,WM_TIMER,PowerView::timer,0);};
    VERIFY(minimize());
    tick();
    VERIFY(Pcf::polls && !Pcf::stops && Tray::lastTip.find(L"225")!=std::wstring::npos);
    SendMessageW(win,Tray::recreated,0,0);
    VERIFY(Tray::added && !IsWindowVisible(win));
    SendMessageW(win,Tray::callback,0,MAKELPARAM(NIN_SELECT,Tray::iconId));
    VERIFY(IsWindowVisible(win) && !IsIconic(win) && !Tray::added);
    VERIFY(minimize());
    ShowWindow(win,SW_RESTORE);
    VERIFY(IsWindowVisible(win) && !Tray::added && !Pcf::stops);
    out<<"Minimize, heartbeat, taskbar recreation, tray and second-instance restore OK"<<std::endl;
    VERIFY(minimize());
    Pcf::simulated.state=Pcf::Unverified;
    tick();
    VERIFY(IsWindowVisible(win) && !Tray::added && PowerView::guard.state==Pcf::Unverified);
    out<<"Unconfirmed recovery brings the window back OK"<<std::endl;
    Pcf::simulated.state=Pcf::Active;PowerView::guard=Pcf::simulated;
    VERIFY(minimize());
    Tray::command(win,Tray::exitId);
    MSG m{};
    VERIFY(PeekMessageW(&m,win,WM_CLOSE,WM_CLOSE,PM_REMOVE));
    DispatchMessageW(&m);
    VERIFY(PowerView::closing && Pcf::stops==1 && IsWindow(win));
    tick();
    VERIFY(IsWindow(win) && PowerView::guard.state==Pcf::Returning);
    Pcf::simulated.state=Pcf::Restored;
    tick();
    VERIFY(!IsWindow(win) && !Tray::added && !PowerView::closing);
    UiDestroy();
    out<<"Exit waited for simulated 175 W recovery, removed icon and closed. PASS"<<std::endl;
    return 0;
}

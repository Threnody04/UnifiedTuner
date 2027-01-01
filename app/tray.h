#pragma once
// Notification area belongs to the main window. Never hide without a working icon.
namespace Tray {
using PowerView::tr;
constexpr UINT callback=WM_APP+41;
constexpr UINT iconId=1, openId=1, exitId=2;
static UINT recreated=0;
static bool added=false, available=false;
static std::wstring lastTip;

static void init(HWND hwnd){
    recreated=RegisterWindowMessageW(L"TaskbarCreated");
    // Explorer runs at normal integrity while this window can be elevated.
    available=recreated && ChangeWindowMessageFilterEx(hwnd,recreated,MSGFLT_ALLOW,nullptr)
        && ChangeWindowMessageFilterEx(hwnd,callback,MSGFLT_ALLOW,nullptr);
}
static NOTIFYICONDATAW entry(HWND hwnd){
    NOTIFYICONDATAW n{};
    n.cbSize=sizeof(n);n.hWnd=hwnd;n.uID=iconId;
    return n;
}
static void removeIcon(HWND hwnd){
    if(!added)return;
    added=false;lastTip.clear();
    auto n=entry(hwnd);
    Shell_NotifyIconW(NIM_DELETE,&n);
}
static bool sync(HWND hwnd){
    if(!available)return false;
    std::wstring tip=L"Unified Tuner 4.3.1";
    if(!g_legacyMode && PowerView::guard.state!=Pcf::Idle)
        tip+=L"  ·  "+PowerView::status();
    if(added && tip==lastTip)return true;
    auto n=entry(hwnd);
    n.uFlags=NIF_TIP|NIF_SHOWTIP;
    wcsncpy_s(n.szTip,tip.c_str(),_TRUNCATE);
    if(!added){
        n.uFlags|=NIF_ICON|NIF_MESSAGE;
        n.uCallbackMessage=callback;
        n.hIcon=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(101));
        if(!n.hIcon)n.hIcon=LoadIconW(nullptr,IDI_APPLICATION);
        if(!Shell_NotifyIconW(NIM_ADD,&n))return false;
        added=true;
        n.uVersion=NOTIFYICON_VERSION_4;
        if(!Shell_NotifyIconW(NIM_SETVERSION,&n)){removeIcon(hwnd);return false;}
    }else if(!Shell_NotifyIconW(NIM_MODIFY,&n)){
        removeIcon(hwnd);return false;
    }
    lastTip=tip;
    return true;
}
static void show(HWND hwnd){
    ShowWindow(hwnd,SW_RESTORE);
    removeIcon(hwnd);
    SetForegroundWindow(hwnd);
}
static void command(HWND hwnd,UINT choice){
    if(choice==openId)show(hwnd);
    if(choice==exitId)PostMessageW(hwnd,WM_CLOSE,0,0);
}
static void popup(HWND hwnd,WPARAM point){
    HMENU menu=CreatePopupMenu();
    if(!menu){show(hwnd);return;}
    AppendMenuW(menu,MF_STRING,openId,tr(L"Show window",L"显示窗口",L"Показать окно"));
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING,exitId,PowerView::busy()?
        tr(L"Restore 175 W and exit",L"恢复 175 W 并退出",L"Вернуть 175 Вт и выйти"):
        tr(L"Exit",L"退出",L"Выход"));
    SetMenuDefaultItem(menu,openId,FALSE);
    POINT pt{static_cast<short>(LOWORD(point)),static_cast<short>(HIWORD(point))};
    if(pt.x==-1 && pt.y==-1)GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    const UINT choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,
        pt.x,pt.y,0,hwnd,nullptr);
    DestroyMenu(menu);
    PostMessageW(hwnd,WM_NULL,0,0);
    command(hwnd,choice);
}
static void notify(HWND hwnd,WPARAM point,LPARAM event){
    if(!added || HIWORD(event)!=iconId || !IsWindowEnabled(hwnd))return;
    switch(LOWORD(event)){
    case NIN_SELECT:case NIN_KEYSELECT:show(hwnd);break;
    case WM_CONTEXTMENU:popup(hwnd,point);break;
    }
}
}

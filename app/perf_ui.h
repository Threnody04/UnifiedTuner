#pragma once
#include "cpu_policy.h"
#include "omen_cpu.h"
namespace Perf {
using std::wstring;
using std::to_wstring;
inline Ppm::Catalog book;
inline HWND modes[2]{},pick{},options[2]{},labels[5]{},discard{},undo{},omen{};
inline bool advanced=false,syncing=false;
inline int selected=0;
inline const wchar_t* t(const wchar_t* cn,const wchar_t* en){return UiIsChinese()?cn:en;}
inline wstring name(const Ppm::Row& r){
    const wchar_t* titles[]={t(L"睿频模式",L"Boost mode"),t(L"睿频策略",L"Boost policy"),
        t(L"最高频率",L"Maximum frequency"),t(L"最低处理器状态",L"Minimum state"),
        t(L"最高处理器状态",L"Maximum state"),t(L"能效偏好 EPP",L"Energy preference (EPP)")};
    wstring s=titles[r.kind];
    if(r.kind>=Ppm::MaximumMHz)s+=r.cls?t(L"   /   效率类 ",L"   /   Class ")+to_wstring(r.cls):t(L"   /   基础",L"   /   Base");
    return s;
}
inline Ppm::Row* row(){return size_t(selected)<book.rows.size()?&book.rows[selected]:nullptr;}
template<class Label,class Action,class Entry> void create(HWND win,Label label,Action action,Entry entry){
    auto combo=[&](int id){
        HWND h=CreateWindowW(L"COMBOBOX",L"",WS_CHILD|WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,
            0,0,0,0,win,(HMENU)(INT_PTR)id,nullptr,nullptr);
        SetWindowSubclass(h,UiComboProc,2,0);return h;
    };
    pick=combo(1432);
    for(int i=0;i<2;i++){
        modes[i]=action(1430+i,L"");fields[i]=entry(1433+i,L"");options[i]=combo(1435+i);
        SendMessageW(fields[i],EM_SETLIMITTEXT,10,0);
    }
    for(auto& l:labels)l=label(L"");
    discard=action(1437,L"");undo=action(1438,L"");omen=action(1439,L"");
}
inline void fill(){
    syncing=true;
    auto r=row();
    for(int i=0;i<2;i++){
        SendMessageW(options[i],CB_RESETCONTENT,0,0);
        SetWindowTextW(fields[i],L"");
        if(!r)continue;
        const auto& v=r->values[i];
        if(r->choices.empty()){
            if(v.available)SetWindowTextW(fields[i],v.valid?to_wstring(v.next).c_str():v.invalidInput.c_str());
        }else{
            for(auto& s:r->choices)SendMessageW(options[i],CB_ADDSTRING,0,(LPARAM)s.c_str());
            if(v.available)SendMessageW(options[i],CB_SETCURSEL,v.next,0);
        }
    }
    syncing=false;
}
inline void refresh(){
    OmenCpu::read();
    if(book.dirty())return;
    auto old=book;
    if(!book.load()){book={};selected=0;fill();return;}
    if(IsEqualGUID(old.os.plan,book.os.plan)){
        for(auto& r:book.rows)for(auto& a:old.rows)if(IsEqualGUID(r.id,a.id))
            for(int i=0;i<2;i++)if(a.values[i].available && a.values[i].current==r.values[i].current)
                r.values[i].original=a.values[i].original;
    }
    if(!row())selected=0;
    fill();
}
inline void render(){
    UiSetText(modes[0],t(L"功耗与电流",L"Power & current"));UiSetText(modes[1],book.dirty()?t(L"性能策略  •",L"Performance  •"):t(L"性能策略",L"Performance"));
    UiSelected(modes[0],!advanced);UiSelected(modes[1],advanced);
    UiSetText(omen,t(L"打开 OMEN",L"Open OMEN"));EnableWindow(omen,OmenCpu::present);
    if(!advanced)return;
    auto put=[](int i,const wstring& s){UiSetText(labels[i],s.c_str());};
    auto r=row();
    put(0,r?L"Windows   /   "+book.scheme:t(L"未读取到可用电源计划",L"No power plan available"));
    EnableWindow(pick,r!=nullptr);
    UiSetText(discard,t(L"丢弃策略草稿",L"Discard policy edits"));EnableWindow(discard,book.dirty());
    UiSetText(undo,t(L"载入初始策略",L"Stage initial values"));EnableWindow(undo,book.changed());
    for(int i=0;i<2;i++){
        bool ok=r && r->values[i].available;
        EnableWindow(fields[i],ok);EnableWindow(options[i],ok);
        wstring s=i?t(L"电池",L"Battery"):t(L"交流",L"AC");
        s+=L"   ·   "+(ok?r->format(r->values[i].current):wstring(L"—"));
        if(ok && r->values[i].dirty())s+=L"  *";
        put(i+1,s);
    }
    wstring hint;
    if(r && r->step)hint=to_wstring(r->low)+L" – "+to_wstring(r->high)+L" "+r->unit+t(L"    步长 ",L"    Step ")+to_wstring(r->step);
    if(r && r->kind==Ppm::MaximumMHz)hint+=t(L"    0 为不限频",L"    0 = uncapped");
    if(r && r->kind==Ppm::Preference)hint+=t(L"    越低越偏向性能",L"    Lower favors speed");
    if(r && r->kind==Ppm::Boost)hint=t(L"模式由 Windows 提供，实际睿频由平台决定。",L"Available modes depend on Windows and hardware.");
    put(3,hint);
    put(4,!book.valid()?t(L"请检查范围、步长和最小 / 最大状态。",L"Check range, step and min/max states."):
        t(L"点击「应用全部」写入电源计划，退出后保留。恢复时载入初始策略再应用。",L"Apply all saves to Windows even after exit. Stage initial values and apply to undo."));
}
inline void layout(bool visible,int x,int y,int w,int h){
    auto show=[](HWND c,bool on){if(c && bool(GetWindowLongPtrW(c,GWL_STYLE)&WS_VISIBLE)!=on)ShowWindow(c,on?SW_SHOWNA:SW_HIDE);};
    bool on=visible && advanced;
    for(auto c:modes)show(c,visible);
    show(omen,visible);
    for(auto c:labels)show(c,on);
    for(auto c:{pick,discard,undo})show(c,on);
    bool list=row() && !row()->choices.empty();
    for(auto c:fields)show(c,on && !list);
    for(auto c:options)show(c,on && list);
    if(!visible)return;
    for(int i=0;i<2;i++){UiFont(modes[i]);UiPlace(modes[i],x+i*(w/2+5),y+12,w/2-5,34);}
    if(!on)return;
    for(auto c:labels)UiFont(c,g_uiCaptionFont);
    for(auto c:{pick,options[0],options[1]}){
        UiFont(c);SendMessageW(c,CB_SETITEMHEIGHT,(WPARAM)-1,UiScale(30));SendMessageW(c,CB_SETITEMHEIGHT,0,UiScale(30));
    }
    SendMessageW(pick,CB_RESETCONTENT,0,0);
    for(auto& r:book.rows)SendMessageW(pick,CB_ADDSTRING,0,(LPARAM)(name(r)+(r.dirty()?L"   *":L"")).c_str());
    SendMessageW(pick,CB_SETCURSEL,selected,0);
    UiPlace(labels[0],x,y+55,w,23);UiPlace(pick,x,y+83,w,285);
    for(int i=0;i<2;i++){
        int left=x+i*(w/2+5),span=w/2-5;
        UiPlace(labels[1+i],left,y+131,span,24);
        if(list)UiPlace(options[i],left,y+158,span,268);
        else{
            UiFont(fields[i]);UiAddCard(left,y+158,span,35,true,fields[i]);
            UiPlace(fields[i],left+6,y+164,span-12,22);
        }
    }
    UiPlace(labels[3],x,y+207,w,42);UiPlace(labels[4],x,y+252,w,60);
    UiFont(discard);UiFont(undo);
    UiPlace(discard,x,y+h-56,w/2-5,38);UiPlace(undo,x+w/2+5,y+h-56,w/2-5,38);
}
inline void command(HWND win,int id,int msg){
    if(syncing || g_page!=2)return;
    if(id==1439 && msg==BN_CLICKED && OmenCpu::present){OmenCpu::open(win);return;}
    if((id==1430 || id==1431) && msg==BN_CLICKED)advanced=id==1431;
    else if(id==1432 && msg==CBN_SELCHANGE){
        selected=int(SendMessageW(pick,CB_GETCURSEL,0,0));fill();
    }else if((id==1437 || id==1438) && msg==BN_CLICKED){
        book.stage(id==1438);fill();
    }else if(row() && ((id>=1433 && id<=1434 && msg==EN_CHANGE) || (id>=1435 && id<=1436 && msg==CBN_SELCHANGE))){
        int i=(id-1433)%2;auto& v=row()->values[i];
        if(!v.available)return;
        if(id<1435){
            wchar_t s[16]{};GetWindowTextW(fields[i],s,16);
            v.valid=Ppm::parse(s,v.next) && row()->accepts(v.next);
            v.invalidInput=v.valid?L"":s;
        }else{
            v.next=DWORD(SendMessageW(options[i],CB_GETCURSEL,0,0));v.valid=row()->accepts(v.next);
        }
        SendMessageW(pick,CB_DELETESTRING,selected,0);
        SendMessageW(pick,CB_INSERTSTRING,selected,(LPARAM)(name(*row())+(row()->dirty()?L"   *":L"")).c_str());
        SendMessageW(pick,CB_SETCURSEL,selected,0);
        render();return;
    }else return;
    UiLayout(win);InvalidateRect(win,nullptr,TRUE);
}
inline wstring confirm(){
    wstring s=L"\nWindows   /   "+book.scheme+t(L"（退出后保留）\n",L" (persists after exit)\n");
    for(auto& r:book.rows)if(r.dirty()){
        s+=name(r);
        for(int i=0;i<2;i++){
            auto& v=r.values[i];
            if(v.dirty())s+=(i?L"   DC ":L"   AC ")+r.format(v.current)+L" → "+r.format(v.next);
        }
        s+=L"\n";
    }
    return s;
}
}

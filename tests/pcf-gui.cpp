// Test host only. Does not ship. Uses the production Win32 controls and worker.
// No write path without the explicit --live-200 option.
#include "main.cpp"
#include <cstdio>
#include <fstream>
// Render our own controls to an off-screen bitmap. No desktop capture.
static void paintChildren(HWND window,HDC dc){
    SendMessageW(window,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT);
    for(HWND child=GetWindow(window,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)){
        if(!(GetWindowLongPtrW(child,GWL_STYLE)&WS_VISIBLE))continue;
        RECT box{};GetWindowRect(child,&box);MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&box),2);
        int saved=SaveDC(dc);OffsetViewportOrgEx(dc,box.left,box.top,nullptr);
        IntersectClipRect(dc,0,0,box.right-box.left,box.bottom-box.top);
        if(child==g_panel)paintChildren(child,dc);
        else SendMessageW(child,WM_PRINT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT|PRF_ERASEBKGND);
        RestoreDC(dc,saved);
    }
}
static void renderPreview(HWND window,const char* path){
    RECT size{};GetClientRect(window,&size);
    HDC dc=CreateCompatibleDC(nullptr);
    BITMAPINFO info{};auto& b=info.bmiHeader;b.biSize=sizeof(b);b.biWidth=size.right;b.biHeight=size.bottom;
    b.biPlanes=1;b.biBitCount=32;b.biSizeImage=size.right*size.bottom*4;
    void* pixels=nullptr;auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!pixels){DeleteDC(dc);return;}
    auto old=SelectObject(dc,bitmap);
    paintChildren(window,dc);
    GdiFlush();
    BITMAPFILEHEADER head{};head.bfType=0x4D42;head.bfOffBits=sizeof(head)+sizeof(b);head.bfSize=head.bfOffBits+b.biSizeImage;
    std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<char*>(&head),sizeof(head));
    f.write(reinterpret_cast<char*>(&b),sizeof(b));f.write(static_cast<const char*>(pixels),b.biSizeImage);
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
}
int wmain(int argc,wchar_t** argv){
    if(argc==3 && !wcscmp(argv[1],L"--pcf-session"))
        return Pcf::child((std::wstring(argv[1])+L" "+argv[2]).c_str());
    bool apply=argc==2 && !wcscmp(argv[1],L"--live-200");
    bool verifyRecovery=argc==2 && !wcscmp(argv[1],L"--check-recovery");
    apply=apply || verifyRecovery;
    std::ofstream out(verifyRecovery?"recovery-pcf.log":apply?"live-pcf.log":"check-pcf.log");
    if(!out)return 2;
#define VERIFY(cond) do{ if(!(cond)){out<<"Failed line "<<__LINE__<<"  "<<#cond<<std::endl;Pcf::close();return 3;} }while(0)
    EnablePerMonitorDpiV2();UiInit();
    INITCOMMONCONTROLSEX ic{sizeof(ic),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};
    InitCommonControlsEx(&ic);
    WNDCLASSW wc{};wc.lpfnWndProc=WndProc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"PcfUiTest";
    VERIFY(RegisterClassW(&wc));
    HWND win=CreateWindowExW(0,wc.lpszClassName,L"Test",WS_OVERLAPPEDWINDOW,0,0,UiScale(928),UiScale(700),
        nullptr,nullptr,wc.hInstance,nullptr);
    VERIFY(win);
    auto& r=PowerView::live;
    out<<"max="<<r.maxMw<<" enforced="<<r.enforced<<" temperature="<<r.temperature
        <<" utilization="<<r.utilization<<" AC="<<r.ac<<" eligible="<<Pcf::supported(r)<<std::endl;
    VERIFY(Pcf::supported(r) && g_customView);
    // Exercise the production range policy independently of the current boot's MAX.
    auto probe=r;
    probe.ac=probe.events=probe.setter=true;
    probe.enforced=probe.request=175000;probe.minMw=5000;
    probe.temperature=50;probe.draw=30000;probe.utilization=5;probe.reasons=0;
    for(unsigned limit:{175000u,200000u,225000u,249999u,250000u,300000u,UserPower::NA}){
        probe.maxMw=limit;
        for(unsigned w=149;w<=251;++w)
            VERIFY(Pcf::ready(probe,w)==(w>=150 && w<=250 && w!=175 && limit!=UserPower::NA && w*1000<=limit));
    }
    probe.maxMw=250000;
    for(unsigned mw=149900;mw<=250100;mw+=100){
        SetWindowTextW(g_wEdit,PowerView::digits(mw).c_str());
        VERIFY(PowerView::targetMw(g_wEdit)==(mw>=150000 && mw<=250000?mw:0));
        VERIFY(Pcf::readyMw(probe,mw)==(mw>=150000 && mw<=250000 && mw!=175000));
    }
    VERIFY(!Pcf::readyMw(probe,199999) && !Pcf::readyMw(probe,~0u));
    for(auto s:{L"175.00",L"174.",L"175.a",L"250.1",L"2e2",L"199.45"}){
        SetWindowTextW(g_wEdit,s);VERIFY(!PowerView::targetMw(g_wEdit));
    }
    VERIFY(probe.eligible({UserPower::Path::NVML,200000}));
    VERIFY(!probe.eligible({UserPower::Path::NVML,201000}));
    probe.ac=false;VERIFY(!Pcf::ready(probe,250));
    probe.ac=true;probe.reasons=0x40;VERIFY(!Pcf::ready(probe,250));
    probe.reasons=0;probe.driver=L"unknown";VERIFY(!Pcf::ready(probe,250));
    out<<"PCF range, NVML separation and preflight checks OK"<<std::endl;
    for(int i=0;i<4;++i){
        SendMessageW(g_quick[i],BM_CLICK,0,0);
        VERIFY(PowerView::watts()==Pcf::presets[i]);
        VERIFY(IsWindowEnabled(g_applyAll)==BOOL(Pcf::ready(r,Pcf::presets[i])));
        VERIFY(SendMessageW(g_wSlider,TBM_GETPOS,0,0)==Pcf::presets[i]);
        out<<Pcf::presets[i]<<" W button enabled for apply="<<IsWindowEnabled(g_applyAll)<<std::endl;
    }
    for(unsigned w=150;w<=250;++w){
        SendMessageW(g_wSlider,TBM_SETPOS,TRUE,w);
        SendMessageW(win,WM_HSCROLL,TB_THUMBTRACK,reinterpret_cast<LPARAM>(g_wSlider));
        VERIFY(PowerView::watts()==w);
        VERIFY(IsWindowEnabled(g_applyAll)==BOOL(Pcf::ready(r,w)));
        if(w*1000>r.maxMw || w==175)VERIFY(!IsWindowEnabled(g_applyAll));
    }
    for(auto s:{L"",L"149",L"251",L"1x9",L"999"}){
        SetWindowTextW(g_wEdit,s);VERIFY(!IsWindowEnabled(g_applyAll));
    }
    SetWindowTextW(g_wEdit,L"200");VERIFY(PowerView::watts()==200);
    for(HWND h:{g_wEdit,g_wSlider,g_applyAll,g_restore,g_quick[0],g_quick[3]}){
        RECT b{};GetWindowRect(h,&b);VERIFY(b.right>b.left && b.bottom>b.top);
    }
    if(!apply){
        const auto hardware=r;
        r=probe;r.ac=true;r.driver=L"621.47";r.reasons=0;r.hp=1;
        PowerView::render();
        VERIFY(PowerView::options.size()==6);
        SendMessageW(g_combo,CB_SETCURSEL,5,0);PowerView::selection();
        VERIFY(g_direct && !g_customView);
        SetWindowTextW(g_nvEdit,L"199.9");
        VERIFY(PowerView::directMw()==199900 && IsWindowEnabled(g_applyAll) && g_drafts[0]);
        for(auto invalid:{L"200.1",L"0.1",L"1..",L"199.99",L"NaN"}){
            SetWindowTextW(g_nvEdit,invalid);VERIFY(!IsWindowEnabled(g_applyAll));
        }
        SendMessageW(g_combo,CB_SETCURSEL,2,0);PowerView::selection();
        VERIFY(!g_direct && !g_customView && !g_drafts[0]);
        SendMessageW(g_combo,CB_SETCURSEL,0,0);PowerView::selection();
        r=hardware;PowerView::render();
        VERIFY(g_customView && PowerView::targetMw(g_wEdit)==200000 && g_drafts[0]);
        out<<"Simulated NVML and HP selection, guard isolation PASS"<<std::endl;
    }
    out<<"GUI control checks OK"<<std::endl;
    if(!apply){
        // Verify drafts against live hardware using GET only. Never apply the draft.
        SetWindowPos(win,nullptr,-16000,-16000,UiScale(964),UiScale(728),SWP_NOZORDER|SWP_NOACTIVATE);
        ShowWindow(win,SW_SHOWNOACTIVATE);Navigate(win,0);renderPreview(win,"home.bmp");
        Navigate(win,5);renderPreview(win,"system.bmp");
        Navigate(win,1);renderPreview(win,"offsets.bmp");
        Navigate(win,4);renderPreview(win,"profiles.bmp");
        VERIFY(Studio::win && !Studio::history.empty());
        auto& curve=Studio::table;
        out<<"Native curve n="<<curve.points.size()<<" editable="<<curve.editable
           <<" core="<<Studio::history.back().core<<" memory="<<Studio::history.back().mem<<" fan="<<Studio::history.back().fan<<std::endl;
        if(r.driver==L"621.47" && Pcf::supported(r)){
            VERIFY(curve.editable && curve.points.size()==127 && Studio::identityOK());
            VERIFY(curve.points[0].uv==450000 && curve.points.back().uv==1240000);
            Navigate(win,1);VERIFY(!IsWindowVisible(g_curveLink) && IsWindowVisible(g_curveToggle));
            VERIFY(!g_curveMode && !IsWindowEnabled(Studio::controls[24]));
            const auto snapshot=Studio::draft;
            Studio::command(26);VERIFY(Studio::draft==snapshot);
            renderPreview(win,"curve-off.bmp");
            const auto originalCore=g_tuner.CoreMHz.Current;
            const auto pendingCore=originalCore==g_tuner.CoreMHz.Max?originalCore-1:originalCore+1;
            SetEditLong(g_tuneEdit[0],pendingCore);
            VERIFY(OffsetPlan{}.request.SetCore);
            SendMessageW(g_curveToggle,BM_CLICK,0,0);
            VERIFY(g_curveMode && !IsWindowEnabled(g_tuneEdit[0]) && !IsWindowEnabled(g_ocSlider[0]));
            VERIFY(!OffsetPlan{}.request.SetCore && IsWindowVisible(g_curveLink));
            Navigate(win,1);renderPreview(win,"locked.bmp");
            SetEditLong(g_tuneEdit[0],pendingCore+1);SetEditLong(g_tuneEdit[2],1);
            VERIFY(!OffsetPlan{}.changed);
            SendMessageW(g_curveToggle,BM_CLICK,0,0);
            VERIFY(!g_curveMode && OffsetPlan{}.request.CoreMHz==pendingCore);
            SetEditLong(g_tuneEdit[0],originalCore);SendMessageW(g_curveToggle,BM_CLICK,0,0);
            VERIFY(g_curveMode && IsWindowEnabled(g_tuneEdit[1]));
            out<<"Curve switch, read-only editing, parked offset and blocked core request PASS"<<std::endl;
            VERIFY(Studio::linked && curve.grouped() && curve.group(0).end==1 && curve.group(126).first==125);
            for(size_t i=1;i<=124;i++){
                const auto g=curve.group(i);
                VERIFY(g.first==1+4*((i-1)/4) && g.end==g.first+4);
            }
            VERIFY(curve.group(80).first==77 && curve.group(80).end==81);
            auto malformed=curve;malformed.points[77].uv-=5000;
            VERIFY(!malformed.grouped());
            auto offsets=curve.offsets();
            for(size_t i=0;i<127;++i){
                auto test=offsets;
                const auto g=curve.group(i);
                const int step=offsets[i]<curve.high-1000?1000:-1000;
                VERIFY(curve.edit(test,i,offsets[i]+step,0,true));
                for(size_t j=0;j<127;++j)
                    VERIFY(test[j]==offsets[j]+(j>=g.first && j<g.end?step:0));
            }
            auto frozen=offsets;
            VERIFY(!curve.edit(frozen,80,curve.high+1,0,true) && frozen==offsets);
            VERIFY(!malformed.edit(frozen,80,0,0,true) && frozen==offsets);
            VERIFY(curve.edit(frozen,99,offsets[99],2,true));
            for(size_t i=101;i<127;++i)
                VERIFY(curve.points[i].khz-offsets[i]+frozen[i]==curve.points[100].khz);
            out<<"31 groups of 4 + edges 1/2, preserve shape, reject invalid spacing and group flatten PASS"<<std::endl;
            SendMessageW(g_curveLink,BM_CLICK,0,0);
            VERIFY(g_popup && GetParent(g_panel)==g_popup && !IsWindowEnabled(win));
            renderPreview(g_popup,"curve.bmp");
            auto initial=Studio::draft;
            const auto actual=r;const auto savedView=PowerView::guard;
            r.ac=true;r.temperature=50;r.utilization=1;r.events=true;r.reasons=0;
            r.minMw=5000;r.maxMw=250000;r.draw=30000;
            for(unsigned goal:{150000u,180000u,199900u,200000u,225000u,250000u}){
                r.enforced=goal;
                Pcf::View v{Pcf::Active,Pcf::None,goal/1000,0,goal,goal,goal,315000};
                PowerView::guard=v;
                Studio::TuningReview review;
                for(bool vf:{false,true}){
                    VERIFY(review.matches(r,v,vf));
                    auto after=r;after.identity+=L"x";VERIFY(!review.matches(after,v,vf));
                    after=r;after.utilization=31;VERIFY(!review.matches(after,v,vf));
                    after=r;after.ac=false;VERIFY(!review.matches(after,v,vf));
                    after=r;after.temperature=85;VERIFY(!review.matches(after,v,vf));
                    after=r;after.reasons=0x40;VERIFY(!review.matches(after,v,vf));
                    auto bad=v;bad.f7-=2100;VERIFY(!review.matches(r,bad,vf));
                    bad=v;bad.pcf+=100;VERIFY(!review.matches(r,bad,vf));
                    bad=v;bad.total=210000;VERIFY(!review.matches(r,bad,vf));
                    for(auto state:{Pcf::Returning,Pcf::Checking,Pcf::Restored,Pcf::Unverified}){
                        bad=v;bad.state=state;VERIFY(!review.matches(r,bad,vf));
                    }
                    VERIFY(!review.recheck(vf)); // no actual PCF worker is running
                }
            }
            PowerView::guard={};r.enforced=200000;
            VERIFY(!Studio::tuningBlock(r,PowerView::guard,true));
            VERIFY(g_curveMode && !Studio::hasCurve());
            PowerView::guard=savedView;r=actual;
            out<<"Simulated stable 150-250 W, transitions, faults, missing worker and curve ownership PASS"<<std::endl;
            Studio::show(24,L"1");Studio::show(24,L"10");
            VERIFY(!Studio::invalidPoint && Studio::draft[Studio::point]==10000);
            Studio::show(24,L"99999");VERIFY(Studio::invalidPoint && !IsWindowEnabled(Studio::controls[28]));
            Studio::command(33);VERIFY(Studio::draft==initial && !Studio::invalidPoint);
            Studio::command(34);VERIFY(Studio::draft[Studio::point]==10000);
            Studio::command(25);VERIFY(Studio::draft==initial);
            Studio::show(24,L"10");
            VERIFY(Studio::draft[Studio::point]==10000 && Studio::draft.back()==initial.back());
            SendMessageW(Studio::controls[29],BM_CLICK,0,0);
            VERIFY(!g_popup && IsWindowEnabled(win) && Studio::draft==initial);
            Studio::openEditor(win);Studio::show(24,L"10");SendMessageW(g_popup,WM_CLOSE,0,0);
            VERIFY(!g_popup && Studio::draft==initial && GetParent(g_panel)==win);
            Studio::openEditor(win);Studio::show(24,L"10");
            Studio::command(26);VERIFY(Studio::draft.front()==10000 && Studio::draft.back()==10000);
            Studio::command(30);VERIFY(Studio::draft==initial);
            Studio::command(33);VERIFY(Studio::draft.front()==10000);
            Studio::command(34);VERIFY(Studio::draft==initial);
            VERIFY(!IsWindowEnabled(Studio::controls[34]));
            auto next=initial;
            VERIFY(!curve.edit(next,initial.size(),0,0) && next==initial);
            VERIFY(!curve.edit(next,90,curve.high+1,0) && next==initial);
            VERIFY(curve.edit(next,100,0,2));
            for(size_t i=100;i<next.size();i++)
                VERIFY(curve.points[i].khz-initial[i]+next[i]==curve.points[100].khz-initial[100]);
            Studio::command(29);VERIFY(!g_popup);
            Navigate(win,3);VERIFY(Studio::page==2);renderPreview(win,"monitor.bmp");
            Navigate(win,0);renderPreview(win,"power.bmp");
            SetWindowTextW(g_wEdit,L"174.9");SendMessageW(g_step[1],BM_CLICK,0,0);
            VERIFY(PowerView::targetMw(g_wEdit)==175000);
            SetWindowTextW(g_guardEdit[0],L"10");SetWindowTextW(g_guardEdit[1],L"85");
            Pcf::LimitsOption limits{};
            VERIFY(PowerView::readGuards(limits) && limits.minutes==10 && limits.celsius==85);
            SetWindowTextW(g_wEdit,L"199.8");SendMessageW(g_step[1],BM_CLICK,0,0);
            VERIFY(PowerView::targetMw(g_wEdit)==199900);
            for(auto bad:{L"96",L"49",L"",L"-1",L"1.5"}){
                SetWindowTextW(g_guardEdit[1],bad);
                VERIFY(!PowerView::readGuards(limits) && !IsWindowEnabled(g_applyAll));
            }
            SetWindowTextW(g_guardEdit[1],L"85");SetWindowTextW(g_guardEdit[0],L"241");
            VERIFY(!PowerView::readGuards(limits) && !IsWindowEnabled(g_applyAll));
            SetWindowTextW(g_guardEdit[0],L"0");SetWindowTextW(g_wEdit,L"210");
            const auto previous=PowerView::targetMw(g_wEdit);
            Navigate(win,1);
            if(g_tuner.MemoryMHz.Supported){
                const auto memBefore=g_tuner.MemoryMHz.Current;
                const auto changed=memBefore==g_tuner.MemoryMHz.Max?memBefore-1:memBefore+1;
                SendMessageW(g_ocSlider[1],TBM_SETPOS,TRUE,changed);
                SendMessageW(win,WM_HSCROLL,TB_THUMBTRACK,reinterpret_cast<LPARAM>(g_ocSlider[1]));
                LONG check{};
                VERIFY(g_page==1 && ReadEditLong(g_tuneEdit[1],check) && check==changed);
                VERIFY(PowerView::targetMw(g_wEdit)==previous);
                const OffsetPlan memOnly;
                VERIFY(memOnly.valid && memOnly.changed==1 && memOnly.request.SetMemory && !memOnly.request.SetCore);
                VERIFY(bool(IsWindowEnabled(g_applyAll))==!Studio::tuningBlock(r,PowerView::guard,false) && g_drafts[1]);
                Navigate(win,0);RefreshKeepingOffsets(win);Navigate(win,1);
                VERIFY(ReadEditLong(g_tuneEdit[1],check) && check==changed && g_drafts[1]);
                SetWindowTextW(g_tuneEdit[1],L"99999");VERIFY(!IsWindowEnabled(g_applyAll));
                SendMessageW(g_discard,BM_CLICK,0,0);
                VERIFY(ReadEditLong(g_tuneEdit[1],check) && check==memBefore && !g_pendingEdits);
            }
            Navigate(win,4);
            // In-memory fixture only. Do not write any real saved slots.
            Studio::preview={};auto& p=Studio::preview;
            Studio::slotFound=true;p.format=1;p.watts=202300;p.minutes=20;p.celsius=86;
            p.core=pendingCore;p.mem=g_tuner.MemoryMHz.Current;
            wcscpy_s(p.key,Studio::identity.c_str());p.count=unsigned(initial.size());
            for(unsigned i=0;i<p.count;i++){p.uv[i]=curve.points[i].uv;p.offset[i]=initial[i];}
            p.uv[0]++;Studio::saveOrLoad(false);VERIFY(Studio::input(g_wEdit)==L"210");
            p.uv[0]--;Studio::saveOrLoad(false);
            VERIFY(Studio::input(g_wEdit)==L"202.3" && Studio::input(g_guardEdit[1])==L"86" && Studio::draft==initial);
            VERIFY(Pcf::options.minutes==0 && Pcf::options.celsius==0);
            VERIFY(g_curveMode && Studio::input(g_tuneEdit[0])==std::to_wstring(g_tuner.CoreMHz.Current));
            // Simulated active sessions. Use an in-memory sink, never touch the user's slots.
            auto capture=[](const Studio::Profile& value){
                Studio::preview=value;Studio::slotFound=true;return true;
            };
            const auto savedReading=r;
            Pcf::options={15,89};
            for(unsigned goal:{150000u,199900u,225000u,250000u}){
                r.enforced=goal;r.utilization=100;
                PowerView::guard={Pcf::Active,Pcf::None,goal/1000,0,goal,goal,goal,315000};
                SetWindowTextW(g_wEdit,PowerView::digits(goal).c_str());
                SetEditLong(g_guardEdit[0],15);SetEditLong(g_guardEdit[1],89);
                PowerView::render();Studio::actions();
                VERIFY(IsWindowEnabled(Studio::controls[46]) && IsWindowEnabled(Studio::controls[47]));
                VERIFY(!PowerView::deferredPcf());
                Studio::slotFound=false;Studio::saveOrLoad(true,capture);
                VERIFY(Studio::slotFound && p.format==2 && p.watts==goal && p.minutes==15 && p.celsius==89);
                p.watts=202300;p.minutes=20;p.celsius=86;
                Studio::saveOrLoad(false);
                VERIFY(PowerView::deferredPcf() && g_drafts[0] && !Changes::Plan{}.power && !Changes::Plan{}.ready());
                VERIFY(PowerView::targetMw(g_wEdit)==202300 && PowerView::guard.target()==goal &&
                    PowerView::guard.state==Pcf::Active && Pcf::options.minutes==15 && Pcf::options.celsius==89);
                VERIFY(Studio::input(g_summaryValue[2])==PowerView::digits(goal)+L" W");
                if(goal==225000){
                    Studio::record();renderPreview(win,"active-profile.bmp");
                    Navigate(win,0);renderPreview(win,"active-draft.bmp");Navigate(win,4);
                }
            }
            for(auto state:{Pcf::Checking,Pcf::Returning,Pcf::Unverified}){
                PowerView::guard.state=state;Studio::actions();
                VERIFY(!IsWindowEnabled(Studio::controls[46]) && !IsWindowEnabled(Studio::controls[47]));
                Studio::slotFound=false;Studio::saveOrLoad(true,capture);VERIFY(!Studio::slotFound);
            }
            r=savedReading;PowerView::guard=savedView;Pcf::options={};PowerView::render();Studio::actions();
            VERIFY(!PowerView::deferredPcf() && PowerView::targetMw(g_wEdit)==202300);
            out<<"Profile save/load under active 150/199.9/225/250 W, no worker changes, transitions locked PASS"<<std::endl;
            SetWindowTextW(g_wEdit,L"210");SetWindowTextW(g_guardEdit[1],L"85");
            Studio::command(10);VERIFY(g_page==0 && Studio::input(g_wEdit)==L"210");
            Navigate(win,1);Studio::openEditor(win);Studio::show(24,L"10");
            VERIFY(!Changes::Plan{}.ready());
            SendMessageW(Studio::controls[28],BM_CLICK,0,0);
            auto edited=Studio::draft;VERIFY(!g_popup && g_drafts[1] && !Studio::hasCurve() && edited!=initial);
            VERIFY(!PowerView::busy() && !Curve::nativePending());
            auto mem=g_tuner.MemoryMHz.Current;
            SetEditLong(g_tuneEdit[1],mem==g_tuner.MemoryMHz.Max?mem-1:mem+1);
            auto prevLive=r;
            r.ac=r.events=true;r.draw=30000;r.utilization=1;r.temperature=55;r.reasons=0;r.enforced=175000;r.maxMw=250000;
            Changes::Plan bundle;
            VERIFY(bundle.ready() && bundle.pcf && bundle.watts==210000 && bundle.points==4 &&
                   bundle.offsets.request.SetMemory && !bundle.offsets.request.SetCore);
            SetWindowTextW(g_tuneEdit[1],L"99999");VERIFY(!Changes::Plan{}.ready() && !IsWindowEnabled(g_applyAll));
            SetEditLong(g_tuneEdit[1],mem);
            r=prevLive;
            g_legacyMode=true;g_legacyTargetSelected=false;
            VERIFY(!Changes::Plan{}.power);g_legacyMode=false;
            out<<"Popup save, cancel and close, global plan and no-write checks PASS"<<std::endl;
            const int oldDpi=g_uiDpi;
            for(unsigned dpi:{96u,120u,144u,192u}){
                UiSetDpi(dpi);Studio::reflow();
                SetWindowPos(win,nullptr,-16000,-16000,UiScale(928),UiScale(700),SWP_NOACTIVATE|SWP_NOZORDER);
                for(unsigned tab:{0u,1u,3u,4u,5u}){
                    Navigate(win,tab);VERIFY(g_page==tab);
                    VERIFY(g_curveMode && !IsWindowEnabled(g_tuneEdit[0]) && !IsWindowEnabled(g_ocSlider[0]));
                    VERIFY(bool(IsWindowVisible(g_panel))==(tab>=2 && tab<=4));
                    VERIFY(bool(IsWindowVisible(g_restartNvidia))==(tab==5));
                    VERIFY(bool(IsWindowVisible(g_tuneEdit[0]))==(tab==1));
                    VERIFY(bool(IsWindowVisible(g_guardEdit[0]))==(tab==0));
                    VERIFY(bool(IsWindowVisible(Studio::controls[46]))==(tab==4));
                    VERIFY(IsWindowVisible(g_applyAll) && !GetDlgItem(win,1002) && !GetDlgItem(win,1100));
                    RECT area{};GetClientRect(win,&area);
                    for(HWND c=GetWindow(win,GW_CHILD);c;c=GetWindow(c,GW_HWNDNEXT)){
                        if(!IsWindowVisible(c))continue;
                        RECT bounds{};GetWindowRect(c,&bounds);MapWindowPoints(nullptr,win,reinterpret_cast<POINT*>(&bounds),2);
                        VERIFY(bounds.left>=0 && bounds.top>=0 && bounds.right<=area.right+1 && bounds.bottom<=area.bottom+1);
                    }
                }
                VERIFY(Studio::draft==edited && Studio::input(g_wEdit)==L"210" && Studio::input(g_guardEdit[1])==L"85");
            }
            UiSetDpi(oldDpi);Studio::reflow();Navigate(win,1);Studio::openEditor(win);
            Studio::command(33);VERIFY(Studio::draft==initial);
            Studio::command(29);
            out<<"Five tabs, shared drafts, guards, invalid edits, draft retention and 100/125/150/200% DPI PASS"<<std::endl;
        }
        std::vector<char> mem(20000);
        auto& head=*reinterpret_cast<Rtss::Header*>(mem.data());
        head.magic=0x52545353;head.version=0x20010;head.appBytes=284;head.count=1;head.apps=100;
        head.slots=400;head.capacity=3;head.slotBytes=4608;
        Rtss::Rate rate;
        VERIFY(Rtss::publish(mem.data(),mem.size(),"GPU",rate));
        VERIFY(!strcmp(mem.data()+5008+512,"GPU") && head.serial==1 && !head.lock);
        VERIFY(Rtss::publish(mem.data(),mem.size(),nullptr,rate));
        VERIFY(!mem[5008+256] && !head.lock);
        head.slots=~0u;
        VERIFY(!Rtss::publish(mem.data(),mem.size(),"invalid",rate) && !head.lock);
        out<<"V/F preview, power drafts and simulated RTSS OK"<<std::endl;
    }
    if(apply){
        VERIFY(Pcf::ready(r,200) && r.temperature<=65 && r.utilization<=15 && r.draw<65000);
        VERIFY(Pcf::inspect(r));
        if(verifyRecovery){
            VERIFY(Pcf::start(r,200));
            PowerView::guard=Pcf::poll();PowerView::render();
            for(int i=0;i<40 && PowerView::guard.state==Pcf::Checking;++i){
                Sleep(250);PowerView::tick();
                if(r.temperature>65 || r.utilization>20 || r.draw>70000)Pcf::stop();
            }
            VERIFY(PowerView::guard.state==Pcf::Active && r.enforced==200000);
            out<<"Active 200 W. Withholding window heartbeat."<<std::endl;
            for(int i=0;i<36;++i){
                Sleep(250);UserPower::Sample(r);
                if(r.temperature>65 || r.utilization>20 || r.draw>70000)Pcf::stop();
                if(i%4==0)out<<"No heartbeat enforced="<<r.enforced<<" temperature="<<r.temperature<<std::endl;
            }
            for(int i=0;i<12 && PowerView::busy();++i){PowerView::tick();Sleep(200);}
            VERIFY(PowerView::guard.state==Pcf::Restored && PowerView::guard.reason==Pcf::ParentLost);
            VERIFY(r.enforced==175000 && Pcf::inspect(r));
            VERIFY(IsWindowEnabled(g_applyAll) && PowerView::watts()==200);
            out<<"Heartbeat recovery confirmed. Reapply enabled."<<std::endl;
            SetWindowTextW(g_wEdit,L"190");
            VERIFY(PowerView::watts()==190 && IsWindowEnabled(g_applyAll));
            VERIFY(r.temperature<=65 && r.utilization<=15 && r.draw<65000);
        }
        unsigned target=verifyRecovery?190u:200u;
        VERIFY(Pcf::start(r,target));
        PowerView::guard=Pcf::poll();PowerView::render();
        bool activated=false;int ticks=0;
        while(PowerView::busy() && ticks++<80){
            Sleep(250);PowerView::tick();
            auto g=PowerView::guard;
            out<<"state="<<g.state<<" reason="<<g.reason<<" rc="<<g.rc<<" enforced="<<r.enforced<<std::endl;
            if(g.state==Pcf::Active){
                activated=r.enforced==target*1000;
                SendMessageW(g_restore,BM_CLICK,0,0);
            }
            if(r.temperature>65 || r.utilization>20 || r.draw>70000)Pcf::stop();
        }
        VERIFY(PowerView::guard.state==Pcf::Restored);
        VERIFY(activated && r.enforced==175000 && Pcf::inspect(r));
        VERIFY(IsWindowEnabled(g_applyAll));
        out<<"PCF "<<target<<", manual restore, verified 175, reapply enabled"<<std::endl;
    }
    DestroyWindow(win);UiDestroy();
    out<<"PASS"<<std::endl;
    return 0;
}

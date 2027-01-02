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
        else if(child==CpuUi::edit[0] || child==CpuUi::edit[1] || child==CpuUi::edit[2] || child==CpuUi::edit[3] || child==Perf::fields[0] || child==Perf::fields[1] ||
                child==g_wEdit || child==g_platformEdit || child==g_guardEdit[0] || child==g_guardEdit[1])
            SendMessageW(child,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT|PRF_ERASEBKGND);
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
        for(unsigned w=4;w<=251;++w)
            VERIFY(Pcf::ready(probe,w)==(w>=145 && w<=250 && w!=175 && limit!=UserPower::NA && w*1000<=limit));
    }
    for(unsigned def:{5000u,65000u,95000u,115000u,140000u,175000u,UserPower::NA}){
        for(unsigned low:{5000u,25000u,94900u,174700u}){
            auto dev=probe;dev.defaultMw=def;dev.minMw=low;dev.maxMw=175000;
            auto vals=Pcf::recommendations(dev,true);
            unsigned previous=0;
            for(auto x:vals){VERIFY(x>=low && x<=dev.maxMw && x>previous && !(x%100));previous=x;}
        }
    }
    probe.maxMw=250000;
    for(unsigned mw=4900;mw<=250100;mw+=100){
        SetWindowTextW(g_wEdit,PowerView::digits(mw).c_str());
        VERIFY(PowerView::targetMw(g_wEdit)==(mw>=5000 && mw<=250000?mw:0));
        VERIFY(Pcf::readyMw(probe,mw)==(mw>=145000 && mw<=250000 && mw!=175000));
    }
    VERIFY(!Pcf::readyMw(probe,199999) && !Pcf::readyMw(probe,~0u));
    for(auto s:{L"175.00",L"174.",L"175.a",L"250.1",L"2e2",L"199.45"}){
        SetWindowTextW(g_wEdit,s);VERIFY(!PowerView::targetMw(g_wEdit));
    }
    VERIFY(probe.eligible({UserPower::Path::NVML,200000}));
    VERIFY(!probe.eligible({UserPower::Path::NVML,201000}));
    probe.ac=false;VERIFY(!Pcf::ready(probe,250));
    probe.ac=true;probe.reasons=0x40;VERIFY(!Pcf::ready(probe,250));
    probe.reasons=0;
    { auto unknown=probe;unknown.driver=L"unknown";VERIFY(!Pcf::ready(unknown,250)); }
    out<<"PCF range, NVML separation and preflight checks OK"<<std::endl;
    for(int i=0;i<4;++i){
        SendMessageW(g_quick[i],BM_CLICK,0,0);
        VERIFY(PowerView::watts()==(Pcf::recommendations(r,false)[i]/1000));
        VERIFY(IsWindowEnabled(g_applyAll)==BOOL(Pcf::ready(r,(Pcf::recommendations(r,false)[i]/1000))));
        VERIFY(SendMessageW(g_wSlider,TBM_GETPOS,0,0)==(Pcf::recommendations(r,false)[i]/1000));
        out<<(Pcf::recommendations(r,false)[i]/1000)<<" W button enabled for apply="<<IsWindowEnabled(g_applyAll)<<std::endl;
    }
    for(unsigned w=5;w<=250;++w){
        SendMessageW(g_wSlider,TBM_SETPOS,TRUE,w);
        SendMessageW(win,WM_HSCROLL,TB_THUMBTRACK,reinterpret_cast<LPARAM>(g_wSlider));
        VERIFY(PowerView::watts()==w);
        VERIFY(IsWindowEnabled(g_applyAll)==BOOL(Pcf::ready(r,w)));
        if(w*1000>r.maxMw || w==175)VERIFY(!IsWindowEnabled(g_applyAll));
    }
    for(auto s:{L"",L"144",L"251",L"1x9",L"999"}){
        SetWindowTextW(g_wEdit,s);VERIFY(!IsWindowEnabled(g_applyAll));
    }
    SetWindowTextW(g_wEdit,L"200");VERIFY(PowerView::watts()==200);
    for(HWND h:{g_platformSlider,g_platformEdit,g_platformStep[0],g_platformStep[1],g_wEdit,g_wSlider,g_applyAll,g_restore,g_quick[0],g_quick[3]}){
        RECT b{};GetWindowRect(h,&b);VERIFY(b.right>b.left && b.bottom>b.top);
    }
    if(!apply){
        VERIFY(IsWindowEnabled(g_restore) && Studio::input(g_restore)==PowerView::restoreLabel());
        SetWindowTextW(g_guardEdit[0],L"5");
        SendMessageW(g_restore,BM_CLICK,0,0);
        VERIFY(!IsWindowEnabled(g_restore) && !g_drafts[0] && !Changes::Plan{}.power);
        VERIFY(Studio::input(g_guardEdit[0])==L"0" && PowerView::watts()==Pcf::stockW);
        {
            Cpu::sample();Sleep(1050);Cpu::sample();
            out<<"CPU monitor mW="<<Cpu::live.package<<" use="<<Cpu::live.usage<<" MHz="<<Cpu::live.mhz<<" model="<<Cpu::supported<<std::endl;
            VERIFY(mainPages[2]==3 && mainPages[3]==4 && mainPages[4]==5);
            Navigate(win,5);SendMessageW(g_nav[2],BM_CLICK,0,0);CpuUi::render();
            VERIFY(activeTab()==5);
            VERIFY(g_page==2 && !CpuUi::editing && !Changes::Plan{}.cpu);
            out<<"OMEN state="<<int(CpuUi::base.status)<<" PL4="<<CpuUi::base.cpu.peak<<" IccMax="<<CpuUi::base.cpu.amps<<std::endl;
            for(int j=0;j<4;j++){
                VERIFY(SendMessageW(CpuUi::slider[j],TBM_GETRANGEMIN,0,0)==Cpu::CpuLimits::low[j]);
                VERIFY(SendMessageW(CpuUi::slider[j],TBM_GETRANGEMAX,0,0)==Cpu::CpuLimits::high[j]);
                VERIFY(Studio::input(CpuUi::edit[j])==(CpuUi::base.clean()?std::to_wstring(CpuUi::base.cpu.at(j)):L""));
            }
            renderPreview(win,"cpu.bmp");
            {
                auto parsed=OmenCpu::parse("2027-01-02 11:22:33 GetUnleashedModePowerLimit4(), has value=291\r\n"
                    "2027-01-02 11:22:33 GetUnleashedModeIccMax(), has value=283\n");
                VERIFY(parsed.pl4==291 && parsed.icc==283);
                parsed=OmenCpu::parse("2027-01-02 11:22:33 GetUnleashedModePowerLimit4(), has value=291\r\n"
                    "2027-01-02 11:22:34 GetUnleashedModeIccMax(), has value=283\n");
                VERIFY(!parsed.pl4 && parsed.icc==283);
                VERIFY(!OmenCpu::parse("2027-01-02 11:22:33 GetUnleashedModeIccMax(), has value=283x\n").icc);
                out<<"CPU Windows settings="<<Perf::book.rows.size()<<" PL4="<<OmenCpu::current.pl4<<" IccMax="<<OmenCpu::current.icc<<std::endl;
                for(auto& item:Perf::book.rows)out<<"kind "<<int(item.kind)<<" class "<<item.cls<<" min/max/step "<<item.low<<"/"<<item.high<<"/"<<item.step<<" enum "<<item.choices.size()<<" AC/DC "<<item.values[0].available<<item.values[1].available<<std::endl;
                SendMessageW(Perf::modes[1],BM_CLICK,0,0);
                VERIFY(Perf::advanced && !IsWindowVisible(CpuUi::edit[0]) && !Changes::Plan{}.pending());
                renderPreview(win,"performance.bmp");
                auto actual=Perf::book;
                Ppm::Row sample;
                sample.kind=Ppm::MaximumState;sample.step=1;sample.high=100;
                for(auto& v:sample.values)v={99,99,99,true,true,{}};
                Perf::book.rows={sample};Perf::selected=0;Perf::fill();UiLayout(win);
                SetWindowTextW(Perf::fields[0],L"101");VERIFY(!Changes::Plan{}.ready() && g_drafts[2]);
                SetWindowTextW(Perf::fields[0],L"80");SetWindowTextW(Perf::fields[1],L"75");
                VERIFY(Changes::Plan{}.ready() && Changes::Plan{}.policy.size()==2 && Changes::Plan{}.confirmText().find(L"AC 99")!=std::wstring::npos);
                struct Fake {
                    DWORD value[2]{99,99};
                    bool switched=false,fail=false,badUndo=false;
                    bool same(){return !switched;}
                    bool read(GUID,unsigned i,DWORD& n){n=value[i];return true;}
                    bool write(Ppm::Change c,DWORD n){
                        if((fail && c.source) || (badUndo && n==99))return false;
                        value[c.source]=n;return true;
                    }
                    bool activate(){return true;}
                } fake;
                auto& catalog=Perf::book;
                auto list=catalog.changes();
                using Result=Ppm::Catalog::Result;
                fake.switched=true;VERIFY(catalog.apply(fake,list)==Result::Conflict);
                fake.switched=false;fake.value[0]=85;VERIFY(catalog.apply(fake,list)==Result::Conflict);
                fake.value[0]=99;fake.fail=true;VERIFY(catalog.apply(fake,list)==Result::Reverted && fake.value[0]==99);
                fake.badUndo=true;VERIFY(catalog.apply(fake,list)==Result::Uncertain && fake.value[0]==80);
                fake={};VERIFY(catalog.apply(fake,list)==Result::Applied && fake.value[1]==75 && !catalog.dirty());
                Perf::render();SendMessageW(Perf::undo,BM_CLICK,0,0);
                VERIFY(catalog.dirty() && catalog.changes()[0].to==99);
                SendMessageW(Perf::discard,BM_CLICK,0,0);VERIFY(!catalog.dirty());
                sample.kind=Ppm::MinimumState;catalog.rows.push_back(sample);catalog.rows.back().values[0].next=95;
                VERIFY(!catalog.valid());
                catalog.rows.back().values[0].next=50;VERIFY(catalog.valid());
                catalog.rows[0].id.Data1=2;
                VERIFY(catalog.apply(fake,catalog.changes())==Result::Conflict);
                Perf::book=actual;Perf::fill();SendMessageW(Perf::modes[0],BM_CLICK,0,0);
                VERIFY(!Perf::advanced && !Changes::Plan{}.pending());
                out<<"CPU policy staging, conflict, failure, rollback and OMEN parsing PASS"<<std::endl;
            }
            const auto old=Cpu::live;const bool supported=Cpu::supported;
            {
                using OmenPanel::Snapshot;
                using OmenPanel::Status;
                const Snapshot begin{Status::Ready,{160,160,291,283},735,{}};
                const Cpu::CpuLimits high{180,210,350,320},low{35,35,169,200};
                struct Mock {
                    Snapshot now;
                    int writes=0,clicks=0;
                    bool drift=false,stuck=false;
                    bool read(Snapshot& s){s=now;return true;}
                    bool power(){return true;}
                    void wait(){}
                    bool set(int i,unsigned n){
                        ++writes;now.cpu.at(i)=n;now.status=Status::Pending;
                        if(drift)now.aux[1]=123;
                        return now.cpu.valid();
                    }
                    bool invoke(){++clicks;if(!stuck)now.status=Status::Ready;return true;}
                } mock{begin};
                VERIFY(OmenPanel::submit(mock,begin,high)==Status::Submitted && mock.writes==4 && mock.clicks==1);
                auto prev=mock.now;
                VERIFY(OmenPanel::submit(mock,prev,low)==Status::Submitted && mock.now.cpu==low);
                mock=Mock{begin};auto one=begin.cpu;one.amps=263;
                VERIFY(OmenPanel::submit(mock,begin,one)==Status::Submitted && mock.writes==1);
                mock=Mock{begin};mock.now.status=Status::Pending;
                VERIFY(OmenPanel::submit(mock,begin,one)==Status::Conflict && mock.writes==0);
                mock=Mock{begin};mock.now.cpu.peak=290;
                VERIFY(OmenPanel::submit(mock,begin,one)==Status::Conflict && mock.writes==0);
                mock=Mock{begin};mock.drift=true;
                VERIFY(OmenPanel::submit(mock,begin,high)==Status::Partial && mock.clicks==0);
                mock=Mock{begin};mock.stuck=true;
                VERIFY(OmenPanel::submit(mock,begin,high)==Status::Unconfirmed && mock.clicks==1);
                CpuUi::base=begin;CpuUi::initial=begin.cpu;CpuUi::initialPid=begin.pid;
                CpuUi::fill(begin.cpu);
                out<<"OMEN simulated submission order, unchanged, pending, interference and timeout PASS"<<std::endl;
            }
            Cpu::supported=true;Cpu::live={};Cpu::live.usage=5;Cpu::lastTick=GetTickCount64();CpuUi::render();
            SetWindowTextW(CpuUi::edit[0],L"80");SetWindowTextW(CpuUi::edit[1],L"130");
            VERIFY(SendMessageW(CpuUi::slider[0],TBM_GETPOS,0,0)==80 && g_drafts[2]);
            auto cpuPlan=Changes::Plan{};
            VERIFY(cpuPlan.cpu && cpuPlan.ready() && cpuPlan.confirmText().find(L"160 → 80 W")!=std::wstring::npos);
            SetWindowTextW(CpuUi::edit[2],L"351");VERIFY(!Changes::Plan{}.ready());
            SetWindowTextW(CpuUi::edit[2],L"350");SetWindowTextW(CpuUi::edit[3],L"321");VERIFY(!Changes::Plan{}.ready());
            SetWindowTextW(CpuUi::edit[3],L"320");VERIFY(Changes::Plan{}.ready());
            VERIFY(Changes::Plan{}.confirmText().find(L"283 → 320 A")!=std::wstring::npos);
            VERIFY(Changes::Plan{}.confirmText().find(L"291 → 350 W")!=std::wstring::npos);
            SendMessageW(CpuUi::reset,BM_CLICK,0,0);VERIFY(!CpuUi::editing && !CpuUi::submitted);
            SetWindowTextW(CpuUi::edit[0],L"80");
            SendMessageW(CpuUi::slider[1],TBM_SETPOS,TRUE,70);
            SendMessageW(win,WM_HSCROLL,TB_THUMBTRACK,reinterpret_cast<LPARAM>(CpuUi::slider[1]));
            VERIFY(!Changes::Plan{}.ready() && CpuUi::draft().burst==70);
            SetWindowTextW(CpuUi::edit[1],L"130");Cpu::live.usage=100;VERIFY(!Changes::Plan{}.ready());
            Cpu::live.usage=9;Cpu::live.thermal=1;VERIFY(!Changes::Plan{}.ready());Cpu::live.thermal=0;
            Cpu::supported=false;VERIFY(!Changes::Plan{}.ready());
            Cpu::supported=supported;Cpu::live=old;
            SendMessageW(CpuUi::discard,BM_CLICK,0,0);
            VERIFY(!CpuUi::editing && !CpuUi::submitted && !Changes::Plan{}.pending());
            {
                auto keep=CpuUi::base;
                Cpu::supported=true;Cpu::live={};Cpu::live.usage=9;Cpu::lastTick=GetTickCount64();
                CpuUi::base={};CpuUi::base.sdk=true;CpuUi::base.status=OmenPanel::Status::Ready;
                CpuUi::direct=true;
                VERIFY(!IntelCpu::decode(0x4b000000,CpuUi::base.cpu) && !IntelCpu::decode(19,CpuUi::base.cpu));
                VERIFY(IntelCpu::decode(0x4b40a0a0,CpuUi::base.cpu));
                CpuUi::sdkInitial=CpuUi::base.cpu;
                CpuUi::fill(CpuUi::base.cpu);
                VERIFY(CpuUi::base.clean() && CpuUi::base.cpu.amps==263 && CpuUi::base.cpu.peak==0);
                VERIFY(Studio::input(CpuUi::edit[2]).empty() && !Changes::Plan{}.pending());
                renderPreview(win,"cpu-sdk.bmp");
                SetWindowTextW(CpuUi::edit[3],L"260");
                auto review=Changes::Plan{};
                VERIFY(review.ready() && review.confirmText().find(L"263 → 260 A")!=std::wstring::npos);
                VERIFY(review.confirmText().find(L"PL4")==std::wstring::npos);
                SetWindowTextW(CpuUi::edit[2],L"0");VERIFY(!Changes::Plan{}.ready());
                SetWindowTextW(CpuUi::edit[2],L"350");
                VERIFY(Changes::Plan{}.ready() && Changes::Plan{}.confirmText().find(L"— → 350 W")!=std::wstring::npos);
                SetWindowTextW(CpuUi::edit[2],L"");VERIFY(Changes::Plan{}.ready());
                CpuUi::discardEdits();VERIFY(!Changes::Plan{}.pending());
                CpuUi::last=CpuUi::base.cpu;CpuUi::submitted=true;Cpu::live.pl1=130;
                for(int j=0;j<2;j++){Cpu::lastTick++;CpuUi::watch(Cpu::live);}
                VERIFY(CpuUi::submitted);Cpu::lastTick++;CpuUi::watch(Cpu::live);
                VERIFY(!CpuUi::submitted && !CpuUi::notice.empty() && !Changes::Plan{}.pending());
                CpuUi::direct=false;CpuUi::base=keep;CpuUi::sdkInitial={};CpuUi::notice.clear();
                CpuUi::fill(keep.clean()?keep.cpu:Cpu::CpuLimits{});Cpu::supported=supported;Cpu::live=old;
                out<<"Independent SDK draft, blank PL4, confirmation, decode and conflict without rewrite PASS"<<std::endl;
            }
            Navigate(win,0);
            std::vector<BYTE> raw(44+264+316*2);
            auto store=[&](size_t at,auto v){memcpy(raw.data()+at,&v,sizeof(v));};
            store(0,0x48576953u);store(4,1u);store(12,100ll);
            store(20,44u);store(24,264u);store(28,1u);store(32,308u);store(36,316u);store(40,2u);
            memcpy(raw.data()+52,"CPU [#0]",8);
            for(int i=0;i<2;++i){
                size_t n=308+i*316;
                store(n,5u);strcpy_s(reinterpret_cast<char*>(raw.data()+n+12),128,i?"PL2 Power Limit (Dynamic)":"PL1 Power Limit (Dynamic)");
                raw[n+268]='W';store(n+284,i?130.:80.);
            }
            Cpu::Sample hw{};
            VERIFY(Cpu::parseHw(raw.data(),raw.size(),101,hw) && hw.pl1==80 && hw.pl2==130);
            VERIFY(!Cpu::parseHw(raw.data(),raw.size(),111,hw) && !Cpu::parseHw(raw.data(),raw.size()-1,101,hw));
            store(40,~0u);VERIFY(!Cpu::parseHw(raw.data(),raw.size(),101,hw));
            out<<"CPU draft, slider, limits, lock, no-write, stale and truncated sensors PASS"<<std::endl;
        }
        const auto hardware=r;
        r=probe;r.maxMw=175000;r.defaultMw=95000;r.ac=true;r.events=true;r.driver=L"621.47";
        PowerView::render();
        for(int w=315;w<=375;w++){
            SendMessageW(g_platformSlider,TBM_SETPOS,TRUE,w);
            SendMessageW(win,WM_HSCROLL,TB_THUMBTRACK,reinterpret_cast<LPARAM>(g_platformSlider));
            VERIFY(PowerView::platformMw()==unsigned(w)*1000 && !PowerView::busy());
            VERIFY(BOOL(w>315)==IsWindowEnabled(g_platformStep[0]) && BOOL(w<375)==IsWindowEnabled(g_platformStep[1]));
            VERIFY(Changes::Plan{}.platform==(w==315?0u:unsigned(w)*1000));
        }
        SetWindowTextW(g_platformEdit,L"334");
        VERIFY(SendMessageW(g_platformSlider,TBM_GETPOS,0,0)==334);
        SendMessageW(g_platformStep[1],BM_CLICK,0,0);VERIFY(PowerView::platformMw()==335000);
        SendMessageW(g_platformStep[0],BM_CLICK,0,0);VERIFY(PowerView::platformMw()==334000);
        SetWindowTextW(g_guardEdit[0],L"9");
        VERIFY(Changes::Plan{}.confirmText().find(L"9 min")!=std::wstring::npos);
        SetWindowTextW(g_guardEdit[0],L"0");
        SetWindowTextW(g_platformEdit,L"375");
        VERIFY(Changes::Plan{}.ready() && Changes::Plan{}.platform==375000 && IsWindowEnabled(g_applyAll));
        SetWindowTextW(g_wEdit,L"160");VERIFY(Changes::Plan{}.ready());
        SetWindowTextW(g_wEdit,L"225");VERIFY(!Changes::Plan{}.ready());
        VERIFY(Changes::Plan{}.blocked.find(L"175")!=std::wstring::npos);
        r.maxMw=250000;PowerView::render();
        for(auto gpu:{145000u,175000u,199900u,225000u,250000u}){
            SetWindowTextW(g_wEdit,PowerView::digits(gpu).c_str());
            const Changes::Plan combined;
            VERIFY(combined.ready() && combined.platform==375000 && combined.watts==gpu);
        }
        RECT note{},restore{};
        GetWindowRect(g_platformNote,&note);GetWindowRect(g_restore,&restore);
        VERIFY(note.bottom<=restore.top);
        renderPreview(win,"tpp-slider.bmp");
        PowerView::guard={Pcf::Active,Pcf::None,250,0,250000,225000,230000,330000,375000};
        PowerView::customSelection();
        VERIFY(!IsWindowEnabled(g_platformSlider) && !IsWindowEnabled(g_platformEdit) && !IsWindowEnabled(g_platformStep[0]));
        VERIFY(Studio::input(g_platformNote).find(L"330 / 375")!=std::wstring::npos);
        PowerView::guard={};
        r.maxMw=175000;PowerView::render();
        SetWindowTextW(g_wEdit,L"175");r.utilization=20;VERIFY(!Changes::Plan{}.ready());r.utilization=5;
        for(auto invalid:{L"376",L"314",L"0",L"",L"315.5"}){
            SetWindowTextW(g_platformEdit,invalid);VERIFY(!Changes::Plan{}.ready());
        }
        SendMessageW(g_restore,BM_CLICK,0,0);VERIFY(PowerView::platformMw()==315000 && !Changes::Plan{}.power);
        VERIFY(SendMessageW(g_platformSlider,TBM_GETPOS,0,0)==315);
        out<<"TPP slider 315-375, steps, shared timer, lower readback and session lock PASS"<<std::endl;
        out<<"Platform 375 + GPU 145 to 250, idle and range gates, manual reset PASS"<<std::endl;
        SetWindowTextW(g_wEdit,L"200");
        r=probe;r.ac=true;r.driver=L"621.47";r.reasons=0;r.hp=1;
        PowerView::render();
        VERIFY(PowerView::options.size()==6);
        SendMessageW(g_combo,CB_SETCURSEL,5,0);PowerView::selection();
        VERIFY(g_direct && !g_customView);
        SetWindowTextW(g_nvEdit,L"5.1");VERIFY(PowerView::directMw()==5100 && IsWindowEnabled(g_applyAll));
        SendMessageW(g_quick[2],BM_CLICK,0,0);VERIFY(PowerView::directMw()==Pcf::recommendations(r,true)[2]);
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
        ShowWindow(win,SW_SHOWNOACTIVATE);Navigate(win,0);
        SetWindowTextW(g_wEdit,L"175");SetWindowTextW(g_platformEdit,L"350");
        renderPreview(win,"home.bmp");
        SetWindowTextW(g_platformEdit,L"315");SetWindowTextW(g_wEdit,L"200");
        Navigate(win,5);renderPreview(win,"system.bmp");
        const auto report=PowerView::compatibility(r);
        VERIFY(IsWindowVisible(g_exportHardware) && report.find(L"8E9A103C")!=std::wstring::npos);
        VERIFY(report.find(r.adapters[0].uuid)==std::wstring::npos && report.find(r.identity)==std::wstring::npos);
        VERIFY(PowerView::writeHardware(L"hardware-test.txt",report));
        {
            const auto physical=r;
            r.host={L"Example",L"Desktop",L"1.00"};r.hp=UserPower::NA;r.hpStatus.clear();
            r.adapters={{0,L"NVIDIA GeForce RTX 4070",L"one"},{1,L"NVIDIA GeForce RTX 4070",L"two"}};
            r.identity.clear();r.gpu.clear();r.adapter=UserPower::NA;
            PowerView::render();VERIFY(g_pickGpu && IsWindowVisible(g_adapter) && !IsWindowVisible(g_subtitle));
            VERIFY(!g_customView && !g_direct && !IsWindowEnabled(g_restartNvidia) && !IsWindowEnabled(g_restart));
            r.adapter=1;r.gpu=r.adapters[1].name;r.identity=L"test/two";
            r.request=r.defaultMw=150000;r.maxMw=200000;r.minMw=75000;r.ac=r.setter=true;r.enforced=150000;
            PowerView::render();Navigate(win,0);
            VERIFY(g_direct && !g_customView && PowerView::directMw()==150000);
            VERIFY(SendMessageW(g_adapter,CB_GETCURSEL,0,0)==2 && !IsWindowVisible(g_platformEdit));
            SetWindowTextW(g_nvEdit,L"160");VERIFY(Changes::Plan{}.ready());
            renderPreview(win,"multi.bmp");
            PowerView::session.record(r,{UserPower::Path::NVML,160000});r.request=160000;
            PowerView::render();VERIFY(!IsWindowEnabled(g_adapter));PowerView::session={};
            r.adapter=0;r.identity=L"test/one";r.request=125000;PowerView::render();
            VERIFY(PowerView::directMw()==125000 && !Changes::Plan{}.power);
            r=physical;PowerView::render();SetWindowTextW(g_wEdit,L"200");
            VERIFY(!g_pickGpu && g_customView && !IsWindowVisible(g_adapter));
            out<<"Two same-name GPUs, explicit selection, pending lock, independent drafts PASS"<<std::endl;
        }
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
            for(unsigned platform:{0u,316000u,350000u,375000u})
            for(unsigned goal:{150000u,175000u,180000u,199900u,200000u,225000u,250000u}){
                r.enforced=goal;
                Pcf::View v{Pcf::Active,Pcf::None,goal/1000,0,goal,goal,goal,platform?platform:315000,platform};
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
                    if(platform){
                        bad=v;bad.total-=1000;VERIFY(!review.matches(r,bad,vf));
                        bad=v;bad.total=bad.platformTarget=360000;VERIFY(!review.matches(r,bad,vf));
                        after=r;after.host.bios=L"F.07";VERIFY(Studio::tuningBlock(after,v,vf));
                        after=r;after.temperature=81;VERIFY(review.matches(after,v,vf));
                        after.reasons=0x20;VERIFY(!review.matches(after,v,vf));
                    }
                    for(auto state:{Pcf::Returning,Pcf::Checking,Pcf::Restored,Pcf::Unverified}){
                        bad=v;bad.state=state;VERIFY(!review.matches(r,bad,vf));
                    }
                    VERIFY(!review.recheck(vf)); // no actual PCF worker is running
                }
            }
            out<<"TPP 316/350/375 clock + curve review, clamping, target and firmware changes PASS"<<std::endl;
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
            Navigate(win,3);VERIFY(Studio::page==2 && !Studio::history.empty());renderPreview(win,"monitor.bmp");
            {
                auto originalHistory=Studio::history;
                auto sample=originalHistory.back();
                Studio::history.clear();
                for(unsigned i=0;i<120;i++){
                    sample.ms=1000ULL*i;
                    sample.cpu.temp=i<40?60:90;
                    sample.cpu.package=i<40?20000:90000-i*100;
                    sample.watts=i>=70 && i<76?UserPower::NA:i<40?30000:220000+i%5*2100;
                    sample.cap=250000;sample.total=375000;
                    Studio::history.push_back(sample);
                }
                renderPreview(win,"monitor-chart.bmp");
                for(int view:{1,2,3,4,5,0}){
                    SendMessageW(Studio::controls[view>=4?46+view:56+view],BM_CLICK,0,0);
                    VERIFY(Studio::Monitor::mode==view && Studio::history.size()==120);
                    if(view==4)renderPreview(win,"monitor-values.bmp");
                    if(view==5)renderPreview(win,"monitor-policy.bmp");
                    if(view==1)renderPreview(win,"monitor-temp.bmp");
                }
                Studio::history=originalHistory;
            }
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
                {
                    const auto before=r; const auto savedGuard=PowerView::guard;
                    r=probe;r.defaultMw=95000;r.maxMw=250000;
                    VERIFY(Pcf::platformReady(r,375000,previous));
                    SetWindowTextW(g_platformEdit,L"375");
                    const Changes::Plan combo;
                    VERIFY(combo.ready() && combo.platform==375000 && combo.pcf && combo.offsets.request.SetMemory);
                    VERIFY(combo.confirmText().find(L"375 W")!=std::wstring::npos);
                    r.enforced=previous;
                    PowerView::guard={Pcf::Active,Pcf::None,210,0,previous,previous,previous,375000,375000};
                    const Changes::Plan clocks;
                    VERIFY(clocks.ready() && clocks.tuning() && !clocks.power && !clocks.platform);
                    PowerView::guard.total=350000;
                    VERIFY(!Changes::Plan{}.ready());
                    r=before;PowerView::guard=savedGuard;
                    SetWindowTextW(g_platformEdit,L"315");
                    out<<"Combined TPP + GPU + VRAM and frequency-only during a TPP session PASS"<<std::endl;
                }
                const bool combinedReady=Pcf::readyMw(r,previous) && r.temperature<85 &&
                    !Studio::tuningBlock(r,PowerView::guard,false);
                VERIFY(bool(IsWindowEnabled(g_applyAll))==combinedReady && g_drafts[1]);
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
            r.setter=r.ac=true;r.request=120000;r.minMw=5000;r.maxMw=175000;r.defaultMw=95000;
            PowerView::render();
            SendMessageW(g_combo,CB_SETCURSEL,PowerView::options.size()-1,0);PowerView::selection();
            VERIFY(g_direct);SetWindowTextW(g_nvEdit,L"110.5");
            Studio::saveOrLoad(true,capture);
            VERIFY(p.nvml() && p.curve() && p.watts==110500 && !p.minutes && !p.celsius);
            SetWindowTextW(g_nvEdit,L"100");r.minMw=115000;
            Studio::saveOrLoad(false);VERIFY(PowerView::directMw()==100000);
            r.minMw=5000;Studio::saveOrLoad(false);VERIFY(g_direct && PowerView::directMw()==110500);
            SendMessageW(g_combo,CB_SETCURSEL,0,0);PowerView::selection();
            r=savedReading;PowerView::render();
            out<<"NVML profile round trip, range mismatch and no writes PASS"<<std::endl;
            Pcf::options={15,89};
            for(unsigned goal:{150000u,199900u,225000u,250000u}){
                r.maxMw=250000;r.enforced=goal;r.utilization=100;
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
                for(unsigned tab:{0u,1u,2u,3u,4u,5u}){
                    Navigate(win,tab);VERIFY(g_page==tab);
                    VERIFY(g_curveMode && !IsWindowEnabled(g_tuneEdit[0]) && !IsWindowEnabled(g_ocSlider[0]));
                    VERIFY(bool(IsWindowVisible(g_panel))==(tab>=3 && tab<=4));
                    VERIFY(bool(IsWindowVisible(CpuUi::edit[0]))==(tab==2));
                    VERIFY(bool(IsWindowVisible(g_nav[2]))==(tab==5));
                    VERIFY(bool(IsWindowVisible(Studio::controls[50]))==(tab==3));
                    VERIFY(bool(IsWindowVisible(Studio::controls[60]))==(tab==4));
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
            out<<"Five tabs, nested CPU, six monitor views, shared drafts, guards, invalid edits, draft retention and 100/125/150/200% DPI PASS"<<std::endl;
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
        VERIFY(!Changes::Plan{}.power && PowerView::watts()==Pcf::stockW);
        out<<"PCF "<<target<<", manual restore, verified baseline, stale request cleared"<<std::endl;
    }
    DestroyWindow(win);UiDestroy();
    out<<"PASS"<<std::endl;
    return 0;
}

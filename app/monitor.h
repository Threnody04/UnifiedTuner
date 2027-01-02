#pragma once
// Included in Studio. Display snapshots only. Do not connect to tuning services on a timer.
namespace Monitor {
static int mode=0;
constexpr int firstButton=56,detailsButton=50,snapshotButton=51;
static Ppm::Catalog policy;
static void readPolicy(){if(!policy.load())policy={};}
constexpr COLORREF blue=RGB(122,188,255),violet=RGB(205,165,255);
static const wchar_t* title(int view){
    switch(view){
    case 0:return txt(L"功耗",L"Power");
    case 1:return txt(L"温度",L"Temperature");
    case 2:return txt(L"频率",L"Clocks");
    case 3:return txt(L"利用率",L"Usage");
    case 4:return txt(L"全部读数",L"All readings");
    default:return txt(L"配置快照",L"Settings");
    }
}
static void select(int view){
    mode=view;
    for(int i=0;i<4;++i)UiSelected(controls[firstButton+i],i==view);
    UiSelected(controls[detailsButton],view==4);
    UiSelected(controls[snapshotButton],view==5);
    if(view==5)readPolicy();
    InvalidateRect(win,nullptr,FALSE);
}
struct Series {
    const wchar_t* name;
    COLORREF ink;
    unsigned (*read)(const Frame&);
};
static unsigned scale(unsigned peak,int view){
    if(view==3)return 100;
    if(view==1)return peak>100?((peak+19)/20)*20:100;
    const unsigned step=view==0?(peak<=80000?20000:peak<=240000?40000:100000):peak<=4000?1000:2000;
    return (peak/step+(peak%step!=0 || !peak))*step;
}
static void paint(HDC dc){
    auto label=[&](int x,int y,int width,const wstring& value,COLORREF color,UINT align=DT_LEFT,HFONT font=nullptr){
        RECT area{UiScale(x),UiScale(y),UiScale(x+width),UiScale(y+22)};
        SetTextColor(dc,color);
        SelectObject(dc,font?font:g_uiCaptionFont);
        DrawTextW(dc,value.c_str(),int(value.size()),&area,align|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    };
    auto tile=[&](int x,int y,int width,int height){
        SelectObject(dc,GetStockObject(NULL_PEN));SelectObject(dc,g_uiCardInset);
        RoundRect(dc,UiScale(x),UiScale(y),UiScale(x+width),UiScale(y+height),UiScale(14),UiScale(14));
    };
    auto line=[&](int x,int y,int x2,int y2,COLORREF color){
        SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,color);
        MoveToEx(dc,UiScale(x),UiScale(y),nullptr);LineTo(dc,UiScale(x2),UiScale(y2));
    };
    auto dot=[&](int x,int y,COLORREF color){
        SelectObject(dc,GetStockObject(NULL_PEN));SelectObject(dc,GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc,color);Ellipse(dc,UiScale(x-3),UiScale(y-3),UiScale(x+3),UiScale(y+3));
    };
    if(history.empty()){
        label(20,210,760,txt(L"等待下一次采样…",L"Waiting for samples…"),kUiTextDim,DT_CENTER);
        return;
    }
    const auto& f=history.back();
    const auto& c=f.cpu;
    const bool all=mode>=4;
    if(!all){
        const Series power[]={
            {L"GPU",kUiAccent,[](const Frame& a){return a.watts;}},
            {L"CPU",blue,[](const Frame& a){return a.cpu.package;}},
            {txt(L"合计 ≈",L"Sum ≈"),violet,[](const Frame& a){return a.cpu.sum(a.watts);}},
            {txt(L"GPU 上限",L"GPU cap"),kUiWarning,[](const Frame& a){return a.cap;}}};
        const Series temps[]={{L"GPU",kUiAccent,[](const Frame& a){return a.temp;}},
            {L"CPU",blue,[](const Frame& a){return a.cpu.temp;}}};
        const Series clocks[]={{L"GPU",kUiAccent,[](const Frame& a){return a.core;}},
            {L"CPU",blue,[](const Frame& a){return a.cpu.mhz;}},
            {txt(L"显存",L"VRAM"),violet,[](const Frame& a){return a.mem;}}};
        const Series usage[]={{L"GPU",kUiAccent,[](const Frame& a){return a.busyPct;}},
            {L"CPU",blue,[](const Frame& a){return a.cpu.usage;}},
            {txt(L"CPU 节流",L"Throttle"),kUiWarning,[](const Frame& a){return a.cpu.throttle;}}};
        const Series* curves=mode==0?power:mode==1?temps:mode==2?clocks:usage;
        const int count=mode==0?4:mode==1?2:3;
        const wchar_t* unit=mode==0?L" W":mode==1?L" °C":mode==2?L" MHz":L"%";
        const size_t start=history.size()>120?history.size()-120:0;
        const auto span=(std::max)(10000ULL,f.ms-history[start].ms);
        unsigned peak=0;
        bool any=false;
        for(int j=0;j<count;++j){
            const auto& series=curves[j];
            int x=22+j*760/count;
            dot(x,62,series.ink);
            label(x+10,51,80,series.name,kUiTextDim);
            unsigned current=series.read(f);
            label(x+72,51,760/count-88,mode?num(current,unit):CpuUi::watts(current),series.ink,DT_RIGHT,g_uiStateFont);
            for(size_t i=start;i<history.size();++i){
                unsigned n=series.read(history[i]);
                if(n!=NA){peak=(std::max)(peak,n);any=true;}
            }
        }
        tile(12,82,776,173);
        constexpr int left=70,right=758,top=100,bottom=224;
        const auto maximum=scale(peak,mode);
        for(int i=0;i<=4;++i){
            int y=bottom-(bottom-top)*i/4;
            line(left,y,right,y,kUiBorderSoft);
            label(16,y-11,45,to_wstring(maximum/(mode?4:4000)*i),kUiTextDim,DT_RIGHT);
            int x=left+(right-left)*i/4;
            if(i<4)line(x,top,x,bottom,kUiBorderSoft);
            label(x-29,228,58,i==4?txt(L"现在",L"Now"):L"−"+to_wstring((span*(4-i)+2000)/4000)+L" s",kUiTextMuted,DT_CENTER);
        }
        if(!any)label(left,151,right-left,txt(L"暂无可用传感器数据",L"No sensor data available"),kUiTextDim,DT_CENTER);
        for(int j=count-1;j>=0;--j){
            const auto& s=curves[j];
            HPEN pen=CreatePen(PS_SOLID,(std::max)(1,UiScale(2)),s.ink);
            auto old=SelectObject(dc,pen);
            bool previous=false;
            int x=0,y=0;
            for(size_t i=start;i<history.size();++i){
                const auto value=s.read(history[i]);
                if(value==NA){previous=false;continue;}
                x=right-int((f.ms-history[i].ms)*(right-left)/span);
                y=bottom-int((bottom-top)*static_cast<double>(value)/maximum+0.5);
                if(previous && history[i].ms-history[i-1].ms<=3000)LineTo(dc,UiScale(x),UiScale(y));
                else{
                    MoveToEx(dc,UiScale(x),UiScale(y),nullptr);
                    LineTo(dc,UiScale(x)+1,UiScale(y));
                }
                previous=true;
            }
            SelectObject(dc,old);DeleteObject(pen);
            if(previous)dot(x,y,s.ink);
        }
    }
    const int top=all?54:264;
    const int stride=all?21:22;
    const auto w=CpuUi::watts;
    auto heading=[&](int col,const wchar_t* name,COLORREF tint){
        const int x=12+262*col;
        tile(x,top,252,419-top);
        dot(x+16,top+17,tint);label(x+26,top+6,210,name,tint,DT_LEFT,g_uiFont);
        line(x+12,top+33,x+240,top+33,kUiBorderSoft);
    };
    auto row=[&](int col,int i,const wchar_t* key,const wstring& value,COLORREF ink=kUiText){
        int x=25+262*col,y=top+37+stride*i;
        int split=(col==0 && i==0)?91:(col==1 && i==14)?111:119;
        label(x,y,split,key,kUiTextDim);
        label(x+split,y,226-split,value,value==L"—"?kUiTextMuted:ink,DT_RIGHT);
    };
    auto flag=[&](int col,int i,const wchar_t* key,unsigned value){
        row(col,i,key,CpuUi::flags(value),value==1?kUiWarning:kUiText);
    };
    auto pair=[&](unsigned a,unsigned b,const wchar_t* unit){
        return num(a)+L" / "+num(b)+(a==NA && b==NA?L"":unit);
    };
    if(mode==5){
        label(18,425,760,txt(L"核心与显存为偏移值     ·     最高频率为 0 时，此项不限制频率",L"Core and VRAM show offsets. A maximum frequency of 0 leaves this policy uncapped."),kUiTextDim);
        const auto& gpu=g_tuner;
        auto offset=[](bool ok,LONG n,const wchar_t* unit)->wstring{
            return ok?(n>0?L"+":L"")+to_wstring(n)+unit:L"—";
        };
        heading(0,txt(L"GPU  ·  上次读取",L"GPU  ·  Last read"),kUiAccent);
        row(0,0,txt(L"核心偏移",L"Core offset"),offset(gpu.CoreMHz.Supported,gpu.CoreMHz.Current,L" MHz"));
        row(0,1,txt(L"显存偏移",L"VRAM offset"),offset(gpu.MemoryMHz.Supported,gpu.MemoryMHz.Current,L" MHz"));
        row(0,2,txt(L"XBAR 偏移",L"XBAR offset"),offset(gpu.XbarWritable,gpu.XbarMHz,L" MHz"));
        row(0,3,txt(L"XBAR 频率",L"XBAR clock"),gpu.XbarPhysicalMHz>0?to_wstring(gpu.XbarPhysicalMHz)+L" MHz":L"—");
        row(0,4,L"MSVDD",offset(gpu.MsvddWritable,gpu.MsvddMv,L" mV"));
        row(0,5,L"NVVDD",offset(gpu.NvvddMv.Supported,gpu.NvvddMv.Current,L" mV"));
        std::wostringstream ratio;ratio<<std::fixed<<std::setprecision(4)<<gpu.GpcXbarRatio;
        row(0,6,L"GPC / XBAR",gpu.RatioWritable?ratio.str():L"—");
        row(0,7,txt(L"HP 档位",L"HP profile"),live.hp==NA?L"—":PowerView::title(live.current(UserPower::Path::HP)));
        row(0,8,txt(L"NVML 直写上限",L"NVML ceiling"),live.hasNvmlRange()?w((std::min)(live.maxMw,live.nvmlCeilingMw())):L"—");
        label(25,top+37+10*stride,222,txt(L"活动电源计划",L"Active power plan"),blue);
        label(25,top+37+11*stride,222,policy.scheme.empty()?L"—":policy.scheme,kUiText);
        label(25,top+37+13*stride,222,txt(L"当前供电",L"Power source"),violet);
        label(25,top+37+14*stride,222,live.ac?txt(L"交流电",L"AC"):txt(L"电池或未知",L"Battery or unknown"),kUiText);
        tile(274,top,514,419-top);
        label(288,top+6,223,txt(L"Windows  ·  性能策略",L"Windows  ·  CPU policies"),blue,DT_LEFT,g_uiFont);
        label(515,top+6,118,txt(L"插电",L"AC"),blue,DT_RIGHT,g_uiFont);
        label(642,top+6,132,txt(L"电池",L"Battery"),blue,DT_RIGHT,g_uiFont);
        line(286,top+33,776,top+33,kUiBorderSoft);
        if(policy.rows.empty())label(288,top+50,458,txt(L"未读取到处理器性能策略",L"No processor policies available"),kUiTextDim);
        int i=0;
        for(const auto& item:policy.rows){
            const int y=top+37+stride*i++;
            label(288,y,223,Perf::name(item),kUiTextDim);
            for(int j=0;j<2;++j){
                const auto& v=item.values[j];
                const bool unlimited=item.kind==Ppm::MaximumMHz && !v.current;
                label(j?642:515,y,j?132:118,!v.available?L"—":unlimited?txt(L"0 · 不限制",L"0 · No limit"):item.format(v.current),kUiText,DT_RIGHT);
            }
        }
        return;
    }
    heading(0,txt(L"GPU  ·  显卡",L"GPU"),kUiAccent);
    heading(1,txt(L"CPU  ·  处理器",L"CPU"),blue);
    heading(2,txt(L"平台与预算",L"Platform & limits"),violet);
    row(0,0,txt(L"功耗 / 上限",L"Draw / limit"),w(f.watts)+L" / "+w(f.cap));
    row(0,1,txt(L"温度 / 利用率",L"Temp / load"),num(f.temp,L" °C")+L" / "+num(f.busyPct,L"%"));
    row(0,2,txt(L"核心频率",L"Core clock"),num(f.core,L" MHz"));
    row(0,3,txt(L"显存频率",L"VRAM clock"),num(f.mem,L" MHz"));
    row(0,4,txt(L"风扇",L"Fan"),num(f.fan,L"%"));
    row(1,0,txt(L"封装功耗",L"Package"),w(c.package));
    row(1,1,txt(L"温度 / 利用率",L"Temp / load"),num(c.temp,L" °C")+L" / "+num(c.usage,L"%"));
    row(1,2,txt(L"系统频率",L"OS clock"),num(c.mhz,L" MHz"));
    row(1,3,txt(L"动态 PL1 / PL2",L"Live PL1 / PL2"),pair(c.pl1,c.pl2,L" W"));
    row(1,4,txt(L"热限频 / 节流",L"Thermal / throttle"),CpuUi::flags(c.thermal)+L" / "+num(c.throttle,L"%"),
        c.thermal==1 || (c.throttle!=NA && c.throttle)?kUiWarning:kUiText);
    row(2,0,txt(L"CPU + GPU 估算",L"CPU + GPU est."),w(c.sum(f.watts)));
    row(2,1,txt(L"TPP 预算",L"TPP budget"),w(f.total));
    row(2,2,txt(L"PCF 上限",L"PCF limit"),w(f.pcf));
    row(2,3,txt(L"F7 运行值",L"F7 runtime"),w(f.f7));
    row(2,4,txt(L"NVML 请求",L"NVML request"),w(f.request));
    unsigned n=0,high=0;unsigned long long sum=0;
    for(const auto& sample:history)if(sample.watts!=NA){
        ++n;sum+=sample.watts;high=(std::max)(high,sample.watts);
    }
    if(all){
        row(0,5,txt(L"平均功耗",L"Mean draw"),w(n?unsigned(sum/n):NA));
        row(0,6,txt(L"峰值功耗",L"Peak draw"),w(n?high:NA));
        row(0,7,txt(L"驱动最小值",L"Driver minimum"),w(live.minMw));
        row(0,8,txt(L"驱动默认值",L"Driver default"),w(live.defaultMw));
        row(0,9,txt(L"驱动最大值",L"Driver maximum"),w(live.maxMw));
        auto event=[](unsigned mask){return live.events?unsigned((live.reasons&mask)!=0):NA;};
        flag(0,10,txt(L"功耗限制",L"Power limit"),event(4));
        flag(0,11,txt(L"温度限制",L"Thermal limit"),event(0x60));
        flag(0,12,txt(L"外部制动",L"Power brake"),event(0x80));
        flag(0,13,txt(L"硬件降速",L"HW slowdown"),event(8));
        row(0,14,txt(L"GPU 有效样本",L"GPU samples"),to_wstring(n));
        flag(1,5,txt(L"功耗限制",L"Power limit"),c.power);
        flag(1,6,L"EDP",c.edp);
        row(1,7,txt(L"封装峰值",L"Package peak"),w(Cpu::peak?Cpu::peak:NA));
        const auto& base=CpuUi::base;
        label(287,top+37+8*stride,222,wstring(base.sdk?L"XTU":L"OMEN")+txt(L"  ·  配置快照",L"  ·  Settings"),blue);
        for(int i=0;i<4;++i){
            auto value=base.clean()?base.cpu.at(i):0;
            row(1,9+i,CpuUi::names[i],num(value?value:NA,i==3?L" A":L" W"));
        }
        row(1,13,txt(L"请求 PL1 / PL2",L"Sent PL1 / PL2"),pair(f.asked1,f.asked2,L" W"));
        row(1,14,txt(L"请求 PL4 / 电流",L"Sent PL4 / Icc"),num(f.asked4,L" W")+L" / "+num(f.askedIcc,L" A"));
        row(2,5,txt(L"GPU 目标",L"GPU target"),w(f.goal));
        row(2,6,txt(L"TPP 目标",L"TPP target"),w(guard.state==Pcf::Active && guard.platformTarget?guard.platformTarget:NA));
        row(2,7,txt(L"帧率",L"Frame rate"),num(f.fps,L" FPS"));
        row(2,8,txt(L"帧时间",L"Frame time"),num(f.frameUs,L" µs"));
        label(549,top+37+9*stride,222,txt(L"OMEN  ·  保存值",L"OMEN  ·  Saved profile"),violet);
        const auto& o=OmenCpu::current;
        row(2,10,L"PL4",num(o.pl4?o.pl4:NA,L" W"));
        row(2,11,L"IccMax",num(o.icc?o.icc:NA,L" A"));
        label(549,top+37+12*stride,222,o.stamp.empty()?L"—":o.stamp,kUiTextDim);
        label(549,top+37+13*stride,222,txt(L"CPU 数据源",L"CPU sensors"),violet);
        label(549,top+37+14*stride,222,wstring(c.rapl?L"RAPL":L"Windows")+(c.hw?L"  /  HWiNFO":L"")+(c.aida?L"  /  AIDA64":L""),kUiText);
    }
    label(18,425,514,txt(L"GPU 样本  ",L"GPU samples  ")+to_wstring(n)+txt(L"     平均  ",L"     Mean  ")+w(n?unsigned(sum/n):NA)+
        txt(L"     峰值  ",L"     Peak  ")+w(n?high:NA),kUiTextDim);
    label(529,425,250,L"FPS  "+num(f.fps)+L"     "+txt(L"帧时间  ",L"Frame  ")+num(f.frameUs,L" µs"),kUiTextDim,DT_RIGHT);
}
}

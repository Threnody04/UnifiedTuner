// One short matched workload, using the application worker unchanged.
#define TPP_LOAD_COMPARISON
#define wmain idle_entry
#include "tpp-350.cpp"
#undef wmain
#include <wrl/client.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <thread>
#include <atomic>
#pragma comment(lib,"d3d11.lib")
#pragma comment(lib,"dxgi.lib")
#pragma comment(lib,"d3dcompiler.lib")
using Microsoft::WRL::ComPtr;
namespace {
struct Workload {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11ComputeShader> cs;
    ComPtr<ID3D11UnorderedAccessView> view;
    ComPtr<ID3D11Query> complete[2];
    unsigned submitted=0;
    bool init(){
        ComPtr<IDXGIFactory1> factory;
        if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))return false;
        ComPtr<IDXGIAdapter1> card;
        for(UINT i=0;;++i){
            if(FAILED(factory->EnumAdapters1(i,card.ReleaseAndGetAddressOf())))return false;
            DXGI_ADAPTER_DESC1 info{};
            if(SUCCEEDED(card->GetDesc1(&info)) && info.VendorId==0x10de &&
                wcsstr(info.Description,L"RTX 5090 Laptop"))break;
        }
        if(FAILED(D3D11CreateDevice(card.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,0,nullptr,0,
            D3D11_SDK_VERSION,&dev,nullptr,&ctx)))return false;
        static const char src[]=R"(
            RWStructuredBuffer<float4> outputData:register(u0);
            [numthreads(128,1,1)]
            void main(uint3 tid:SV_DispatchThreadID){
                float4 x=frac(float4(.001,.003,.005,.007)*tid.x);
                [loop] for(uint i=0;i<256;i++)x=frac(x.wxyz*1.093+x*0.937+0.017);
                outputData[tid.x]=x;
            })";
        ComPtr<ID3DBlob> blob;
        if(FAILED(D3DCompile(src,sizeof(src)-1,nullptr,nullptr,nullptr,"main","cs_5_0",0,0,&blob,nullptr)) ||
            FAILED(dev->CreateComputeShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,&cs)))return false;
        D3D11_BUFFER_DESC bd{};bd.ByteWidth=16*128*2048;bd.StructureByteStride=16;
        bd.BindFlags=D3D11_BIND_UNORDERED_ACCESS;bd.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        ComPtr<ID3D11Buffer> buf;
        D3D11_QUERY_DESC q{D3D11_QUERY_EVENT,0};
        if(FAILED(dev->CreateBuffer(&bd,nullptr,&buf)) || FAILED(dev->CreateUnorderedAccessView(buf.Get(),nullptr,&view)) ||
            FAILED(dev->CreateQuery(&q,&complete[0])) || FAILED(dev->CreateQuery(&q,&complete[1])))return false;
        ctx->CSSetShader(cs.Get(),nullptr,0);
        ctx->CSSetUnorderedAccessViews(0,1,view.GetAddressOf(),nullptr);
        return true;
    }
    bool batch(){
        // Two bounded batches in flight, keeping the GPU fed while the CPU reads telemetry.
        for(int j=0;j<48;j++)ctx->Dispatch(2048,1,1);
        ctx->End(complete[submitted%2].Get());ctx->Flush();
        if(++submitted==1)return true;
        const auto start=GetTickCount64();
        HRESULT h=S_FALSE;
        do{h=ctx->GetData(complete[submitted%2].Get(),nullptr,0,0);if(h==S_OK)return true;YieldProcessor();}
        while(h==S_FALSE && GetTickCount64()-start<150);
        return false;
    }
};
struct CpuJobs {
    std::atomic<bool> stop{false};
    std::thread jobs[4];
    CpuJobs(){
        const auto end=GetTickCount64()+5100;
        for(auto& job:jobs)job=std::thread([this,end]{
            SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
            double x=0.4;
            while(!stop.load() && GetTickCount64()<end){
                for(int i=0;i<4096;++i)x=3.83*x*(1-x);
                volatile double sink=x;(void)sink;
            }
        });
    }
    ~CpuJobs(){stop=true;for(auto& job:jobs)if(job.joinable())job.join();}
};
int compareLoad(bool raised){
    Handle ui{CreateMutexW(nullptr,TRUE,L"Local\\NvpwrControl4MainWindow")};
    if(!ui.h || GetLastError()==ERROR_ALREADY_EXISTS)return 30;
    Workload load;
    if(!load.init())return 31;
    Reading r=UserPower::Probe();
    Device d;Pcf::Watch watch;
    if(!machine(r) || !d.init(false) || !watch.init() || !Pcf::platformSupply())return 32;
    std::ofstream log(raised?"load350.csv":"load315.csv");
    log<<"phase,ms,tppMw,pcfMw,f7Mw,enforcedMw,gpuMw,gpuPct,cpuPct,tempC,flags,ac,batteryOK,clear,state,reason,rc,batches"<<std::endl;
    Cpu cpu;cpu.load();auto start=GetTickCount64();
    Pcf::View v{};
    unsigned batches=0;
    auto sample=[&](const char* phase,unsigned target,bool light){
        UserPower::Sample(r);
        Sample s;const bool read=s.read(d);
        const unsigned usage=cpu.load();
        bool supply=Pcf::platformSupply(),clear=WaitForSingleObject(watch.signal.h,0)==WAIT_TIMEOUT;
        log<<phase<<','<<GetTickCount64()-start<<','<<s.tpp<<','<<s.max<<','<<s.f7<<','<<r.enforced<<','<<r.draw
            <<','<<r.utilization<<','<<usage<<','<<r.temperature<<','<<r.reasons<<','<<r.ac<<','<<supply<<','<<clear
            <<','<<v.state<<','<<v.reason<<','<<v.rc<<','<<batches<<std::endl;
        return log && read && s.policy(target,r) && UserPower::sameLimits(r) && supply && clear &&
            r.ac && r.events && !(r.reasons&0xe8ull) && r.temperature>0 && r.temperature<78 && r.draw>0 &&
            r.draw<=180000 && r.utilization<=100 && (!light || idle(r,usage));
    };
    for(int i=0;i<5;i++){Sleep(300);if(!sample("before",original,true))return 33;}
    Backup backup;
    if(raised){
        if(!backup.start(r) || !d.matches(stock))return 34;
        Handle mark{CreateFileW(L"load.lock",GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr)};
        if(mark.h==INVALID_HANDLE_VALUE)return 35;
        InterlockedExchange(&backup.c->armed,1);
        if(!Pcf::startMw(r,stock,trial)){backup.join(true);return 36;}
        const auto began=GetTickCount64();
        while(GetTickCount64()-began<6000){
            Sleep(100);v=Pcf::poll();
            if(v.state!=Pcf::Checking)break;
        }
        if(v.state==Pcf::Rejected)InterlockedExchange(&backup.c->rejected,1);
    }
    if(!raised)Sleep(300); // Keep a nonzero CPU counter interval after the last baseline sample.
    const auto expected=raised?trial:original;
    bool ok=(!raised || (v.state==Pcf::Active && backup.alive())) && sample("start",expected,true);
    unsigned high=0;
    if(ok){
        CpuJobs jobs;
        const auto began=GetTickCount64();auto next=began+250;
        while(GetTickCount64()-began<5000){
            if(!load.batch()){ok=false;break;}
            ++batches;
            if(GetTickCount64()<next)continue;
            next=GetTickCount64()+250;
            if(raised)v=Pcf::poll();
            if(!sample("load",expected,false) || (raised && (v.state!=Pcf::Active || !backup.alive()))){ok=false;break;}
            if(r.utilization>=85 && r.draw>=90000)++high;
        }
    }
    if(raised){
        Pcf::stop();Pcf::close();v=Pcf::poll();
        if(v.state!=Pcf::Restored || v.reason!=Pcf::Manual || v.rc)ok=false;
    }
    int good=0;
    for(int i=0;i<8 && good<3;++i){Sleep(250);good=sample("after",original,false)?good+1:0;}
    const auto monitor=raised?backup.join(good==3):0;
    std::ofstream result(raised?"load350.txt":"load315.txt");
    result<<"ok="<<ok<<" high="<<high<<" restored="<<good<<" monitor="<<monitor<<" state="<<v.state<<" reason="<<v.reason<<" rc="<<v.rc<<std::endl;
    return ok && high>=6 && good==3 && !monitor?0:37;
}
}
int wmain(int argc,wchar_t** argv){
    if(argc==3 && !wcscmp(argv[1],L"--pcf-session"))return Pcf::child((std::wstring(argv[1])+L" "+argv[2]).c_str());
    if(argc==2 && !wcscmp(argv[1],L"--load-315"))return compareLoad(false);
    if(argc==2 && !wcscmp(argv[1],L"--load-350"))return compareLoad(true);
    return idle_entry(argc,argv);
}
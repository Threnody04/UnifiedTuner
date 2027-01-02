#pragma once
#include <shellapi.h>
#include <string>
namespace OmenCpu {
struct Profile { std::wstring stamp; unsigned pl4=0,icc=0; };
inline Profile current;
inline bool present=false;
// A saved OMEN profile is display-only. Never combine values from different timestamps.
inline Profile parse(const std::string& data){
    Profile p;
    auto get=[&](const char* key,unsigned& out){
        auto pos=data.rfind(key);
        if(pos==std::string::npos)return;
        const auto start=data.rfind('\n',pos)+1;
        if(pos-start<19 || pos-start>512)return;
        std::wstring stamp;
        for(size_t i=0;i<19;i++){
            char c=data[start+i],format="0000-00-00 00:00:00"[i];
            if(format=='0'?(c<'0'||c>'9'):c!=format)return;
            stamp+=wchar_t(c);
        }
        pos+=strlen(key);
        unsigned n=0;
        while(pos<data.size() && data[pos]>='0' && data[pos]<='9'){
            n=n*10+data[pos++]-'0';if(n>999)return;
        }
        if(!n || pos>=data.size() || (data[pos]!='\r' && data[pos]!='\n') || stamp<p.stamp)return;
        if(stamp>p.stamp){p={};p.stamp=stamp;}
        out=n;
    };
    get("GetUnleashedModePowerLimit4(), has value=",p.pl4);
    get("GetUnleashedModeIccMax(), has value=",p.icc);
    return p;
}
inline void read(){
    current={};present=false;
    wchar_t path[1024]{};
    DWORD len=GetEnvironmentVariableW(L"LOCALAPPDATA",path,1024);
    if(!len || len>=1024)return;
    const std::wstring root=std::wstring(path)+L"\\Packages\\AD2F1837.OMENCommandCenter_v10z8vjag6ke6\\";
    if(GetFileAttributesW(root.c_str())==INVALID_FILE_ATTRIBUTES)return;
    present=true;
    const auto dir=root+L"LocalCache\\Local\\HPOMEN\\";
    WIN32_FIND_DATAW info{};
    HANDLE files=FindFirstFileW((dir+L"HPOMENBG*.log").c_str(),&info);
    if(files==INVALID_HANDLE_VALUE)return;
    FILETIME last{};std::wstring file;
    do{
        if(!(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) &&
           CompareFileTime(&info.ftLastWriteTime,&last)>0){last=info.ftLastWriteTime;file=dir+info.cFileName;}
    }while(FindNextFileW(files,&info));
    FindClose(files);
    if(file.empty())return;
    HANDLE f=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(f==INVALID_HANDLE_VALUE)return;
    LARGE_INTEGER size{},at{};
    if(GetFileType(f)==FILE_TYPE_DISK && GetFileSizeEx(f,&size) && size.QuadPart>0){
        DWORD length=DWORD((std::min)(size.QuadPart,4194304LL)),got=0;
        at.QuadPart=size.QuadPart-length;
        std::string buffer(length,'\0');
        if(SetFilePointerEx(f,at,nullptr,FILE_BEGIN) && ReadFile(f,buffer.data(),length,&got,nullptr)){
            buffer.resize(got);current=parse(buffer);
        }
    }
    CloseHandle(f);
}
inline void open(HWND owner){
    wchar_t path[MAX_PATH]{};
    auto n=GetWindowsDirectoryW(path,MAX_PATH);
    if(!n || n>=MAX_PATH || INT_PTR(ShellExecuteW(owner,L"open",(std::wstring(path)+L"\\explorer.exe").c_str(),
        L"shell:AppsFolder\\AD2F1837.OMENCommandCenter_v10z8vjag6ke6!AD2F1837.OMENCommandCenter",nullptr,SW_SHOWNORMAL))<=32)
        MessageBoxW(owner,UiIsChinese()?L"无法打开 OMEN，请从开始菜单启动。":L"Open OMEN from Start.",L"Unified Tuner",MB_ICONWARNING);
}
}

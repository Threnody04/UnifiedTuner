#pragma once
#include <powrprof.h>
#include <string>
#include <vector>
#include <algorithm>
#pragma comment(lib,"PowrProf.lib")
namespace Ppm {
using std::wstring;
using std::to_wstring;
constexpr GUID group={0x54533251,0x82be,0x4824,{0x96,0xc1,0x47,0xb6,0x0b,0x74,0x0d,0x00}};
struct Value {
    DWORD original=0,current=0,next=0;
    bool available=false,valid=true;
    wstring invalidInput;
    bool dirty()const{return available && (!valid || current!=next);}
};
enum Kind { Boost, BoostPolicy, MaximumMHz, MinimumState, MaximumState, Preference, Unknown };
inline Kind classify(GUID id,int& cls){
    constexpr const wchar_t* bases[]={
        L"{be337238-0d82-4146-a960-4f3749d470c7}",L"{45bcc044-d885-43e2-8605-ee0ec6e96b59}",
        L"{75b0ae3f-bce0-45a7-8c89-c9611c25e100}",L"{893dee8e-2bef-41e0-89c6-b55d0929964c}",
        L"{bc5038f7-23e0-4960-96da-33abaf5935ec}",L"{36687f9e-e3a5-4dbf-b1dc-15eb381c6863}"};
    for(int i=Boost;i<Unknown;++i){
        GUID expected{};
        if(FAILED(CLSIDFromString(bases[i],&expected)))continue;
        for(int n=0;n<(i<MaximumMHz?1:3);++n,++expected.Data4[7]){
            if(IsEqualGUID(id,expected)){cls=n;return Kind(i);}
        }
    }
    return Unknown;
}
struct Row {
    Kind kind=Unknown;
    int cls=0;
    GUID id{};
    wstring unit;
    std::vector<wstring> choices;
    DWORD low=0,high=0,step=0;
    Value values[2]{};
    bool accepts(DWORD n)const{
        if(!choices.empty())return n<choices.size() && !choices[n].empty();
        return step && n>=low && n<=high && (n-low)%step==0;
    }
    bool dirty()const{return values[0].dirty() || values[1].dirty();}
    wstring format(DWORD n)const{
        return n<choices.size() && !choices[n].empty()?choices[n]:to_wstring(n)+unit;
    }
};
struct Change {
    GUID id;unsigned source;DWORD from,to;
    bool operator==(const Change& other)const{
        return IsEqualGUID(id,other.id) && source==other.source && from==other.from && to==other.to;
    }
};
using Changes=std::vector<Change>;
inline bool active(GUID& id){
    GUID* p=nullptr;
    if(PowerGetActiveScheme(nullptr,&p) || !p)return false;
    id=*p;LocalFree(p);return true;
}
struct Windows {
    GUID plan{};
    bool same()const{GUID id{};return active(id) && IsEqualGUID(id,plan);}
    bool read(const GUID& id,unsigned source,DWORD& n)const{
        return (source?PowerReadDCValueIndex:PowerReadACValueIndex)(nullptr,&plan,&group,&id,&n)==ERROR_SUCCESS;
    }
    bool write(const Change& c,DWORD n)const{
        return (c.source?PowerWriteDCValueIndex:PowerWriteACValueIndex)(nullptr,&plan,&group,&c.id,n)==ERROR_SUCCESS;
    }
    bool activate()const{return same() && PowerSetActiveScheme(nullptr,&plan)==ERROR_SUCCESS;}
};
template<class Read> wstring title(Read read){
    wchar_t buf[2048]{};DWORD n=sizeof(buf);
    if(read(reinterpret_cast<UCHAR*>(buf),&n)!=ERROR_SUCCESS || n>sizeof(buf))return {};
    buf[2047]=0;return buf;
}
inline bool parse(const wstring& text,DWORD& out){
    if(text.empty() || text.size()>10)return false;
    unsigned long long n=0;
    for(auto c:text){
        if(c<L'0' || c>L'9')return false;
        n=n*10+(c-L'0');
        if(n>MAXDWORD)return false;
    }
    out=DWORD(n);return true;
}
struct Catalog {
    Windows os;
    wstring scheme;
    std::vector<Row> rows;
    bool load(){
        GUID id{};
        if(!active(id))return false;
        Windows reader{id};
        std::vector<Row> result;
        for(ULONG i=0;i<1024;++i){
            Row row;
            DWORD size=sizeof(GUID);
            auto rc=PowerEnumerate(nullptr,&id,&group,ACCESS_INDIVIDUAL_SETTING,i,reinterpret_cast<UCHAR*>(&row.id),&size);
            if(rc==ERROR_NO_MORE_ITEMS)break;
            if(rc || size!=sizeof(GUID))return false;
            row.kind=classify(row.id,row.cls);
            if(row.kind==Unknown)continue;

            row.unit=title([&](auto p,auto n){return PowerReadValueUnitsSpecifier(nullptr,&group,&row.id,p,n);});
            if(row.kind==Boost || PowerReadValueMin(nullptr,&group,&row.id,&row.low) ||
               PowerReadValueMax(nullptr,&group,&row.id,&row.high) ||
               PowerReadValueIncrement(nullptr,&group,&row.id,&row.step) || !row.step){
                row.step=0;
                for(ULONG j=0;j<256;j++){
                    auto choice=title([&](auto p,auto n){return PowerReadPossibleFriendlyName(nullptr,&group,&row.id,j,p,n);});
                    if(choice.empty())break;
                    row.choices.push_back(choice);
                }
            }
            // Windows exposes a DWORD ceiling for MHz. Keep the UI within plausible input.
            if(row.kind==MaximumMHz)row.high=(std::min)(row.high,12000UL);
            for(unsigned j=0;j<2;++j){
                auto& val=row.values[j];
                val.available=reader.read(row.id,j,val.current) && row.accepts(val.current);
                val.original=val.next=val.current;
            }
            if(row.values[0].available || row.values[1].available)result.push_back(row);
        }
        if(result.empty() || !reader.same())return false;
        os=reader;
        scheme=title([&](auto p,auto n){return PowerReadFriendlyName(nullptr,&id,nullptr,nullptr,p,n);});
        std::sort(result.begin(),result.end(),[](const Row& a,const Row& b){
            return a.kind==b.kind?a.cls<b.cls:a.kind<b.kind;
        });
        rows=std::move(result);return true;
    }
    bool changed()const{
        for(auto& r:rows)for(auto& v:r.values)if(v.available && v.original!=v.current)return true;
        return false;
    }
    bool dirty()const{
        for(auto& r:rows)if(r.dirty())return true;
        return false;
    }
    void stage(bool original){
        for(auto& r:rows)for(auto& v:r.values){v.next=original?v.original:v.current;v.valid=true;}
    }
    Changes changes(bool original=false)const{
        Changes list;
        for(auto& r:rows)for(unsigned j=0;j<2;j++){
            const auto& v=r.values[j];auto n=original?v.original:v.next;
            if(v.available && (v.current!=n || (!original && !v.valid)))list.push_back({r.id,j,v.current,n});
        }
        return list;
    }
    bool valid()const{
        for(auto& r:rows)for(unsigned j=0;j<2;++j){
            auto& v=r.values[j];
            if(v.dirty() && (!v.valid || !r.accepts(v.next)))return false;
            if(r.kind!=MinimumState)continue;
            for(auto& b:rows){
                if(b.kind!=MaximumState || b.cls!=r.cls)continue;
                const auto& hi=b.values[j];
                if(!v.available || !hi.available || (!v.dirty() && !hi.dirty()))continue;
                if(v.next>hi.next)return false;
            }
        }
        return true;
    }
    enum class Result { Applied, Conflict, Reverted, Uncertain };
    template<class Backend> Result apply(Backend& api,const Changes& pending){
        if(pending.empty() || !valid() || changes()!=pending || !api.same())return Result::Conflict;
        auto matches=[&](const Change& c,DWORD expected){
            DWORD n=0;return api.read(c.id,c.source,n) && n==expected;
        };
        for(auto& c:pending)if(!matches(c,c.from))return Result::Conflict;
        // Recheck the unedited half too: another utility can lower max while we edit min.
        for(auto& r:rows)if(r.kind==MinimumState || r.kind==MaximumState){
            for(unsigned i=0;i<2;i++)if(r.values[i].dirty()){
                for(auto& other:rows)if(other.cls==r.cls &&
                    other.kind==(r.kind==MinimumState?MaximumState:MinimumState)){
                    const auto& v=other.values[i];
                    if(!v.available || !matches(Change{other.id,i,v.current,v.next},v.current))return Result::Conflict;
                }
            }
        }
        size_t written=0;
        bool verified=true;
        for(auto& c:pending){
            if(!api.same() || !matches(c,c.from) || !api.write(c,c.to))break;
            ++written;
            if(!matches(c,c.to)){verified=false;break;}
        }
        if(verified && written==pending.size() && api.activate() && api.same() &&
           std::all_of(pending.begin(),pending.end(),[&](auto& c){return matches(c,c.to);})){
            for(auto& r:rows)for(auto& v:r.values)if(v.dirty())v.current=v.next;
            return Result::Applied;
        }
        bool restored=true;
        const bool touched=written!=0;
        while(written){
            auto& c=pending[--written];
            if(matches(c,c.from))continue;
            if(!matches(c,c.to) || !api.write(c,c.from) || !matches(c,c.from))restored=false;
        }
        if(touched && api.same() && !api.activate())restored=false;
        for(auto& c:pending)if(!matches(c,c.from))restored=false;
        return restored?Result::Reverted:Result::Uncertain;
    }
};
}
